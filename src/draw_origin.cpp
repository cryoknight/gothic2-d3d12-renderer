#define WIN32_LEAN_AND_MEAN
#include <intrin.h>
#include <windows.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>
#include "cauldron.h"
#include "doors.h"
#include "vob_frame.h"
#include "input_hook.h"
#include "window_state.h"
#include "input_trace.h"
#include "draw_origin.h"
#include "texture_feed.h"
#include "common.h"
#include "hook.h"
#include "g2_addresses.h"
#include "g2_prologues.h"
#include "world_dump.h"
#include "world_extract.h"
#include "world_frame.h"
#include "camera_trace.h"
#include "camera_smooth.h"
#include "model_frame.h"
#include "diagonal.h"
#include "even_run.h"
#include "frame_profile.h"

namespace {
struct Key {
    uint32_t fvf; int prim; DrawPhase phase;
    bool operator==(const Key& o) const { return fvf == o.fvf && prim == o.prim && phase == o.phase; }
};
struct KeyHash {
    size_t operator()(const Key& k) const { return k.fvf ^ ((size_t)k.prim << 12) ^ ((size_t)k.phase << 20); }
};
std::unordered_map<Key, uint32_t, KeyHash> g_counts;
bool g_on = false;
bool g_engineWorld = false;
bool g_flag[4] = {};
int g_dropMode = 0;
uint32_t g_frames = 0;
const void* g_dumpedTree = nullptr;
void *t_world = nullptr, *t_bsp = nullptr, *t_flush = nullptr, *t_activate = nullptr, *t_setFov = nullptr;
void __fastcall D_SetFov(uint8_t* self, void*, float h, float v) {
    const float own = CameraTrueFovV(h, v, *(const int*)(self + g2::Cam_ViewWidth), *(const int*)(self + g2::Cam_ViewHeight));
    ((void(__fastcall*)(void*, void*, float, float))t_setFov)(self, nullptr, h, own);
}
// zCCamera::Activate (thiscall, no arguments): builds the view from the camera vob; our camera only for that moment
void __fastcall D_CamActivate(void* self, void*) {
    const bool swapped = CameraActivateBegin(self);
    static uintptr_t seen[32];   // diagnostic: each game call site, once, and whether it got our view
    static int nSeen = 0;
    const uintptr_t ret = (uintptr_t)_ReturnAddress() | (swapped ? 1u : 0u);
    bool known = false;
    for (int i = 0; i < nSeen; ++i) known |= seen[i] == ret;
    if (!known && nSeen < 32) {
        seen[nSeen++] = ret;
        Log("camera: Activate from %08X %s%s", (unsigned)(ret & ~1u), swapped ? "our view" : "game view",
            g_flag[(int)DrawPhase::World] ? " (in world render)" : "");
    }
    ((void(__fastcall*)(void*, void*))t_activate)(self, nullptr);
    CameraActivateEnd();
}

bool NumPolys(const void* tree, int* n) {
    __try { *n = *(const int*)((const uint8_t*)tree + 0x24); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void __fastcall D_WorldRender(void* self, void*, void* cam) {
    WorldRenderCameraBegin(self, cam);
    g_flag[(int)DrawPhase::World] = true;
    ((void(__fastcall*)(void*, void*, void*))t_world)(self, nullptr, cam);
    g_flag[(int)DrawPhase::World] = false;
    WorldRenderCameraEnd();
}
// zCBspTree::Render (thiscall, no arguments): marks its draws; dumps each new level's world mesh once.
void* ActiveCamera() {
    __try { return *(void* const*)g2::Var_ActiveCam; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
void __fastcall D_BspRender(void* self, void*) {
    // the draw phase holds our camera in the vob too: effects (smoke) read it while drawn; the engine's camera logic
    // runs after this call, from its own matrix
    CameraActivateBegin(ActiveCamera());
    struct End { ~End() { CameraActivateEnd(); } } end;
    if (g_engineWorld) {
        const bool level = WorldOnBspRender(self);   // first: a new level forgets the old one's textures
        if (level) TextureFeedLoadWanted();          // here, where the engine loads its own
        WorldFrameBspBegin(level);
    }
    int n = 0;
    if (g_on && self != g_dumpedTree && NumPolys(self, &n) && n > 1000) {
        g_dumpedTree = self;
        DrawOriginDump("before world dump");
        std::wstring path = std::wstring(ModuleDir()) + L"gothic_d3d12_world.bin";
        DumpWorld(self, path.c_str());
    }
    g_flag[(int)DrawPhase::Bsp] = true;
    ((void(__fastcall*)(void*, void*))t_bsp)(self, nullptr);
    g_flag[(int)DrawPhase::Bsp] = false;
    if (g_engineWorld) WorldFrameBspEnd();
}
// zCRnd_D3D poly flush (renderer vtable +0x0C -> +0x190; thiscall, no arguments): the batched polygons.
void __fastcall D_Flush(void* self, void*) {
    g_flag[(int)DrawPhase::Flush] = true;
    ((void(__fastcall*)(void*, void*))t_flush)(self, nullptr);
    g_flag[(int)DrawPhase::Flush] = false;
}
const char* kDropNames[kDropModes] = {"none", "all draws in the poly flush", "fvf 252 anywhere", "fans (1C4) in the world render",
                                      "all draws in zCBspTree::Render", "fvf 142 in the world render", "fvf 112 anywhere"};
}  // namespace

bool CameraSmoothUsable(bool want, bool probeOwnsWorldRender, bool ownHooksOk) {
    return want && (probeOwnsWorldRender || ownHooksOk);
}
bool WorldIsHeroWorld(const void* world, const void* hero) {
    if (!world || !hero) return false;
    const void* home = nullptr;
    __try { home = *(const void* const*)((const uint8_t*)hero + g2::Vob_HomeWorld); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return home == world;
}
static bool s_diagOn = false;
static KeyBinding s_kFwd, s_kBack, s_kLeft, s_kRight;
static DiagKeys MoveKeysNow() {
    const bool* keys = InputKeysDown();
    const uint8_t mb = InputMouseButtons();
    return {KeyBindingHeld(s_kFwd, keys, mb), KeyBindingHeld(s_kBack, keys, mb), KeyBindingHeld(s_kLeft, keys, mb),
            KeyBindingHeld(s_kRight, keys, mb)};
}
static DiagState s_diag;
// In a conversation: the game's information manager is not done
static bool Talking() {
    __try {
        const uint8_t* m = ((const uint8_t*(__cdecl*)())g2::oCInformationManager_Get)();       // oCInformationManager::GetInformationManager
        return m && !*(const int*)(m + g2::Info_IsDone);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool ReadPlayer(WindowHand* h, bool pressed, bool busy) {
    __try {
        const uint8_t* player = *(const uint8_t* const*)g2::Var_Player;
        if (!player) return false;
        const float* m = (const float*)(player + g2::Vob_TrafoObjToWorld);   // columns: x, y, z, place
        for (int k = 0; k < 3; ++k) { h->at[k] = m[4 * k + 3]; h->ahead[k] = m[4 * k + 2]; }
        // nothing in focus, no weapon or spell drawn, alive, not talking: then the key means the window
        const void* const focus = *(void* const*)(player + g2::Npc_FocusVob);
        h->pressed = pressed && !busy && *(const int*)(player + g2::Npc_FightMode) == 0 && *(const int*)(player + g2::Npc_HitPoints) > 0 && !Talking();
        if (h->pressed && !*(void* const*)(player + g2::Npc_InteractMob) && CauldronTake(*h, focus)) h->pressed = false;   // the fire under a pot, which may be in focus
        const uint8_t* mob = *(const uint8_t* const*)(player + g2::Npc_InteractMob);
        static const uint8_t* s_mob = nullptr;      // what they used a frame ago: the press that began it is the game's
        h->busy = mob != nullptr;
        // a door of a cupboard; or of a stove, which is in focus itself or already being used
        const uint8_t* what = mob ? mob : (const uint8_t*)focus;
        const void* const shape = what ? *(void* const*)(what + kVobVisualOffset) : nullptr;
        if (h->pressed && mob == s_mob && (shape || !what) && DoorsTake(*h, shape)) h->pressed = false;
        s_mob = mob;
        if (focus) h->pressed = false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The player for the windows: the game's own action key, when nothing of the game's is in focus
static bool HandAtWindows(WindowHand* h, bool busy) {
    static KeyBinding action = [] {
        wchar_t w[64] = {};
        char a[64] = {};
        GetPrivateProfileStringW(L"KEYS", L"keyAction", L"0c023900", w, 64, (std::wstring(ModuleDir()) + L"Gothic.ini").c_str());
        for (int k = 0; k < 63 && w[k]; ++k) a[k] = (char)w[k];
        Log("windows: opened and closed with keyAction = %s", a);
        return ParseKeyBinding(a);
    }();
    static bool was = true;
    const bool down = KeyBindingHeld(action, InputKeysDown(), InputMouseButtons()), pressed = down && !was;
    was = down;
    return ReadPlayer(h, pressed, busy);
}
void WindowsHandEnable() { WindowsHandFrom(&HandAtWindows); }
void DiagonalRunEnable(bool on) {
    s_diagOn = on;
    if (!on) return;
    const wchar_t* names[4] = {L"keyUp", L"keyDown", L"keyStrafeLeft", L"keyStrafeRight"};
    KeyBinding* out[4] = {&s_kFwd, &s_kBack, &s_kLeft, &s_kRight};
    const std::wstring ini = std::wstring(ModuleDir()) + L"Gothic.ini";
    bool strafe[256] = {};
    for (int i = 0; i < 4; ++i) {
        wchar_t w[64] = {};
        GetPrivateProfileStringW(L"KEYS", names[i], L"", w, 64, ini.c_str());
        char a[64] = {};
        for (int k = 0; k < 63 && w[k]; ++k) a[k] = (char)w[k];
        *out[i] = ParseKeyBinding(a);
        Log("movement: %ls = %s (%d keys, mouse buttons %02X)", names[i], a, out[i]->nDik, out[i]->mouseMask);
    }
    for (const KeyBinding* b : {&s_kLeft, &s_kRight})
        for (int k = 0; k < b->nDik; ++k) strafe[b->dik[k]] = true;
    InputHookSetStrafeKeys(strafe);
    InputHookSetMoveQuery(&MoveKeysNow);
    Log("movement: diagonal running on");
}
// One hero-world frame: hide strafe while forward/back + strafe are held, turn the hero toward the summed direction,
// turn the rendered camera back to the aim (applied by CameraSmoothBefore).
// The game's own wall test (the one its camera uses), checked byte for byte before the first call.
struct TraceCtx { void* world; void* hero; };
static int CallTraceRay(void* world, const float* start, const float* ray, void* ignore, int flags) {
    int r;
    const uintptr_t fn = g2::zCWorld_TraceRayNearestHit;
    __asm {
        push flags
        push ignore
        push ray
        mov edx, start
        mov ecx, world
        call fn
        mov r, eax
    }
    return r;
}
static float EngineTrace(void* ctx, const float s[3], const float e[3]) {
    const TraceCtx* c = (const TraceCtx*)ctx;
    const float ray[3] = {e[0] - s[0], e[1] - s[1], e[2] - s[2]};
    const float rr = ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2];
    if (!c->world || !(rr > 1)) return 1;
    float hit[3];
    __try {
        if (!CallTraceRay(c->world, s, ray, c->hero, 0x901)) return 1;
        memcpy(hit, (const uint8_t*)c->world + g2::World_FoundIntersection, sizeof(hit));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    const float f = ((hit[0] - s[0]) * ray[0] + (hit[1] - s[1]) * ray[1] + (hit[2] - s[2]) * ray[2]) / rr;
    return _finite(f) ? (f < 0 ? 0 : f > 1 ? 1 : f) : 1;
}
static bool TraceUsable() {
    static int ok = -1;
    if (ok < 0) {
        ok = memcmp((const void*)g2::zCWorld_TraceRayNearestHit, g2::zCWorld_TraceRayNearestHit_prologue,
                    sizeof(g2::zCWorld_TraceRayNearestHit_prologue)) == 0;
        Log("camera: wall test zCWorld::TraceRayNearestHit %s", ok ? "found" : "NOT found (bytes differ) - off");
    }
    return ok == 1;
}
static const void* HeroModel(void* hero) {
    __try { return hero ? *(const void* const*)((const uint8_t*)hero + g2::Vob_Visual) : nullptr; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static void DiagonalFrame(void* world, void* hero, void* cam, long long ticks, long long freq, int mouseDy) {
    static long long last = 0;
    const float dt = last > 0 && freq > 0 ? (float)(ticks - last) / (float)freq : 0.0f;
    last = ticks;
    float h[16], c[16];
    __try {
        memcpy(h, (const uint8_t*)hero + g2::Vob_TrafoObjToWorld, sizeof(h));
        const uint8_t* cv = *(const uint8_t* const*)((const uint8_t*)cam + g2::Cam_ConnectedVob);
        if (!cv) return;
        memcpy(c, cv + g2::Vob_TrafoObjToWorld, sizeof(c));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    const bool* keys = InputKeysDown();
    const uint8_t mb = InputMouseButtons();
    DiagIn in = {{KeyBindingHeld(s_kFwd, keys, mb), KeyBindingHeld(s_kBack, keys, mb), KeyBindingHeld(s_kLeft, keys, mb),
                  KeyBindingHeld(s_kRight, keys, mb)},
                 true, h[3], h[11], VobYawDeg(h), VobYawDeg(c), dt, CamPitchDeg(c), h[7], c[3], c[7], c[11], mouseDy};
    const bool newOwner = DiagonalNoteOwner(&s_diag, hero, world);
    if (newOwner) Log("movement: diagonal state reset (new hero or world)");
    TraceCtx tc = {world, hero};
    if (TraceUsable()) { in.trace = &EngineTrace; in.traceCtx = &tc; }
    static StepMean s_dist = {};
    if (newOwner) s_dist.n = 0;
    float sx = 0, sz = 0;   // the game's camera swings to and fro at each step: everything below starts from a steady one
    if (CameraSmoothEnabled()) {
        const float x = c[3] - h[3], z = c[11] - h[11], dist = sqrtf(x * x + z * z), more = SteadyDistance(&s_dist, dist, dt);
        if (more != 0) { sx = x / dist * more; sz = z / dist * more; }
        if (more > 0 && in.trace) {   // further out than the game's: not into a wall
            const float k = (more + 25) / dist, from[3] = {h[3], h[7] + 60, h[11]}, to[3] = {c[3] + x * k, c[7], c[11] + z * k};
            if (in.trace(in.traceCtx, from, to) < 1) sx = sz = 0;
        }
        in.camX += sx; in.camZ += sz;
    }
    const DiagOut o = DiagonalUpdate(&s_diag, in);
    InputHookHideStrafe(o.hideStrafe);
    if (o.heroTurn != 0) {
        RotateYawDeg(h, o.heroTurn);
        __try { memcpy((uint8_t*)hero + g2::Vob_TrafoObjToWorld, h, sizeof(h)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (o.camYawCorrection != 0) CameraSetYawCorrection(o.camYawCorrection, h[3], h[11]);
    if (o.camDX + sx != 0 || o.camDY != 0 || o.camDZ + sz != 0 || o.camPitchCorrection != 0)
        CameraSetDiagonalOffset(o.camDX + sx, o.camDY, o.camDZ + sz, o.camPitchCorrection);
}
// First person: the camera stays in the hero's head, and the hero is not in the picture (the game hides them then).
static void HeadFrame(const uint8_t* hero, const uint8_t* cam) {
    const void* model = nullptr;
    __try {
        if (hero && CameraInHead(*(const void* const*)g2::Var_CameraAi)) {
            const float* m = (const float*)(hero + g2::Vob_TrafoObjToWorld);
            const uint8_t* at = cam ? *(const uint8_t* const*)(cam + g2::Cam_ConnectedVob) : nullptr;
            if (at && CameraNearHead((const float*)(at + g2::Vob_TrafoObjToWorld), m)) {
                model = *(const void* const*)(hero + g2::Vob_Visual);
                CameraHoldAt(m[3], m[11]);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { model = nullptr; }
    ModelFrameHide(model);
}
static bool s_camOn = false;   // this zCWorld::Render is the game world: trace + smoothing ran
void WorldRenderCameraBegin(void* world, void* cam) {
    void* hero = nullptr;
    __try { hero = *(void* const*)g2::Var_Player; } __except (EXCEPTION_EXECUTE_HANDLER) { hero = nullptr; }
    s_camOn = WorldIsHeroWorld(world, hero);   // inventory / chest item previews render their own worlds: leave them alone
    if (!s_camOn) return;
    static LARGE_INTEGER freq = {}, start = {};
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    if (!freq.QuadPart) { QueryPerformanceFrequency(&freq); start = ticks; }
    // seconds since the first render, from an integer tick difference (D3D7 runs the FPU at 24-bit precision)
    const double now = (double)(ticks.QuadPart - start.QuadPart) / (double)freq.QuadPart;
    InputHookPoll();
    const InputFrame input = InputTake();   // what the game read from DirectInput since the last render
    CameraTraceSample(cam, hero, now, &input);   // the game's own camera (snapshot CSV)
    EvenRunFrame(HeroModel(hero));
    if (s_diagOn && hero && cam) DiagonalFrame(world, hero, cam, ticks.QuadPart, freq.QuadPart, input.dy);   // [Movement] Diagonal
    HeadFrame((const uint8_t*)hero, (const uint8_t*)cam);
    CameraSmoothBefore(cam, ticks.QuadPart, freq.QuadPart);   // [Camera] SmoothVertical: the render sees a camera without the step bounce
}
void WorldRenderCameraEnd() {
    if (s_camOn) CameraSmoothAfter();
    s_camOn = false;
}
void DrawOriginInstall(bool engineWorld, bool cameraSmooth, bool diagonal) {
    g_on = IniInt("Debug", "DrawOrigins", 0) != 0;
    g_engineWorld = engineWorld;
    const HookSpec fov = {g2::zCCamera_SetFOV, (void*)&D_SetFov, g2::zCCamera_SetFOV_prologue, sizeof(g2::zCCamera_SetFOV_prologue), &t_setFov, "zCCamera::SetFOV"};
    Log("camera: true proportions %s", InstallHookSet(&fov, 1) ? "on" : "OFF (hook not installed)");
    if (!g_on && !engineWorld && !cameraSmooth && !diagonal) return;
    bool probe = IniInt("Debug", "EngineProbe", 1) != 0;   // the probe owns the zCWorld::Render hook
    HookSpec hooks[] = {
        {g2::zCBspTree_Render, (void*)&D_BspRender, g2::zCBspTree_Render_prologue, sizeof(g2::zCBspTree_Render_prologue), &t_bsp, "zCBspTree::Render"},
        {g2::zCRnd_D3D_FlushPolys, (void*)&D_Flush, g2::zCRnd_D3D_FlushPolys_prologue, sizeof(g2::zCRnd_D3D_FlushPolys_prologue), &t_flush, "poly flush"},
        {g2::zCWorld_Render, (void*)&D_WorldRender, g2::zCWorld_Render_prologue, sizeof(g2::zCWorld_Render_prologue), &t_world, "zCWorld::Render"},
    };
    bool ok = InstallHookSet(hooks, probe ? 2 : 3);
    if (ok) {   // first person needs it in any case; the rendered camera is swapped in only while the view is built (DM-7)
        HookSpec act = {g2::zCCamera_Activate, (void*)&D_CamActivate, g2::zCCamera_Activate_prologue,
                        sizeof(g2::zCCamera_Activate_prologue), &t_activate, "zCCamera::Activate"};
        if (!InstallHookSet(&act, 1)) { ok = false; Log("camera: zCCamera::Activate hook NOT installed - camera changes off"); }
    }
    CameraSmoothEnable(CameraSmoothUsable(cameraSmooth, probe, ok));
    WindowsHandEnable();
    if (diagonal) DiagonalRunEnable(CameraSmoothUsable(true, probe, ok));   // same zCWorld::Render detours
    if (cameraSmooth) Log("camera: step bounce smoothing %s%s", CameraSmoothEnabled() ? "on" : "OFF (hooks not installed)",
                          CameraSmoothEnabled() && probe ? " (via the engine probe's zCWorld::Render)" : "");
    Log("origins: %s, hooks %s%s%s", g_on ? "on" : "off", ok ? "installed" : "NOT installed",
        probe ? " (zCWorld::Render left to the engine probe)" : "", g_on ? "; Ctrl+Shift+F11 cycles drop modes" : "");
}
bool DrawOriginsOn() { return g_on; }

DrawPhase CurrentDrawPhase() {
    if (g_flag[(int)DrawPhase::Flush]) return DrawPhase::Flush;
    if (g_flag[(int)DrawPhase::Bsp]) return DrawPhase::Bsp;
    if (g_flag[(int)DrawPhase::World]) return DrawPhase::World;
    return DrawPhase::Outside;
}
void SetDrawPhaseFlag(DrawPhase p, bool on) { g_flag[(int)p] = on; }

bool ShouldDropDraw(int mode, uint32_t fvf, DrawPhase ph) {
    bool inWorld = ph != DrawPhase::Outside;
    switch (mode) {
        case 1: return ph == DrawPhase::Flush;
        case 2: return fvf == 0x252;
        case 3: return fvf == 0x1C4 && inWorld;
        case 4: return ph == DrawPhase::Bsp;
        case 5: return fvf == 0x142 && inWorld;
        case 6: return fvf == 0x112;
        default: return false;
    }
}

bool NoteDrawOrigin(uint32_t fvf, int prim) {
    if (!g_on) return false;
    NoteDrawOriginFor(fvf, prim);
    return ShouldDropDraw(g_dropMode, fvf, CurrentDrawPhase());
}
void NoteDrawOriginFor(uint32_t fvf, int prim) { ++g_counts[Key{fvf, prim, CurrentDrawPhase()}]; }
uint32_t DrawOriginCount(uint32_t fvf, DrawPhase phase) {
    uint32_t n = 0;
    for (auto& kv : g_counts) if (kv.first.fvf == fvf && kv.first.phase == phase) n += kv.second;
    return n;
}
void DrawOriginReset() { g_counts.clear(); for (bool& f : g_flag) f = false; }
void DrawOriginDump(const char* why) {
    static const char* phaseName[] = {"outside", "world", "bsp", "flush"};
    std::vector<std::pair<Key, uint32_t>> v(g_counts.begin(), g_counts.end());
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
    Log("origins: %s (%u distinct, %u frames)", why, (unsigned)v.size(), g_frames);
    for (size_t i = 0; i < v.size() && i < 40; ++i)
        Log("origin fvf=%03X prim=%d phase=%s n=%u", v[i].first.fvf, v[i].first.prim, phaseName[(int)v[i].first.phase], v[i].second);
}
void DrawOriginOnFrame() {
    if (!g_on) return;
    static bool wasDown = false;
    bool down = (GetAsyncKeyState(VK_F11) & 0x8000) && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    if (down && !wasDown && ForegroundIsOurs()) {
        g_dropMode = (g_dropMode + 1) % kDropModes;
        Log("origins: drop mode %d = %s", g_dropMode, kDropNames[g_dropMode]);
        MessageBeep(MB_OK);
    }
    wasDown = down;
    if (++g_frames % 3000 == 0) DrawOriginDump("every 3000 frames");
}
