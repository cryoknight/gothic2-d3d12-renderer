#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "device.h"
#include "framegen.h"
#include "log.h"
#include "upscale_libs.h"
#ifndef G2_NO_NGX
#include "nvsdk_ngx_defs_dlssg.h"
#include "nvsdk_ngx_params_dlssg.h"
#include "nvsdk_ngx_helpers_dlssg_d3d.h"
#endif
#ifndef G2_NO_FFX
#include "ffx_api.h"
#include "ffx_api_types.h"
#include "dx12/ffx_api_dx12.h"
#include "ffx_framegeneration.h"
#endif

namespace g2r {
namespace {
uint32_t g_avail = 0;
char g_note[96] = "";
struct Setup { uint32_t mode, rw, rh, ow, oh; } g_made = {};   // what the living feature was made for
bool Same(const Setup& a, const Setup& b) { return !memcmp(&a, &b, sizeof(a)); }
#ifndef G2_NO_NGX
NVSDK_NGX_Handle* g_dlssg = nullptr;
#endif
#ifndef G2_NO_FFX
PfnFfxCreateContext g_create = nullptr;
PfnFfxDestroyContext g_destroy = nullptr;
PfnFfxQuery g_query = nullptr;
PfnFfxConfigure g_configure = nullptr;
PfnFfxDispatch g_dispatch = nullptr;
ffxContext g_fsr = nullptr;
#endif
bool Installed(const wchar_t* dir, const wchar_t* file) {
    return GetFileAttributesW((std::wstring(dir) + L"\\" + file).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool Make(ID3D12GraphicsCommandList* cl, const Setup& s) {
    if (s.mode == 1) {
#ifndef G2_NO_NGX
        NVSDK_NGX_DLSSG_Create_Params c = {};
        c.Width = s.ow; c.Height = s.oh;
        c.NativeBackbufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        c.RenderWidth = s.rw; c.RenderHeight = s.rh;
        const NVSDK_NGX_Result r = NGX_D3D12_CREATE_DLSSG(cl, 1, 1, &g_dlssg, NgxParameters(), &c);
        if (NVSDK_NGX_FAILED(r)) { g_dlssg = nullptr; RLog("DLSS frame generation: could not be set up (0x%08X)", (unsigned)r); return false; }
        return true;
#endif
    } else {
#ifndef G2_NO_FFX
        ffxCreateContextDescFrameGeneration c = {};
        c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
        c.displaySize = {s.ow, s.oh};
        c.maxRenderSize = {s.rw, s.rh};
        c.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
        ffxCreateBackendDX12Desc b = {};
        b.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        b.device = Device();
        c.header.pNext = &b.header;
        const ffxReturnCode_t r = g_create(&g_fsr, &c.header, nullptr);
        if (r != FFX_API_RETURN_OK) { g_fsr = nullptr; RLog("FSR frame generation: could not be set up (%u)", (unsigned)r); return false; }
        return true;
#endif
    }
    (void)cl;
    return false;
}

bool Dlss(ID3D12GraphicsCommandList* cl, const BetweenInputs& in) {
#ifndef G2_NO_NGX
    NVSDK_NGX_D3D12_DLSSG_Eval_Params e = {};
    e.pBackbuffer = in.final; e.pHudless = in.world;
    e.pDepth = in.depth; e.pMVecs = in.motion;
    e.pOutputInterpFrame = in.output;
    NVSDK_NGX_DLSSG_Opt_Eval_Params o = {};
    o.multiFrameCount = o.multiFrameIndex = 1;
    memcpy(o.cameraViewToClip, in.viewToClip, 64);
    memcpy(o.clipToCameraView, in.clipToView, 64);
    memcpy(o.clipToPrevClip, in.clipToPrevClip, 64);
    memcpy(o.prevClipToClip, in.prevClipToClip, 64);
    for (int i = 0; i < 4; ++i) o.clipToLensClip[i][i] = 1;
    o.jitterOffset[0] = in.jitter[0]; o.jitterOffset[1] = in.jitter[1];
    o.mvecScale[0] = 1.0f / in.renderW; o.mvecScale[1] = 1.0f / in.renderH;   // render pixels -> the whole picture
    o.cameraUp[1] = o.cameraRight[0] = o.cameraFwd[2] = 1;
    o.cameraNear = in.nearZ; o.cameraFar = in.farZ; o.cameraFOV = in.fovY; o.cameraAspectRatio = (float)in.outW / in.outH;
    o.cameraMotionIncluded = true;
    o.reset = in.reset;
    const NVSDK_NGX_Result r = NGX_D3D12_EVALUATE_DLSSG(cl, g_dlssg, NgxParameters(), &e, &o);
    if (NVSDK_NGX_FAILED(r)) { RLog("DLSS frame generation: failed (0x%08X)", (unsigned)r); return false; }
    return true;
#else
    (void)cl; (void)in;
    return false;
#endif
}
bool Fsr(ID3D12GraphicsCommandList* cl, const BetweenInputs& in) {
#ifndef G2_NO_FFX
    // Without this, or without its flag (there is no FFX swap chain), FSR hands back the current picture.
    ffxConfigureDescFrameGeneration c = {};
    c.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    c.frameGenerationEnabled = true;
    c.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    c.HUDLessColor = ffxApiGetResourceDX12(in.world, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    c.generationRect = {0, 0, (int32_t)in.outW, (int32_t)in.outH};
    c.frameID = in.frameId;
    ffxReturnCode_t r = g_configure(&g_fsr, &c.header);
    if (r != FFX_API_RETURN_OK) { RLog("FSR frame generation: configuring failed (%u)", (unsigned)r); return false; }
    ffxDispatchDescFrameGenerationPrepareV2 p = {};
    p.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
    p.frameID = in.frameId;
    p.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    p.commandList = cl;
    p.renderSize = {in.renderW, in.renderH};
    p.jitterOffset = {in.jitter[0], in.jitter[1]};
    p.motionVectorScale = {1, 1};
    p.frameTimeDelta = in.dtMs;
    p.reset = in.reset;
    p.cameraNear = in.nearZ; p.cameraFar = in.farZ;
    p.cameraFovAngleVertical = in.fovY;
    p.viewSpaceToMetersFactor = 0.01f;   // cm
    p.depth = ffxApiGetResourceDX12(in.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    p.motionVectors = ffxApiGetResourceDX12(in.motion, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    p.cameraUp[1] = p.cameraRight[0] = p.cameraForward[2] = 1;
    r = g_dispatch(&g_fsr, &p.header);
    if (r != FFX_API_RETURN_OK) { RLog("FSR frame generation: preparing failed (%u)", (unsigned)r); return false; }
    ffxDispatchDescFrameGeneration d = {};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    d.commandList = cl;
    d.presentColor = ffxApiGetResourceDX12(in.final, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.outputs[0] = ffxApiGetResourceDX12(in.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.numGeneratedFrames = 1;
    d.reset = in.reset;
    d.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    d.minMaxLuminance[1] = 1;
    d.generationRect = {0, 0, (int32_t)in.outW, (int32_t)in.outH};
    d.frameID = in.frameId;
    r = g_dispatch(&g_fsr, &d.header);
    if (r != FFX_API_RETURN_OK) { RLog("FSR frame generation: failed (%u)", (unsigned)r); return false; }
    return true;
#else
    (void)cl; (void)in;
    return false;
#endif
}
}  // namespace

void FrameGenInit(const wchar_t* dir) {
    g_avail = 0;
    strcpy_s(g_note, "this version was built without DLSS");
#ifndef G2_NO_NGX
    int ok = 0, driver = 0;
    if (!Installed(dir, L"nvngx_dlssg.dll")) strcpy_s(g_note, "nvngx_dlssg.dll is not installed");
    else if (!Installed(dir, L"nvngx_dlss.dll")) strcpy_s(g_note, "nvngx_dlss.dll is not installed");
    else if (!NgxParameters()) strcpy_s(g_note, "needs a GeForce RTX card");
    else {
        NVSDK_NGX_Parameter_GetI(NgxParameters(), NVSDK_NGX_Parameter_FrameGeneration_Available, &ok);
        NVSDK_NGX_Parameter_GetI(NgxParameters(), NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &driver);
        if (ok) { g_avail |= 1; g_note[0] = 0; }
        else if (driver) strcpy_s(g_note, "needs a newer graphics driver");
        else {
            int why = 0;
            NVSDK_NGX_Parameter_GetI(NgxParameters(), NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &why);
            RLog("DLSS frame generation: refused with 0x%08X", (unsigned)why);
            strcpy_s(g_note, "needs an RTX 40 card or newer and Windows' hardware-accelerated GPU scheduling");
        }
    }
#endif
#ifndef G2_NO_FFX
    if (FfxLoader() && Installed(dir, L"amd_fidelityfx_framegeneration_dx12.dll")) {
        g_create = (PfnFfxCreateContext)GetProcAddress(FfxLoader(), "ffxCreateContext");
        g_destroy = (PfnFfxDestroyContext)GetProcAddress(FfxLoader(), "ffxDestroyContext");
        g_query = (PfnFfxQuery)GetProcAddress(FfxLoader(), "ffxQuery");
        g_configure = (PfnFfxConfigure)GetProcAddress(FfxLoader(), "ffxConfigure");
        g_dispatch = (PfnFfxDispatch)GetProcAddress(FfxLoader(), "ffxDispatch");
        uint64_t n = 8, ids[8] = {};
        const char* names[8] = {};
        ffxQueryDescGetVersions q = {};
        q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
        q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
        q.device = Device();
        q.outputCount = &n; q.versionIds = ids; q.versionNames = names;
        if (g_create && g_destroy && g_query && g_configure && g_dispatch && g_query(nullptr, &q.header) == FFX_API_RETURN_OK && n) g_avail |= 2;
    }
#endif
    RLog("frame generation: DLSS %s%s%s, FSR %s", g_avail & 1 ? "ready" : "unavailable", g_note[0] ? ": " : "", g_note, g_avail & 2 ? "ready" : "unavailable");
}
uint32_t FrameGenAvailable() { return g_avail; }
const char* FrameGenNote() { return g_note; }
bool FrameGenNeedsIdle(uint32_t mode, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) { return g_made.mode && !Same(g_made, {mode, rw, rh, ow, oh}); }

bool FrameGenRecord(ID3D12GraphicsCommandList* cl, uint32_t mode, const BetweenInputs& in) {
    if (!(g_avail & mode) || (mode != 1 && mode != 2)) return false;
    const Setup want = {mode, in.renderW, in.renderH, in.outW, in.outH};
    if (!Same(g_made, want)) {
        FrameGenRelease();
        if (!Make(cl, want)) { g_avail &= ~mode; if (mode == 1) strcpy_s(g_note, "could not be set up"); return false; }
        g_made = want;
        RLog("frame generation: %s, %ux%u", mode == 1 ? "DLSS" : "FSR", in.outW, in.outH);
    }
    if (mode == 1 ? Dlss(cl, in) : Fsr(cl, in)) return true;
    g_avail &= ~mode;
    if (mode == 1) strcpy_s(g_note, "stopped working");
    return false;
}

void FrameGenRelease() {
#ifndef G2_NO_NGX
    if (g_dlssg) NVSDK_NGX_D3D12_ReleaseFeature(g_dlssg);
    g_dlssg = nullptr;
#endif
#ifndef G2_NO_FFX
    if (g_fsr) g_destroy(&g_fsr, nullptr);
    g_fsr = nullptr;
#endif
    g_made = {};
}
}  // namespace g2r
