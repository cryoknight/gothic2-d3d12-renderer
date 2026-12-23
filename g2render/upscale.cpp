#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string>
#include "device.h"
#include "log.h"
#include "upscale.h"
#include "upscale_libs.h"
#ifndef G2_NO_FFX
#include "ffx_api.h"
#include "ffx_api_types.h"
#include "dx12/ffx_api_dx12.h"
#include "ffx_upscale.h"
#endif

namespace g2r {
namespace {
uint32_t g_avail = 0;
bool g_ngxUp = false;
char g_fsrName[64] = "FSR";
struct Setup {
    UpscaleMode mode = UpscaleMode::Off;
    uint32_t quality = 0, preset = 0, rw = 0, rh = 0, ow = 0, oh = 0;
    bool operator==(const Setup& o) const {
        return mode == o.mode && quality == o.quality && preset == o.preset && rw == o.rw && rh == o.rh && ow == o.ow && oh == o.oh;
    }
};
Setup g_made;          // what the living feature was made for
bool g_failed = false; // that setup could not be made: not tried again
#ifndef G2_NO_NGX
NVSDK_NGX_Parameter* g_params = nullptr;
NVSDK_NGX_Handle* g_dlss = nullptr;
#endif
#ifndef G2_NO_FFX
HMODULE g_ffxDll = nullptr;
PfnFfxCreateContext g_ffxCreate = nullptr;
PfnFfxDestroyContext g_ffxDestroy = nullptr;
PfnFfxQuery g_ffxQuery = nullptr;
PfnFfxDispatch g_ffxDispatch = nullptr;
ffxContext g_fsr = nullptr;
#endif

void InitDlss(const wchar_t* dir) {
#ifndef G2_NO_NGX
    if (GetFileAttributesW((std::wstring(dir) + L"\\nvngx_dlss.dll").c_str()) == INVALID_FILE_ATTRIBUTES) { RLog("DLSS: nvngx_dlss.dll is not installed"); return; }
    NVSDK_NGX_FeatureCommonInfo info = {};
    const wchar_t* paths[] = {dir};
    info.PathListInfo.Path = paths;
    info.PathListInfo.Length = 1;
    info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF;
    NVSDK_NGX_Result r = NVSDK_NGX_D3D12_Init_with_ProjectID("3ee99f46-6449-495c-827e-886cfddfe8ec", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", dir, Device(), &info);
    if (NVSDK_NGX_FAILED(r)) { RLog("DLSS: not available (0x%08X) - no RTX card, or an old driver", (unsigned)r); return; }
    g_ngxUp = true;
    int ok = 0;
    if (NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&g_params))) { g_params = nullptr; RLog("DLSS: no capability parameters"); return; }
    NVSDK_NGX_Parameter_GetI(g_params, NVSDK_NGX_Parameter_SuperSampling_Available, &ok);
    if (!ok) { RLog("DLSS: not available on this graphics card or driver"); return; }
    g_avail |= 1;
#else
    (void)dir;
#endif
}
void InitFsr(const wchar_t* dir) {
#ifndef G2_NO_FFX
    if (GetFileAttributesW((std::wstring(dir) + L"\\amd_fidelityfx_upscaler_dx12.dll").c_str()) == INVALID_FILE_ATTRIBUTES) { RLog("FSR: amd_fidelityfx_upscaler_dx12.dll is not installed"); return; }
    g_ffxDll = LoadLibraryExW((std::wstring(dir) + L"\\amd_fidelityfx_loader_dx12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!g_ffxDll) { RLog("FSR: amd_fidelityfx_loader_dx12.dll is not installed"); return; }
    g_ffxCreate = (PfnFfxCreateContext)GetProcAddress(g_ffxDll, "ffxCreateContext");
    g_ffxDestroy = (PfnFfxDestroyContext)GetProcAddress(g_ffxDll, "ffxDestroyContext");
    g_ffxQuery = (PfnFfxQuery)GetProcAddress(g_ffxDll, "ffxQuery");
    g_ffxDispatch = (PfnFfxDispatch)GetProcAddress(g_ffxDll, "ffxDispatch");
    if (!g_ffxCreate || !g_ffxDestroy || !g_ffxQuery || !g_ffxDispatch) { RLog("FSR: the loader lacks functions"); return; }
    uint64_t n = 8, ids[8] = {};
    const char* names[8] = {};
    ffxQueryDescGetVersions q = {};
    q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    q.device = Device();
    q.outputCount = &n; q.versionIds = ids; q.versionNames = names;
    if (g_ffxQuery(nullptr, &q.header) != FFX_API_RETURN_OK || !n) { RLog("FSR: no version runs on this graphics card"); return; }
    if (names[0]) snprintf(g_fsrName, sizeof(g_fsrName), "FSR %s", names[0]);
    g_avail |= 2;
#else
    (void)dir;
#endif
}
bool Make(ID3D12GraphicsCommandList* cl, const Setup& s) {
    if (s.mode == UpscaleMode::Dlss) {
#ifndef G2_NO_NGX
        static const NVSDK_NGX_PerfQuality_Value kQuality[5] = {NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_Balanced,
                                                                NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance};
        NVSDK_NGX_DLSS_Create_Params c = {};
        c.Feature.InWidth = s.rw; c.Feature.InHeight = s.rh;
        c.Feature.InTargetWidth = s.ow; c.Feature.InTargetHeight = s.oh;
        c.Feature.InPerfQualityValue = kQuality[s.quality < 5 ? s.quality : 1];
        c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
        for (const char* k : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                              NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance})
            NVSDK_NGX_Parameter_SetUI(g_params, k, s.preset);
        const NVSDK_NGX_Result r = NGX_D3D12_CREATE_DLSS_EXT(cl, 1, 1, &g_dlss, g_params, &c);
        if (NVSDK_NGX_FAILED(r)) { g_dlss = nullptr; RLog("DLSS: could not be set up (0x%08X)", (unsigned)r); return false; }
        return true;
#endif
    }
    if (s.mode == UpscaleMode::Fsr) {
#ifndef G2_NO_FFX
        ffxCreateBackendDX12Desc b = {};
        b.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        b.device = Device();
        ffxCreateContextDescUpscale c = {};
        c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        c.header.pNext = &b.header;
        c.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
        c.maxRenderSize = {s.rw, s.rh};
        c.maxUpscaleSize = {s.ow, s.oh};
        const ffxReturnCode_t r = g_ffxCreate(&g_fsr, &c.header, nullptr);
        if (r != FFX_API_RETURN_OK) { g_fsr = nullptr; RLog("FSR: could not be set up (%u)", (unsigned)r); return false; }
        return true;
#endif
    }
    (void)cl;
    return false;
}
}  // namespace

void UpscaleInit(const wchar_t* dir) {
    g_avail = 0;
    InitDlss(dir);
    InitFsr(dir);
    RLog("upscalers: DLSS %s, %s %s", g_avail & 1 ? "ready" : "unavailable", g_fsrName, g_avail & 2 ? "ready" : "unavailable");
}
uint32_t UpscaleAvailable() { return g_avail; }
#ifndef G2_NO_NGX
NVSDK_NGX_Parameter* NgxParameters() { return g_params; }
#endif
#ifndef G2_NO_FFX
HMODULE FfxLoader() { return g_ffxDll; }
#else
HMODULE FfxLoader() { return nullptr; }
#endif
const char* UpscaleName(UpscaleMode m) { return m == UpscaleMode::Dlss ? "DLSS" : m == UpscaleMode::Fsr ? g_fsrName : "Off"; }
float UpscaleRatio(uint32_t quality) {
    static const float k[5] = {1.0f, 1.5f, 1.7f, 2.0f, 3.0f};
    return quality < 5 ? k[quality] : 1.0f;
}
bool UpscaleNeedsIdle(UpscaleMode m, uint32_t quality, uint32_t preset, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
    return !(g_made == Setup{m, quality, preset, rw, rh, ow, oh}) && g_made.mode != UpscaleMode::Off;
}

bool UpscaleRecord(ID3D12GraphicsCommandList* cl, UpscaleMode m, uint32_t quality, uint32_t preset, const UpscaleInputs& in) {
    if (m == UpscaleMode::Off || !(g_avail & (uint32_t)m)) return false;
    const Setup want = {m, quality, preset, in.renderW, in.renderH, in.outW, in.outH};
    bool fresh = false;
    if (!(g_made == want)) {
        UpscaleRelease();
        g_made = want;
        g_failed = !Make(cl, want);
        if (g_failed) g_avail &= ~(uint32_t)m;   // from the next frame on the plain picture
        fresh = true;
        if (!g_failed) RLog("%s: %ux%u -> %ux%u", UpscaleName(m), in.renderW, in.renderH, in.outW, in.outH);
    }
    if (g_failed) return false;
    if (m == UpscaleMode::Dlss) {
#ifndef G2_NO_NGX
        NVSDK_NGX_D3D12_DLSS_Eval_Params e = {};
        e.Feature.pInColor = in.color;
        e.Feature.pInOutput = in.output;
        e.pInDepth = in.depth;
        e.pInMotionVectors = in.motion;
        e.pInBiasCurrentColorMask = in.reactive;
        e.InJitterOffsetX = in.jitter[0];
        e.InJitterOffsetY = in.jitter[1];
        e.InRenderSubrectDimensions = {in.renderW, in.renderH};
        e.InReset = in.reset || fresh;
        e.InMVScaleX = e.InMVScaleY = 1;
        e.InPreExposure = e.InExposureScale = 1;
        e.InFrameTimeDeltaInMsec = in.dtMs;
        const NVSDK_NGX_Result r = NGX_D3D12_EVALUATE_DLSS_EXT(cl, g_dlss, g_params, &e);
        if (NVSDK_NGX_FAILED(r)) { RLog("DLSS: failed (0x%08X)", (unsigned)r); g_failed = true; g_avail &= ~(uint32_t)m; return false; }
        return true;
#endif
    } else {
#ifndef G2_NO_FFX
        ffxDispatchDescUpscale d = {};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = cl;
        d.color = ffxApiGetResourceDX12(in.color, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        d.depth = ffxApiGetResourceDX12(in.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        d.motionVectors = ffxApiGetResourceDX12(in.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        d.reactive = ffxApiGetResourceDX12(in.reactive, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        d.output = ffxApiGetResourceDX12(in.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.jitterOffset = {in.jitter[0], in.jitter[1]};
        d.motionVectorScale = {1, 1};
        d.renderSize = {in.renderW, in.renderH};
        d.upscaleSize = {in.outW, in.outH};
        d.enableSharpening = true;
        d.sharpness = 0.2f;
        d.frameTimeDelta = in.dtMs;
        d.preExposure = 1;
        d.reset = in.reset || fresh;
        d.cameraNear = in.nearZ;
        d.cameraFar = in.farZ;
        d.cameraFovAngleVertical = in.fovY;
        d.viewSpaceToMetersFactor = 0.01f;   // cm
        const ffxReturnCode_t r = g_ffxDispatch(&g_fsr, &d.header);
        if (r != FFX_API_RETURN_OK) { RLog("FSR: failed (%u)", (unsigned)r); g_failed = true; g_avail &= ~(uint32_t)m; return false; }
        return true;
#endif
    }
    return false;
}

void UpscaleRelease() {
#ifndef G2_NO_NGX
    if (g_dlss) NVSDK_NGX_D3D12_ReleaseFeature(g_dlss);
    g_dlss = nullptr;
#endif
#ifndef G2_NO_FFX
    if (g_fsr) g_ffxDestroy(&g_fsr, nullptr);
    g_fsr = nullptr;
#endif
    g_made = {};
    g_failed = false;
}
void UpscaleShutdown() {
    UpscaleRelease();
#ifndef G2_NO_NGX
    if (g_params) NVSDK_NGX_D3D12_DestroyParameters(g_params);
    g_params = nullptr;
    if (g_ngxUp) NVSDK_NGX_D3D12_Shutdown1(Device());
#endif
    g_ngxUp = false;
    g_avail = 0;   // the loader stays: FreeLibrary during shutdown gains nothing
}
}  // namespace g2r
