#include "engine_probe.h"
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
void* g_world = nullptr;
std::unordered_set<void*> g_vobs;
int g_every = 300;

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
    MEMORY_BASIC_INFORMATION mi;
    if (!p || !VirtualQuery(p, &mi, sizeof(mi)) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mi.BaseAddress + mi.RegionSize;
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
    Item* it = FindItem("camera");
    if (it->disabled) return false;
    void* cam = nullptr; void* vob = nullptr;
    __try {
        if (!Rd((const void*)g2::Var_ActiveCam, 0, &cam) || !cam) return false;
        if (!Rd(cam, g2::Cam_ConnectedVob, &vob) || !vob || !VobPos(vob, pos)) { Fault(it); return false; }
        float m[16];
        if (!Rd(vob, g2::Vob_TrafoObjToWorld, &m)) { Fault(it); return false; }
        fwd[0] = m[2]; fwd[1] = m[6]; fwd[2] = m[10];
        if (!Rd(cam, g2::Cam_FovH, &fov[0]) || !Rd(cam, g2::Cam_FovV, &fov[1]) ||
            !Rd(cam, g2::Cam_NearPlane, &clip[0]) || !Rd(cam, g2::Cam_FarPlane, &clip[1])) { Fault(it); return false; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Fault(it); return false; }
}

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
    std::unordered_map<uintptr_t, int> hist;
    std::vector<std::pair<float, ProbeLight>> lights;
    int lightsEnabled = 0, near50m = 0;
    bool faulted = false;
    for (void* v : g_vobs) {
        uintptr_t cd; bool nearCam, isLight; ProbeLight l;
        if (!ReadVob(v, camPos, haveCam, &cd, &nearCam, &isLight, &l)) { faulted = true; continue; }
        ++hist[cd];
        near50m += nearCam;
        if (isLight) {
            if (l.enabled) ++lightsEnabled;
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
    Log("probe vobs within 50m of camera=%d (of %u total)", near50m, (unsigned)g_vobs.size());
    std::sort(lights.begin(), lights.end(), [](auto& a, auto& b) { return a.first < b.first; });
    Log("probe lights total=%u enabled=%d", (unsigned)lights.size(), lightsEnabled);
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
        float t = 0, day = 0; int weather = 0;
        if (!Rd(sky, g2::Sky_MasterTime, &t) || !Rd(sky, g2::Sky_DayCounter, &day) || !Rd(sky, g2::Sky_WeatherType, &weather)) {
            Fault(it); return;
        }
        Log("probe sky time=%.4f day=%.2f weather=%d", t, day, weather);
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
    ((void(__thiscall*)(void*, void*))t_render)(self, cam);
    ProbeOnFrame(self);
}
int __fastcall D_LoadWorld(void* self, void*, void* name, int mode) {
    ++g_stats.worldLoads;
    Log("probe LoadWorld world=%p mode=%d", self, mode);
    int r = ((int(__thiscall*)(void*, void*, int))t_load)(self, name, mode);
    Log("probe LoadWorld done -> %d, vobs=%u", r, (unsigned)g_vobs.size());
    return r;
}
void __fastcall D_Dispose(void* self, void*) {
    ++g_stats.worldDisposes;
    Log("probe DisposeWorld world=%p vobs=%u", self, (unsigned)g_vobs.size());
    ProbeOnDispose();
    ((void(__thiscall*)(void*))t_dispose)(self);
}
void __fastcall D_VobAdded(void* self, void*, void* vob) {
    ((void(__thiscall*)(void*, void*))t_added)(self, vob);
    ProbeOnVobAdded(vob);
}
void __fastcall D_VobRemoved(void* self, void*, void* vob) {
    ProbeOnVobRemoved(vob);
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
    out->enabled = (out->info & g2::Light_MaskEnabled) != 0;
    return true;
}

const ProbeStats& GetProbeStats() { return g_stats; }
size_t VobCount() { return g_vobs.size(); }
bool ProbeItemDisabled(const char* item) { Item* i = FindItem(item); return i && i->disabled; }

void ProbeOnVobAdded(void* vob) { ++g_stats.vobAdds; g_vobs.insert(vob); }
void ProbeOnVobRemoved(void* vob) { ++g_stats.vobRemoves; g_vobs.erase(vob); }
void ProbeOnDispose() { g_world = nullptr; g_vobs.clear(); }

void ProbeOnFrame(void* world) {
    g_world = world;
    if (++g_stats.frames % (uint32_t)g_every == 10) ProbeSampleNow();
}

void ProbeSampleNow() {
    Log("probe frame %u world=%p vobs=%u added=%u removed=%u loads=%u disposes=%u", g_stats.frames, g_world,
        (unsigned)g_vobs.size(), g_stats.vobAdds, g_stats.vobRemoves, g_stats.worldLoads, g_stats.worldDisposes);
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

void EngineProbeInstall() {
    g_every = IniInt("Debug", "ProbeEveryFrames", 300);
    if (g_every < 1) g_every = 300;
#ifdef G2_PROLOGUES_PLACEHOLDER
    Log("probe: g2_prologues.h is a placeholder - no hooks installed (run tools/verify_addresses.py on 2.6 fix)");
#else
    struct H { uintptr_t at; void* detour; const uint8_t* pro; size_t len; void** tramp; const char* name; };
    const H hooks[] = {
        {g2::zCWorld_Render, (void*)&D_Render, g2::zCWorld_Render_prologue, sizeof(g2::zCWorld_Render_prologue), &t_render, "zCWorld::Render"},
        {g2::zCWorld_LoadWorld, (void*)&D_LoadWorld, g2::zCWorld_LoadWorld_prologue, sizeof(g2::zCWorld_LoadWorld_prologue), &t_load, "zCWorld::LoadWorld"},
        {g2::zCWorld_DisposeWorld, (void*)&D_Dispose, g2::zCWorld_DisposeWorld_prologue, sizeof(g2::zCWorld_DisposeWorld_prologue), &t_dispose, "zCWorld::DisposeWorld"},
        {g2::zCWorld_VobAddedToWorld, (void*)&D_VobAdded, g2::zCWorld_VobAddedToWorld_prologue, sizeof(g2::zCWorld_VobAddedToWorld_prologue), &t_added, "zCWorld::VobAddedToWorld"},
        {g2::zCWorld_VobRemovedFromWorld, (void*)&D_VobRemoved, g2::zCWorld_VobRemovedFromWorld_prologue, sizeof(g2::zCWorld_VobRemovedFromWorld_prologue), &t_removed, "zCWorld::VobRemovedFromWorld"},
        {g2::zCModel_AdvanceAnis, (void*)&D_AdvanceAnis, g2::zCModel_AdvanceAnis_prologue, sizeof(g2::zCModel_AdvanceAnis_prologue), &t_anis, "zCModel::AdvanceAnis"},
    };
    int ok = 0;
    for (const H& h : hooks) {
        bool r = InstallJmpHook(h.at, h.detour, h.pro, h.len, h.tramp);
        Log("probe hook %s %08X: %s", h.name, (unsigned)h.at, r ? "installed" : "FAILED");
        ok += r;
    }
    Log("probe: %d of %d hooks installed, sampling every %d frames", ok, (int)(sizeof(hooks) / sizeof(hooks[0])), g_every);
#endif
}
