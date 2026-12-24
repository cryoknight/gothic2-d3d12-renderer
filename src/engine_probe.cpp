#include "draw_origin.h"
#include "engine_probe.h"
#include "dyn_lights.h"
#include "ray_vobs.h"
#include "model_frame.h"
#include "common.h"
#include "g2_addresses.h"
#include "g2_prologues.h"
#include "hook.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
ProbeStats g_stats = {};
void* g_world = nullptr;                                     // last world rendered
std::unordered_map<void*, std::unordered_set<void*>> g_worlds; // vobs per world
int g_every = 300;
uint32_t g_memQueries = 0;

// Readable regions seen this sample. Sampling runs on the game thread inside zCWorld::Render, so memory
// does not change under it; the cache is emptied at the start of every sample.
struct Region { const uint8_t* lo; const uint8_t* hi; };
Region g_regions[16]; int g_regionCount = 0, g_regionNext = 0;

const std::unordered_set<void*>* SampledSet(void** worldOut) {
    const std::unordered_set<void*>* best = nullptr; void* bw = nullptr;
    for (auto& w : g_worlds)
        if (!w.second.empty() && (!best || w.second.size() > best->size())) { best = &w.second; bw = w.first; }
    if (worldOut) *worldOut = bw;
    return best;
}

struct Item { const char* name; int faults; bool disabled; };
Item g_items[] = {{"vobs", 0, false}, {"camera", 0, false}, {"sky", 0, false}, {"player", 0, false}};

Item* FindItem(const char* name) {
    for (Item& i : g_items) if (!strcmp(i.name, name)) return &i;
    return nullptr;
}
// Counts one fault for this sample; disables the item after 3.
void Fault(Item* it) {
    if (++it->faults >= 3 && !it->disabled) {
        it->disabled = true;
        Log("probe: %s faults=%d (disabled)", it->name, it->faults);
    }
}

bool Readable(const void* p, size_t n) {
    const uint8_t* a = (const uint8_t*)p;
    if (!a) return false;
    for (int i = 0; i < g_regionCount; ++i)
        if (a >= g_regions[i].lo && a + n <= g_regions[i].hi) return true;
    MEMORY_BASIC_INFORMATION mi;
    ++g_memQueries;
    if (!VirtualQuery(p, &mi, sizeof(mi)) || mi.State != MEM_COMMIT) return false;
    const DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!(mi.Protect & kReadable) || (mi.Protect & PAGE_GUARD)) return false;
    const uint8_t* hi = (const uint8_t*)mi.BaseAddress + mi.RegionSize;
    if (a + n > hi) return false;
    g_regions[g_regionNext] = {(const uint8_t*)mi.BaseAddress, hi};
    g_regionNext = (g_regionNext + 1) % 16;
    if (g_regionCount < 16) ++g_regionCount;
    return true;
}
template <class T> bool Rd(const void* base, uintptr_t off, T* out) {
    const uint8_t* p = (const uint8_t*)base + off;
    if (!Readable(p, sizeof(T))) return false;
    memcpy(out, p, sizeof(T));
    return true;
}
bool VobPos(const void* vob, float pos[3]) {
    return Rd(vob, g2::Vob_WorldPosX, &pos[0]) && Rd(vob, g2::Vob_WorldPosY, &pos[1]) && Rd(vob, g2::Vob_WorldPosZ, &pos[2]);
}
const char* ClassName(uintptr_t cd) {
    if (cd == g2::ClassDef_zCVobLight) return "zCVobLight";
    if (cd == g2::ClassDef_oCNpc) return "oCNpc";
    if (cd == g2::ClassDef_oCItem) return "oCItem";
    return nullptr;
}
float Dist(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

// Camera position from the active camera's connected vob; false if unavailable.
bool CameraPose(float pos[3], float fwd[3], float fov[2], float clip[2]) {
    void* cam = nullptr;
    __try {
        if (!Rd((const void*)g2::Var_ActiveCam, 0, &cam) || !cam) return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return ProbeCameraFrom(cam, pos, fwd, fov, clip);
}
}  // namespace

bool ProbeReadable(const void* p, size_t n) { return Readable(p, n); }
int ProbeItemFaults(const char* item) { return FindItem(item)->faults; }

bool ProbeCameraFrom(void* cam, float pos[3], float fwd[3], float fov[2], float clip[2]) {
    Item* it = FindItem("camera");
    if (it->disabled) return false;
    void* vob = nullptr;
    __try {
        if (!Rd(cam, g2::Cam_ConnectedVob, &vob)) { Fault(it); return false; }
        if (!vob) return false;   // menus and cutscenes: no camera vob, not a fault
        if (!VobPos(vob, pos)) { Fault(it); return false; }
        float m[16];
        if (!Rd(vob, g2::Vob_TrafoObjToWorld, &m)) { Fault(it); return false; }
        fwd[0] = m[2]; fwd[1] = m[6]; fwd[2] = m[10];
        if (!Rd(cam, g2::Cam_FovH, &fov[0]) || !Rd(cam, g2::Cam_FovV, &fov[1]) ||
            !Rd(cam, g2::Cam_NearPlane, &clip[0]) || !Rd(cam, g2::Cam_FarPlane, &clip[1])) { Fault(it); return false; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(it); return false; }
}

namespace {
// Reads one vob (no C++ objects here so __try is allowed). Returns false on a bad vob.
bool ReadVob(void* v, const float camPos[3], bool haveCam, uintptr_t* cd, bool* nearCam, bool* isLight, ProbeLight* l) {
    __try {
        *cd = ProbeClassDefOf(v);
        if (!*cd) return false;
        float p[3];
        *nearCam = haveCam && VobPos(v, p) && Dist(p, camPos) < 5000.0f;
        *isLight = ProbeDecodeLight(v, l);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void SampleVobs(const float camPos[3], bool haveCam) {
    Item* it = FindItem("vobs");
    if (it->disabled) return;
    const std::unordered_set<void*>* vobs = SampledSet(nullptr);
    if (!vobs) { Log("probe vobs: no world with vobs"); return; }
    std::unordered_map<uintptr_t, int> hist;
    std::vector<std::pair<float, ProbeLight>> lights;
    int near50m = 0;
    bool faulted = false;
    for (void* v : *vobs) {
        uintptr_t cd; bool nearCam, isLight; ProbeLight l;
        if (!ReadVob(v, camPos, haveCam, &cd, &nearCam, &isLight, &l)) { faulted = true; continue; }
        ++hist[cd];
        near50m += nearCam;
        if (isLight) {
            lights.push_back({haveCam ? Dist(l.pos, camPos) : 0.0f, l});
        }
    }
    if (faulted) Fault(it);
    std::vector<std::pair<int, uintptr_t>> top;
    for (auto& h : hist) top.push_back({h.second, h.first});
    std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.first > b.first; });
    char buf[1024]; int k = snprintf(buf, sizeof(buf), "probe vob classes:");
    for (size_t i = 0; i < top.size() && i < 10; ++i) {
        const char* n = ClassName(top[i].second);
        k += n ? snprintf(buf + k, sizeof(buf) - k, " %s=%d", n, top[i].first)
               : snprintf(buf + k, sizeof(buf) - k, " cd%08X=%d", (unsigned)top[i].second, top[i].first);
        if (k >= (int)sizeof(buf)) break;
    }
    Log("%s", buf);
    Log("probe vobs within 50m of camera=%d (of %u total)", near50m, (unsigned)vobs->size());
    std::sort(lights.begin(), lights.end(), [](auto& a, auto& b) { return a.first < b.first; });
    Log("probe lights total=%u", (unsigned)lights.size());
    for (size_t i = 0; i < lights.size() && i < 5; ++i) {
        const ProbeLight& l = lights[i].second;
        Log("probe  light d=%.0f pos=(%.0f,%.0f,%.0f) rgb=(%u,%u,%u) range=%.0f info=0x%08X",
            lights[i].first, l.pos[0], l.pos[1], l.pos[2], l.r, l.g, l.b, l.range, l.info);
    }
}

void SampleSky() {
    Item* it = FindItem("sky");
    if (it->disabled) return;
    __try {
        void* sky = nullptr;
        if (!Rd((const void*)g2::OBJ_ActiveSkyController, 0, &sky) || !sky) { Log("probe sky: none"); return; }
        float t = 0; int weather = 0;
        if (!Rd(sky, g2::Sky_MasterTime, &t) || !Rd(sky, g2::Sky_WeatherType, &weather)) { Fault(it); return; }
        Log("probe sky time=%.4f weather=%d", t, weather);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(it); }
}

void SamplePlayer() {
    Item* it = FindItem("player");
    if (it->disabled) return;
    __try {
        void* npc = nullptr; float p[3];
        if (!Rd((const void*)g2::Var_Player, 0, &npc) || !npc) { Log("probe player: none"); return; }
        if (!VobPos(npc, p)) { Fault(it); return; }
        Log("probe player pos=(%.0f,%.0f,%.0f)", p[0], p[1], p[2]);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(it); }
}

uint32_t g_lastAnis = 0;

// ---------------------------------------------------------------- detours (thiscall via fastcall)
void* t_render = nullptr; void* t_load = nullptr; void* t_dispose = nullptr;
void* t_added = nullptr; void* t_removed = nullptr; void* t_anis = nullptr;

void __fastcall D_Render(void* self, void*, void* cam) {
    WorldRenderCameraBegin(self, cam);   // camera trace + [Camera] SmoothVertical (this detour owns zCWorld::Render)
    ((void(__thiscall*)(void*, void*))t_render)(self, cam);
    WorldRenderCameraEnd();
    ProbeOnFrame(self);
}
int __fastcall D_LoadWorld(void* self, void*, void* name, int mode) {
    ++g_stats.worldLoads;
    Log("probe LoadWorld world=%p mode=%d", self, mode);
    int r = ((int(__thiscall*)(void*, void*, int))t_load)(self, name, mode);
    Log("probe LoadWorld done -> %d, vobs=%u", r, (unsigned)VobCount(self));
    return r;
}
void __fastcall D_Dispose(void* self, void*) {
    ++g_stats.worldDisposes;
    Log("probe DisposeWorld world=%p vobs=%u", self, (unsigned)VobCount(self));
    ProbeOnDispose(self);
    ((void(__thiscall*)(void*))t_dispose)(self);
}
void __fastcall D_VobAdded(void* self, void*, void* vob) {
    ((void(__thiscall*)(void*, void*))t_added)(self, vob);
    ProbeOnVobAdded(self, vob);
}
void __fastcall D_VobRemoved(void* self, void*, void* vob) {
    ProbeOnVobRemoved(self, vob);
    ((void(__thiscall*)(void*, void*))t_removed)(self, vob);
}
void __fastcall D_AdvanceAnis(void* self, void*) {
    ++g_stats.advanceAnisCalls;
    ((void(__thiscall*)(void*))t_anis)(self);
}
}  // namespace

uintptr_t ProbeClassDefOf(const void* obj) {
    const uint8_t* const* vtbl = nullptr;
    const uint8_t* fn = nullptr;
    uint8_t code[6];
    if (!Rd(obj, 0, &vtbl) || !Rd(vtbl, 0, &fn) || !Rd(fn, 0, &code)) return 0;
    if (code[0] != 0xB8 || code[5] != 0xC3) return 0;
    uintptr_t cd; memcpy(&cd, code + 1, 4);
    return cd;
}

bool ProbeDecodeLight(const void* vob, ProbeLight* out) {
    if (ProbeClassDefOf(vob) != g2::ClassDef_zCVobLight) return false;
    uint32_t color;
    if (!VobPos(vob, out->pos) || !Rd(vob, g2::Light_Color, &color) || !Rd(vob, g2::Light_Range, &out->range) ||
        !Rd(vob, g2::Light_Info, &out->info)) return false;
    out->b = (uint8_t)color; out->g = (uint8_t)(color >> 8); out->r = (uint8_t)(color >> 16);
    return true;
}

const ProbeStats& GetProbeStats() { return g_stats; }
size_t VobCount(void* world) { auto i = g_worlds.find(world); return i == g_worlds.end() ? 0 : i->second.size(); }
void* ProbeSampledWorld() { void* w; SampledSet(&w); return w; }
uint32_t ProbeMemQueries() { return g_memQueries; }
bool ProbeItemDisabled(const char* item) { Item* i = FindItem(item); return i && i->disabled; }

// The containers are not thread-safe: only the game's main thread (the one that installed the probe) may
// change them. Calls from any other thread are counted and logged once, never applied.
static DWORD g_mainThread = 0;
static uint32_t g_foreign = 0;
static bool OnMainThread() {
    DWORD t = GetCurrentThreadId();
    if (!g_mainThread || t == g_mainThread) return true;
    if (g_foreign++ == 0) Log("probe: vob bookkeeping called on thread %lu (main %lu) - ignored", t, g_mainThread);
    return false;
}
void ProbeSetMainThread(unsigned long tid) { g_mainThread = tid; }
uint32_t ProbeForeignThreadCalls() { return g_foreign; }

static bool IsLight(const void* vob) {   // the class, read straight from the object: loading a level adds thousands
    __try {
        const uint8_t* fn = **(const uint8_t* const* const*)vob;
        uintptr_t cd;
        memcpy(&cd, fn + 1, 4);
        return fn[0] == 0xB8 && fn[5] == 0xC3 && cd == g2::ClassDef_zCVobLight;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static const void* VisualOf(const void* vob) {
    __try { return *(const void* const*)((const uint8_t*)vob + 0xC8); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
void ProbeOnVobAdded(void* world, void* vob) {
    if (!OnMainThread()) return;
    ++g_stats.vobAdds;
    g_worlds[world].insert(vob);
    if (IsLight(vob)) DynLightAdded(world, vob);
    RayVobAdded(world, vob);
}
void ProbeOnVobRemoved(void* world, void* vob) {
    if (!OnMainThread()) return;
    ++g_stats.vobRemoves;
    auto i = g_worlds.find(world);
    if (i != g_worlds.end()) i->second.erase(vob);
    DynLightRemoved(world, vob);
    RayVobRemoved(world, vob);
    if (const void* visual = VisualOf(vob)) ModelFrameForget(visual);
    ModelFrameForget(vob);   // one that is itself a morph mesh
}
void ProbeOnDispose(void* world) {
    if (!OnMainThread()) return;
    if (g_world == world) g_world = nullptr;
    DynLightWorldGone(world);
    RayVobWorldGone(world);
    g_worlds.erase(world);
}

void ProbeOnFrame(void* world) {
    g_world = world;
    if (++g_stats.frames % (uint32_t)g_every == 10) ProbeSampleNow();
}

void ProbeSampleNow() {
    g_regionCount = 0;
    void* sampled = ProbeSampledWorld();
    Log("probe frame %u rendering=%p level=%p vobs=%u worlds=%u added=%u removed=%u loads=%u disposes=%u",
        g_stats.frames, g_world, sampled, (unsigned)VobCount(sampled), (unsigned)g_worlds.size(), g_stats.vobAdds,
        g_stats.vobRemoves, g_stats.worldLoads, g_stats.worldDisposes);
    float camPos[3] = {}, fwd[3] = {}, fov[2] = {}, clip[2] = {};
    bool haveCam = CameraPose(camPos, fwd, fov, clip);
    if (haveCam)
        Log("probe camera pos=(%.0f,%.0f,%.0f) fwd=(%.2f,%.2f,%.2f) fov=%.1fx%.1f near=%.1f far=%.0f", camPos[0], camPos[1],
            camPos[2], fwd[0], fwd[1], fwd[2], fov[0], fov[1], clip[0], clip[1]);
    SampleVobs(camPos, haveCam);
    SampleSky();
    SamplePlayer();
    Log("probe models animated this interval=%u", g_stats.advanceAnisCalls - g_lastAnis);
    g_lastAnis = g_stats.advanceAnisCalls;
}

void EngineProbeInstall(bool probe) {
    g_every = IniInt("Debug", "ProbeEveryFrames", 300);
    if (g_every < 1) g_every = 300;
#ifdef G2_PROLOGUES_PLACEHOLDER
    Log("probe: g2_prologues.h is a placeholder - no hooks installed (run tools/verify_addresses.py on 2.6 fix)");
#else
    ProbeSetMainThread(GetCurrentThreadId());   // EngineProbeInstall runs on the game's first ddraw call
    const HookSpec hooks[] = {
        // these three always: they keep the list of moving lights (dyn_lights.h)
        {g2::zCWorld_DisposeWorld, (void*)&D_Dispose, g2::zCWorld_DisposeWorld_prologue, sizeof(g2::zCWorld_DisposeWorld_prologue), &t_dispose, "zCWorld::DisposeWorld"},
        {g2::zCWorld_VobAddedToWorld, (void*)&D_VobAdded, g2::zCWorld_VobAddedToWorld_prologue, sizeof(g2::zCWorld_VobAddedToWorld_prologue), &t_added, "zCWorld::VobAddedToWorld"},
        {g2::zCWorld_VobRemovedFromWorld, (void*)&D_VobRemoved, g2::zCWorld_VobRemovedFromWorld_prologue, sizeof(g2::zCWorld_VobRemovedFromWorld_prologue), &t_removed, "zCWorld::VobRemovedFromWorld"},
        {g2::zCWorld_Render, (void*)&D_Render, g2::zCWorld_Render_prologue, sizeof(g2::zCWorld_Render_prologue), &t_render, "zCWorld::Render"},
        {g2::zCWorld_LoadWorld, (void*)&D_LoadWorld, g2::zCWorld_LoadWorld_prologue, sizeof(g2::zCWorld_LoadWorld_prologue), &t_load, "zCWorld::LoadWorld"},
        {g2::zCModel_AdvanceAnis, (void*)&D_AdvanceAnis, g2::zCModel_AdvanceAnis_prologue, sizeof(g2::zCModel_AdvanceAnis_prologue), &t_anis, "zCModel::AdvanceAnis"},
    };
    const int kVobHooks = 3, all = (int)(sizeof(hooks) / sizeof(hooks[0])), n = probe ? all : kVobHooks;
    // each set all or none (a partial one would leak vobs across loads); the lights do not depend on the probe's own hooks
    const bool vobs = InstallHookSet(hooks, kVobHooks), rest = probe && InstallHookSet(hooks + kVobHooks, all - kVobHooks);
    for (int i = 0; i < n; ++i) Log("probe hook %s %08X: %s", hooks[i].name, (unsigned)hooks[i].target, (i < kVobHooks ? vobs : rest) ? "installed" : "not installed");
    Log("probe: %d of %d hooks installed, sampling every %d frames", (vobs ? kVobHooks : 0) + (rest ? all - kVobHooks : 0), n, g_every);
#endif
}
