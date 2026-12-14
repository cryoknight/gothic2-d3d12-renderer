#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>
#include "input_hook.h"
#include "input_trace.h"
#include "draw_origin.h"
#include "common.h"
#include "hook.h"
#include "g2_addresses.h"
#include "g2_prologues.h"
#include "world_dump.h"
#include "world_extract.h"
#include "world_frame.h"
#include "camera_trace.h"
#include "camera_smooth.h"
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
void *t_world = nullptr, *t_bsp = nullptr, *t_flush = nullptr;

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
void __fastcall D_BspRender(void* self, void*) {
    if (g_engineWorld) WorldFrameBspBegin(WorldOnBspRender(self));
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
    CameraSmoothBefore(cam, ticks.QuadPart, freq.QuadPart);   // [Camera] SmoothVertical: the render sees a camera without the step bounce
}
void WorldRenderCameraEnd() {
    if (s_camOn) CameraSmoothAfter();
    s_camOn = false;
}
void DrawOriginInstall(bool engineWorld, bool cameraSmooth) {
    g_on = IniInt("Debug", "DrawOrigins", 0) != 0;
    g_engineWorld = engineWorld;
    if (!g_on && !engineWorld && !cameraSmooth) return;
    bool probe = IniInt("Debug", "EngineProbe", 1) != 0;   // the probe owns the zCWorld::Render hook
    HookSpec hooks[] = {
        {g2::zCBspTree_Render, (void*)&D_BspRender, g2::zCBspTree_Render_prologue, sizeof(g2::zCBspTree_Render_prologue), &t_bsp, "zCBspTree::Render"},
        {g2::zCRnd_D3D_FlushPolys, (void*)&D_Flush, g2::zCRnd_D3D_FlushPolys_prologue, sizeof(g2::zCRnd_D3D_FlushPolys_prologue), &t_flush, "poly flush"},
        {g2::zCWorld_Render, (void*)&D_WorldRender, g2::zCWorld_Render_prologue, sizeof(g2::zCWorld_Render_prologue), &t_world, "zCWorld::Render"},
    };
    bool ok = InstallHookSet(hooks, probe ? 2 : 3);
    CameraSmoothEnable(CameraSmoothUsable(cameraSmooth, probe, ok));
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
