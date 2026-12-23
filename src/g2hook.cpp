// g2hook ddraw.dll: forwards every DirectDraw export to GOG's wrapper (ddraw_gog.dll next to us; the system
// ddraw.dll if that is missing) and runs G2HookInit on the first call (never inside DllMain/loader lock).
// With [Renderer] Mode=d3d12 on the supported exe, DirectDrawCreateEx and DirectDrawEnumerate* are ours instead.
#include "autotest.h"
#include "input_hook.h"
#include "common.h"
#include "build_id.h"
#include "g2hook_init.h"
#include "exports_resolve.h"
#include "crash_log.h"
#include "d3d7_trace.h"
#include "renderer_mode.h"
#include "draw_origin.h"
#include "d3d7/exports7.h"
#include "gog_snapshot.h"
#include "d3d7/video_scale.h"
#include "focus_guard.h"
#include "render_link.h"
#include "sky_state.h"
#include "vob_probe.h"
#include "probe1e.h"
#include "water_probe.h"
#include "model_probe.h"
#include "model_frame.h"
#include "vob_frame.h"
#include "world_extract.h"
#include "preview_frame.h"
#include "world_frame.h"
#include "texture_feed.h"
#include "g2_addresses.h"
#include <string.h>
#include <wchar.h>

extern "C" void* g_fn[kExportCount] = {};
static ReentrantOnce g_once;

// Loads a texture now, on the game's own thread (the game never loads those of rooms it does not draw).
static void LoadTextureNow(uintptr_t tex) {
    __try {
        void* man = *(void**)g2::Var_ResourceManager;
        char type[32];
        if (!VtableRttiName(*(const void* const*)tex, type, sizeof(type)) || strcmp(type, ".?AVzCTex_D3D@@") != 0) return;   // freed
        if (!man || (*(const uint8_t*)(tex + 0x4C) & 3) != 0) return;   // cache state: 0 = not loaded, not queued
        ((int(__fastcall*)(void*, void*, uintptr_t, float))g2::zCResourceManager_CacheIn)(man, nullptr, tex, -1.0f);
    } __except (EXCEPTION_EXECUTE_HANDLER) { LOG_ONCE("texture feed: loading %08X failed", (uint32_t)tex); }
}

static HMODULE LoadTarget() {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%sddraw_gog.dll", ModuleDir());
    HMODULE m = LoadLibraryW(path);
    if (m) return m;
    Log("g2hook: ddraw_gog.dll not found (error %lu) - using the system ddraw.dll", GetLastError());
    GetSystemDirectoryW(path, MAX_PATH);
    wcscat(path, L"\\ddraw.dll");
    return LoadLibraryW(path);
}

static void InitOnce() {
    FailExports(g_fn);   // a re-entrant call while GOG's wrapper loads gets DDERR_GENERIC, not address 0
    HMODULE target = LoadTarget();
    wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH); wcscat(path, L"\\ddraw.dll");
    HMODULE sys = LoadLibraryW(path);
    ResolveExports(target, sys, g_fn);   // never leaves an entry null
    uint32_t checksum = LoadedExeChecksum();
    ExeBuild build = IdentifyChecksum(checksum);
    RendererMode mode = ReadRendererMode(build);   // read once, before the first export runs
    Log("renderer: %s", ModeName(mode));
    if (mode == RendererMode::D3D12) {   // snapshots are taken at Present
        InstallOwnExports(g_fn);
        if (!InstallBinkCopyHook(GetModuleHandleW(nullptr))) Log("video: BinkCopyToBuffer import not found - videos stay unscaled");
    }
    else if (build != ExeBuild::Unknown) InstallGogSnapshot(g_fn);   // GOG's wrapper renders: read its back buffer at Flip
    if (WantFocusGuard(build != ExeBuild::Unknown, IniInt("Window", "FocusGuard", 1)))   // alt-tab: no focus grabs from behind
        InstallFocusGuard(GetModuleHandleW(nullptr), mode == RendererMode::D3D12);
    if (IniInt("Debug", "TraceD3D7", 0)) TraceInstallExports(g_fn);
    char worldSource[16];
    IniStr("World", "Source", "engine", worldSource, sizeof(worldSource));
    bool engineWorld = mode == RendererMode::D3D12 && build != ExeBuild::Unknown && _stricmp(worldSource, "engine") == 0;
    if (engineWorld && !LinkStart(ModuleDir())) {
        Log("world: g2render link down - the world stays on the stream");
        engineWorld = false;
    }
    if (engineWorld) WorldFrameInstall(nullptr, IniInt("World", "DeadlineMs", 20));
    {   // [Look] (Phase 1F): Tonemap=filmic|off, Exposure (float, default 1.0)
        char tm[16] = {}, ex[16] = {};
        IniStr("Look", "Tonemap", "filmic", tm, sizeof(tm));
        IniStr("Look", "Exposure", "1.0", ex, sizeof(ex));
        WorldFrameSetLook(_stricmp(tm, "off") != 0, (float)atof(ex));
    }
    char vobSource[16];
    IniStr("Vobs", "Source", "engine", vobSource, sizeof(vobSource));
    VobFrameEnable(engineWorld && _stricmp(vobSource, "engine") == 0);   // Phase 1C: g2render draws static-mesh objects
    Log("vobs: %s", engineWorld && _stricmp(vobSource, "engine") == 0 ? "g2render draws static objects" : "the stream draws every object");
    if (engineWorld && memcmp((const void*)g2::zCResourceManager_CacheIn, g2::zCResourceManager_CacheIn_head, sizeof(g2::zCResourceManager_CacheIn_head)) == 0)
        TextureFeedSetLoader(&LoadTextureNow);
    char vegSource[16];
    IniStr("Vegetation", "Source", "engine", vegSource, sizeof(vegSource));
    VobFrameEnableVegetation(_stricmp(vegSource, "engine") == 0);   // Phase 1E: wind-animated trees and grass
    char windAmp[16];
    IniStr("Wind", "Amplitude", "1.0", windAmp, sizeof(windAmp));
    VobFrameSetWindScale((float)atof(windAmp));
    WorldTreesEnable(engineWorld && _stricmp(vegSource, "engine") == 0, (float)atof(windAmp));   // the level mesh's own trees
    Log("vegetation: %s", _stricmp(vegSource, "engine") == 0 ? "g2render draws swaying plants" : "the stream draws swaying plants");
    char clutterOn[16], clutterDensity[16], clutterRadius[16], clutterMats[256];   // Phase 1E: grass around the player
    IniStr("Clutter", "Enable", "1", clutterOn, sizeof(clutterOn));
    IniStr("Clutter", "Density", "6", clutterDensity, sizeof(clutterDensity));
    IniStr("Clutter", "Radius", "120", clutterRadius, sizeof(clutterRadius));
    IniStr("Clutter", "Materials", "GRASS,WIESE,MOOS,WALDBODEN,FOREST", clutterMats, sizeof(clutterMats));
    const bool clutter = engineWorld && atoi(clutterOn) != 0;
    WorldClutterMaterials(clutter ? clutterMats : "");
    WorldFrameSetClutter(clutter ? (float)atof(clutterDensity) : 0.0f, (float)atof(clutterRadius));
    Log("clutter: %s", clutter ? "g2render scatters grass" : "off");
    char skySource[16];
    IniStr("Sky", "Source", "engine", skySource, sizeof(skySource));
    const bool sky = engineWorld && _stricmp(skySource, "engine") == 0;
    char cloudAmount[16];
    IniStr("Sky", "Clouds", "1.0", cloudAmount, sizeof(cloudAmount));
    SkyStateEnable(sky, (float)atof(cloudAmount));   // Phase 1G
    Log("sky: %s", sky ? "g2render draws it" : "the game draws it");
    char effectSource[16], glow[16];
    IniStr("Effects", "Source", "engine", effectSource, sizeof(effectSource));
    IniStr("Effects", "Glow", "1.0", glow, sizeof(glow));
    const bool effects = sky && _stricmp(effectSource, "engine") == 0;   // over the game's own sky g2render's picture has no pixels
    EffectFrameEnable(effects);   // Phase 1H
    WorldFrameSetGlow((float)atof(glow));
    Log("effects: %s", effects ? "g2render draws them" : "the game draws them");
    char waterSource[16];
    IniStr("Water", "Source", "engine", waterSource, sizeof(waterSource));
    const bool water = sky && _stricmp(waterSource, "engine") == 0;   // it mirrors g2render's sky
    WorldFrameSetWater(water);    // Phase 1F
    Log("water: %s", water ? "g2render draws it" : "the game draws it");
    char upscaler[16], upscaleQuality[16];
    IniStr("Upscale", "Mode", "auto", upscaler, sizeof(upscaler));
    IniStr("Upscale", "Quality", "native", upscaleQuality, sizeof(upscaleQuality));
    WorldFrameSetUpscale(UpscaleFromNames(upscaler, upscaleQuality, (uint32_t)IniInt("Upscale", "Model", 0)));   // Phase 2
    char frameGen[16];
    IniStr("Upscale", "FrameGen", "off", frameGen, sizeof(frameGen));
    WorldFrameSetFrameGen(FrameGenFromName(frameGen));
    Log("upscaling: %s, %s; frame generation: %s", upscaler, upscaleQuality, frameGen);
    char previewSource[16];
    IniStr("Previews", "Source", "engine", previewSource, sizeof(previewSource));
    const bool previews = engineWorld && _stricmp(previewSource, "engine") == 0;
    PreviewFrameEnable(previews);   // Phase 1E: inventory, chest and trade items
    Log("previews: %s", previews ? "g2render draws inventory items" : "the stream draws inventory items");
    const bool known = mode == RendererMode::D3D12 && build != ExeBuild::Unknown;
    const bool diagonal = known && IniInt("Movement", "Diagonal", 1) != 0;   // forward/back + strafe run diagonally
    InputHookEnable(known && (IniInt("Debug", "InputTrace", 1) != 0 || diagonal));
    if (known) DrawOriginInstall(engineWorld, IniInt("Camera", "SmoothVertical", 1) != 0, diagonal);   // [Debug] DrawOrigins
    char modelSource[16];   // Phase 1D: [Models] Source=engine - g2render draws characters and animals
    IniStr("Models", "Source", "engine", modelSource, sizeof(modelSource));
    const bool engineModels = engineWorld && _stricmp(modelSource, "engine") == 0;
    ModelFrameEnable(engineModels);
    Log("models: %s", engineModels ? "g2render draws characters and animals" : "the stream draws characters and animals");
    const bool vobProbe = IniInt("Debug", "VobProbe", 0) != 0;
    WaterProbeEnable(IniInt("Debug", "WaterProbe", 0) != 0);
    Probe1EEnable(IniInt("Debug", "Probe1E", 0) != 0);   // Phase 1E Task 1
    if (mode == RendererMode::D3D12 && build != ExeBuild::Unknown && (engineModels || IniInt("Debug", "ModelProbe", 0) != 0))
        ModelProbeInstall(IniInt("Debug", "ModelProbe", 0) != 0);
    if (mode == RendererMode::D3D12 && build != ExeBuild::Unknown && (vobProbe || engineWorld)) VobProbeInstall(vobProbe);
    if (known) AutoTestInstall();
    G2HookInitWithChecksum(checksum);
}

extern "C" void __stdcall EnsureInit() { g_once.Run(InitOnce); }

#define FWD(name, idx) \
    extern "C" __declspec(naked) void Fwd_##name() { \
        __asm pushad \
        __asm call EnsureInit \
        __asm popad \
        __asm jmp dword ptr [g_fn + 4 * idx] \
    }
FWD(AcquireDDThreadLock, 0)
FWD(CompleteCreateSysmemSurface, 1)
FWD(D3DParseUnknownCommand, 2)
FWD(DDInternalLock, 3)
FWD(DDInternalUnlock, 4)
FWD(DirectDrawCreate, 5)
FWD(DirectDrawCreateClipper, 6)
FWD(DirectDrawCreateEx, 7)
FWD(DirectDrawEnumerateA, 8)
FWD(DirectDrawEnumerateExA, 9)
FWD(DirectDrawEnumerateExW, 10)
FWD(DirectDrawEnumerateW, 11)
FWD(DllGetClassObject, 12)
FWD(ReleaseDDThreadLock, 13)

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
    if (reason == DLL_PROCESS_DETACH) {
        if (IniInt("Debug", "TraceD3D7", 0)) TraceDump("exit");
        LogProcessDetach(reserved);
    }
    return TRUE;
}
