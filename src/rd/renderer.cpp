// D3D12 backend: scene render target at the game's display-mode size, presented (scaled, gamma ramp) into a
// flip-model swap chain on the game window. Structure adapted from the user's Drakan wrapper backend
// (upload ring per frame, PSO cache keyed by fixed-function state, staging SRV heap + per-frame GPU tables).
#define NOMINMAX
#include "../frame_pace.h"
#include "rd/renderer.h"
#include "rd/shaders.h"
#include "ipc/g2ipc.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <map>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

using Microsoft::WRL::ComPtr;

namespace rd {

DrawState::DrawState() {
    float* ms[] = {world, view, proj, texm[0], texm[1]};
    for (float* m : ms) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
}

struct Tex {
    ComPtr<ID3D12Resource> res;
    UINT w = 0, h = 0, levels = 1;
    DXGI_FORMAT fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
    UINT srv = 0;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COPY_DEST;
};

namespace {
const UINT kFrames = 2;
const UINT kSwapBuffers = 3;
const UINT64 kRingSize = 48ull << 20;
const UINT kStagingSrv = 16384;
const UINT kGpuSrvPerFrame = 16384;
const UINT kSamplerHeap = 2048;
const DXGI_FORMAT kRtFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

struct Frame {
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12Resource> ring;
    uint8_t* ringCpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS ringGpu = 0;
    UINT64 ringOff = 0, fence = 0;
    UINT srvNext = 0;
    std::vector<Tex*> garbage;
};

// constant block = cbuffer C in shaders.h
struct CB {
    float rtSize[4], vpX[4], vpZ[4];
    float world[16], view[16], proj[16], tex0[16], tex1[16];
    uint32_t vsf[4], vsf2[4];
    float fogP[4], ambient[4];
    float matDiffuse[4], matAmbient[4], matSpecular[4], matEmissive[4];
    float lPos[8][4], lDir[8][4], lDif[8][4], lSpec[8][4], lAmb[8][4], lAtt[8][4], lSpot[8][4];
    uint32_t st0[4], st1[4], misc[4];
    float tfactor[4], fogColor[4], blitSrc[4], blitDst[4];
};
static_assert(sizeof(CB) == 94 * 16, "CB layout");

bool g_ready = false;
HWND g_hwnd = nullptr;
ComPtr<IDXGIFactory4> g_factory;
ComPtr<ID3D12Device> g_dev;
ComPtr<ID3D12CommandQueue> g_queue;
ComPtr<IDXGISwapChain3> g_swap;
ComPtr<ID3D12GraphicsCommandList> g_cl;
ComPtr<ID3D12Fence> g_fence;
HANDLE g_fenceEvent = nullptr;
UINT64 g_fenceValue = 0;
Frame g_frame[kFrames];
UINT g_fi = 0;
bool g_listOpen = false;
bool g_tearing = false;
UINT g_swapW = 0, g_swapH = 0;
uint32_t g_frameIndex = 0;

ComPtr<ID3D12DescriptorHeap> g_rtvHeap, g_dsvHeap, g_stagingHeap, g_gpuSrvHeap, g_samplerHeap;
UINT g_rtvInc = 0, g_srvInc = 0, g_sampInc = 0;
std::vector<UINT> g_freeSrv;
UINT g_nextSrv = 0;

ComPtr<ID3D12Resource> g_swapBuf[kSwapBuffers];
ComPtr<ID3D12Resource> g_rt, g_depth;
D3D12_RESOURCE_STATES g_rtState = D3D12_RESOURCE_STATE_RENDER_TARGET;
UINT g_rtW = 0, g_rtH = 0, g_rtSrv = 0;
Tex* g_white = nullptr;
Tex* g_gammaLut = nullptr;
bool g_gammaOn = false;
int g_vsync = 1;                 // [Renderer] VSync, read once at Init
bool g_captureReq = false;
ComPtr<ID3D12Resource> g_capBuf;
UINT g_capW = 0, g_capH = 0, g_capPitch = 0;
bool g_capReady = false;
const UINT kRtvScene = kSwapBuffers;

ComPtr<ID3D12RootSignature> g_rootSig;
ComPtr<ID3DBlob> g_vs3d, g_ps3d, g_vsBlit, g_psBlit, g_psPresent, g_psComposite;
std::map<uint64_t, ComPtr<ID3D12PipelineState>> g_psoCache;
std::map<uint64_t, UINT> g_samplerCache;
UINT g_samplerNext = 0;
ID3D12PipelineState* g_curPso = nullptr;

D3D12_CPU_DESCRIPTOR_HANDLE StagingCpu(UINT i) {
    D3D12_CPU_DESCRIPTOR_HANDLE h = g_stagingHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * g_srvInc; return h;
}
D3D12_CPU_DESCRIPTOR_HANDLE RtvCpu(UINT i) {
    D3D12_CPU_DESCRIPTOR_HANDLE h = g_rtvHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * g_rtvInc; return h;
}
UINT AllocStagingSrv() {
    if (!g_freeSrv.empty()) { UINT i = g_freeSrv.back(); g_freeSrv.pop_back(); return i; }
    if (g_nextSrv >= kStagingSrv) { LOG_ONCE("rd: staging SRV heap exhausted"); return 0; }
    return g_nextSrv++;
}
void Barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r; b.Transition.StateBefore = from; b.Transition.StateAfter = to;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    g_cl->ResourceBarrier(1, &b);
}
void RTState(D3D12_RESOURCE_STATES s) { Barrier(g_rt.Get(), g_rtState, s); g_rtState = s; }
void TexState(Tex* t, D3D12_RESOURCE_STATES s) { Barrier(t->res.Get(), t->state, s); t->state = s; }

void WaitFence(UINT64 v) {
    if (g_fence->GetCompletedValue() < v) { g_fence->SetEventOnCompletion(v, g_fenceEvent); WaitForSingleObject(g_fenceEvent, INFINITE); }
}
void RetireFrame(Frame& f) {
    WaitFence(f.fence);
    for (Tex* t : f.garbage) { g_freeSrv.push_back(t->srv); delete t; }
    f.garbage.clear();
}

void BindTargets() {
    ID3D12DescriptorHeap* heaps[] = {g_gpuSrvHeap.Get(), g_samplerHeap.Get()};
    g_cl->SetDescriptorHeaps(2, heaps);
    g_cl->SetGraphicsRootSignature(g_rootSig.Get());
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = RtvCpu(kRtvScene), dsv = g_dsvHeap->GetCPUDescriptorHandleForHeapStart();
    g_cl->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    D3D12_VIEWPORT vp = {0, 0, (float)g_rtW, (float)g_rtH, 0, 1};
    g_cl->RSSetViewports(1, &vp);
    D3D12_RECT sc = {0, 0, (LONG)g_rtW, (LONG)g_rtH};
    g_cl->RSSetScissorRects(1, &sc);
    g_curPso = nullptr;
}

void EnsureList() {
    if (g_listOpen) return;
    g_cl->Reset(g_frame[g_fi].alloc.Get(), nullptr);
    g_listOpen = true;
    RTState(D3D12_RESOURCE_STATE_RENDER_TARGET);
    BindTargets();
}

UINT64 g_flushes = 0;   // mid-frame submits so far: a draw whose allocations saw one redoes them (see Draw)

void SubmitAndWait() {
    // Mid-frame flush (ring or descriptor space exhausted, readback). Keeps the same frame slot.
    if (!g_listOpen) return;
    ++g_flushes;
    g_cl->Close();
    ID3D12CommandList* l[] = {g_cl.Get()};
    g_queue->ExecuteCommandLists(1, l);
    g_queue->Signal(g_fence.Get(), ++g_fenceValue);
    WaitFence(g_fenceValue);
    g_listOpen = false;
    Frame& f = g_frame[g_fi];
    f.alloc->Reset();
    f.ringOff = 0;
    f.srvNext = 0;
}

uint8_t* RingAlloc(UINT64 size, UINT64 align, D3D12_GPU_VIRTUAL_ADDRESS* gpu, UINT64* off) {
    Frame* f = &g_frame[g_fi];
    UINT64 o = (f->ringOff + align - 1) & ~(align - 1);
    if (o + size > kRingSize) {
        if (size > kRingSize) { Log("rd: ring allocation too large: %llu", (unsigned long long)size); return nullptr; }
        SubmitAndWait();
        EnsureList();
        f = &g_frame[g_fi];
        o = 0;
    }
    f->ringOff = o + size;
    if (gpu) *gpu = f->ringGpu + o;
    if (off) *off = o;
    return f->ringCpu + o;
}

// ---- shaders / root signature / PSOs
typedef HRESULT(WINAPI* PFN_Compile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
PFN_Compile g_compile = nullptr;

bool Compile(const char* entry, const char* target, ComPtr<ID3DBlob>& out) {
    ComPtr<ID3DBlob> err;
    HRESULT hr = g_compile(kShaderSrc, strlen(kShaderSrc), "rd", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &err);
    if (FAILED(hr)) { Log("rd: shader %s failed: %s", entry, err ? (const char*)err->GetBufferPointer() : "?"); return false; }
    return true;
}

bool CreateRootSig() {
    D3D12_DESCRIPTOR_RANGE srv = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
    D3D12_DESCRIPTOR_RANGE smp = {D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 2, 0, 0, 0};
    D3D12_ROOT_PARAMETER p[3] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[0].Descriptor.ShaderRegister = 0; p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1; p[1].DescriptorTable.pDescriptorRanges = &srv; p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[2].DescriptorTable.NumDescriptorRanges = 1; p[2].DescriptorTable.pDescriptorRanges = &smp; p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC d = {3, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) {
        Log("rd: root signature: %s", err ? (const char*)err->GetBufferPointer() : "?"); return false;
    }
    return SUCCEEDED(g_dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_rootSig)));
}

D3D12_BLEND MapBlend(uint8_t b, bool src) {
    switch (b) {
    case 1: return D3D12_BLEND_ZERO; case 2: return D3D12_BLEND_ONE;
    case 3: return D3D12_BLEND_SRC_COLOR; case 4: return D3D12_BLEND_INV_SRC_COLOR;
    case 5: return D3D12_BLEND_SRC_ALPHA; case 6: return D3D12_BLEND_INV_SRC_ALPHA;
    case 7: return D3D12_BLEND_ONE;       // DESTALPHA: the back buffer has no alpha -> 1
    case 8: return D3D12_BLEND_ZERO;      // INVDESTALPHA
    case 9: return D3D12_BLEND_DEST_COLOR; case 10: return D3D12_BLEND_INV_DEST_COLOR;
    case 11: return D3D12_BLEND_SRC_ALPHA_SAT;
    case 12: return src ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_INV_SRC_ALPHA;      // BOTHSRCALPHA
    case 13: return src ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_SRC_ALPHA;      // BOTHINVSRCALPHA
    default: return src ? D3D12_BLEND_ONE : D3D12_BLEND_ZERO;
    }
}

enum PsoKind : uint8_t { PSO_3D = 0, PSO_BLIT = 1, PSO_PRESENT = 2, PSO_COMPOSITE = 3, PSO_BLIT_PREMUL = 4, PSO_FINAL = 5 };   // FINAL: PRESENT into a shared (RGBA) target

uint64_t PsoKey(PsoKind kind, const DrawState* s) {
    uint64_t k = kind;
    if (s) {
        k |= (uint64_t)(s->blend & 1) << 4; k |= (uint64_t)(s->srcBlend & 15) << 5; k |= (uint64_t)(s->dstBlend & 15) << 9;
        k |= (uint64_t)(s->zEnable ? 1 : 0) << 13; k |= (uint64_t)(s->zWrite ? 1 : 0) << 14; k |= (uint64_t)(s->zFunc & 15) << 15;
        k |= (uint64_t)(s->cull & 3) << 19; k |= (uint64_t)(s->topo & 3) << 21; k |= (uint64_t)((uint32_t)(s->zbias & 0xFF)) << 23;
        k |= (uint64_t)(s->vmode == VM_WORLD) << 31;
    }
    return k;
}

ID3D12PipelineState* GetPso(PsoKind kind, const DrawState* s) {
    uint64_t key = PsoKey(kind, s);
    auto it = g_psoCache.find(key);
    if (it != g_psoCache.end()) return it->second.Get();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {};
    d.pRootSignature = g_rootSig.Get();
    static const D3D12_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 44, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = 0xFFFFFFFF;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = kRtFormat;
    d.SampleDesc.Count = 1;
    if (kind == PSO_3D) {
        d.VS = {g_vs3d->GetBufferPointer(), g_vs3d->GetBufferSize()};
        d.PS = {g_ps3d->GetBufferPointer(), g_ps3d->GetBufferSize()};
        d.InputLayout = {il, 6};
        d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        auto& rt = d.BlendState.RenderTarget[0];
        rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        if (s->blend) {
            rt.BlendEnable = TRUE;
            rt.SrcBlend = MapBlend(s->srcBlend, true); rt.DestBlend = MapBlend(s->dstBlend, false); rt.BlendOp = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        d.DepthStencilState.DepthEnable = s->zEnable ? TRUE : FALSE;
        d.DepthStencilState.DepthWriteMask = (s->zEnable && s->zWrite) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        d.DepthStencilState.DepthFunc = (s->zFunc >= 1 && s->zFunc <= 8) ? (D3D12_COMPARISON_FUNC)s->zFunc : D3D12_COMPARISON_FUNC_LESS_EQUAL;
        // D3DCULL_CW = 2 culls clockwise faces, D3DCULL_CCW = 3 counter-clockwise (screen space, y down)
        d.RasterizerState.CullMode = s->cull == 2 ? D3D12_CULL_MODE_FRONT : s->cull == 3 ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
        // D3D7 ZBIAS 0..16: a few depth-buffer steps per unit (D32F at z ~ 1: one unit = 2^-24)
        d.RasterizerState.DepthBias = -s->zbias * 1024;
        d.PrimitiveTopologyType = s->topo == TOPO_LINE ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
                                 : s->topo == TOPO_POINT ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    } else if (kind == PSO_COMPOSITE) {
        d.VS = {g_vsBlit->GetBufferPointer(), g_vsBlit->GetBufferSize()};
        d.PS = {g_psComposite->GetBufferPointer(), g_psComposite->GetBufferSize()};
        d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        {
            auto& rt = d.BlendState.RenderTarget[0];
            rt.BlendEnable = TRUE;
            rt.SrcBlend = D3D12_BLEND_ONE; rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOp = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
        d.DepthStencilState.DepthEnable = TRUE;
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    } else if (kind == PSO_BLIT || kind == PSO_BLIT_PREMUL) {
        d.VS = {g_vsBlit->GetBufferPointer(), g_vsBlit->GetBufferSize()};
        d.PS = {g_psBlit->GetBufferPointer(), g_psBlit->GetBufferSize()};
        d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        auto& rt = d.BlendState.RenderTarget[0];
        rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        if (kind == PSO_BLIT_PREMUL) {   // Phase 1E previews: premultiplied over the screen
            rt.BlendEnable = TRUE;
            rt.SrcBlend = D3D12_BLEND_ONE; rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOp = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_ZERO; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        }
    } else {
        d.VS = {g_vsBlit->GetBufferPointer(), g_vsBlit->GetBufferSize()};
        d.PS = {g_psPresent->GetBufferPointer(), g_psPresent->GetBufferSize()};
        d.DSVFormat = DXGI_FORMAT_UNKNOWN;
        if (kind == PSO_FINAL) d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    ComPtr<ID3D12PipelineState> pso;
    HRESULT hr = g_dev->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso));
    if (FAILED(hr)) { Log("rd: CreateGraphicsPipelineState failed %08lX (key %llX)", hr, (unsigned long long)key); return nullptr; }
    g_psoCache[key] = pso;
    return pso.Get();
}

// ---- samplers / SRV tables
void FillSampler(D3D12_SAMPLER_DESC& d, const Sampler& s) {
    auto addr = [](uint8_t a) {
        switch (a) { case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR; case 3: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                     case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER; default: return D3D12_TEXTURE_ADDRESS_MODE_WRAP; }
    };
    memset(&d, 0, sizeof(d));
    d.AddressU = addr(s.addrU); d.AddressV = addr(s.addrV); d.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    bool magLin = s.mag >= 2, minLin = s.min >= 2, mipLin = s.mip == 3;   // D3DTFG/N_* (1 point, 2 linear, 3+ aniso), D3DTFP_*
    if ((s.mag >= 5 || s.min >= 3) && s.maxAniso > 1) { d.Filter = D3D12_FILTER_ANISOTROPIC; d.MaxAnisotropy = std::min<UINT>(16, s.maxAniso); }
    else d.Filter = (D3D12_FILTER)((minLin ? 0x10 : 0) | (magLin ? 0x4 : 0) | (mipLin ? 0x1 : 0));
    d.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    d.MinLOD = 0; d.MaxLOD = s.mip <= 1 ? 0.0f : D3D12_FLOAT32_MAX;
}
uint64_t SampKey(const Sampler& s) { uint64_t k; memcpy(&k, &s, 8); return k; }

D3D12_GPU_DESCRIPTOR_HANDLE SamplerTable(const Sampler& a, const Sampler& b) {
    uint64_t key = SampKey(a) * 1099511628211ull ^ SampKey(b);
    UINT idx;
    auto it = g_samplerCache.find(key);
    if (it != g_samplerCache.end()) idx = it->second;
    else {
        if (g_samplerNext + 2 > kSamplerHeap) { LOG_ONCE("rd: sampler heap exhausted"); idx = 0; }
        else {
            idx = g_samplerNext; g_samplerNext += 2;
            D3D12_SAMPLER_DESC d;
            D3D12_CPU_DESCRIPTOR_HANDLE h = g_samplerHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)idx * g_sampInc;
            FillSampler(d, a); g_dev->CreateSampler(&d, h);
            h.ptr += g_sampInc;
            FillSampler(d, b); g_dev->CreateSampler(&d, h);
        }
        g_samplerCache[key] = idx;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE g = g_samplerHeap->GetGPUDescriptorHandleForHeapStart(); g.ptr += (UINT64)idx * g_sampInc;
    return g;
}

D3D12_GPU_DESCRIPTOR_HANDLE SrvTable(UINT srvA, UINT srvB) {
    Frame& f = g_frame[g_fi];
    if (f.srvNext + 2 > kGpuSrvPerFrame) { SubmitAndWait(); EnsureList(); }
    UINT base = g_fi * kGpuSrvPerFrame + g_frame[g_fi].srvNext;
    g_frame[g_fi].srvNext += 2;
    D3D12_CPU_DESCRIPTOR_HANDLE dst = g_gpuSrvHeap->GetCPUDescriptorHandleForHeapStart(); dst.ptr += (SIZE_T)base * g_srvInc;
    g_dev->CopyDescriptorsSimple(1, dst, StagingCpu(srvA), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    dst.ptr += g_srvInc;
    g_dev->CopyDescriptorsSimple(1, dst, StagingCpu(srvB), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_GPU_DESCRIPTOR_HANDLE g = g_gpuSrvHeap->GetGPUDescriptorHandleForHeapStart(); g.ptr += (UINT64)base * g_srvInc;
    return g;
}

D3D12_GPU_VIRTUAL_ADDRESS PushCB(const CB& cb) {
    D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    uint8_t* p = RingAlloc(sizeof(CB), 256, &gpu, nullptr);
    if (p) memcpy(p, &cb, sizeof(CB));
    return gpu;
}

// ---- targets / swap chain
void CreateSwapBuffers() {
    for (UINT i = 0; i < kSwapBuffers; i++) {
        g_swap->GetBuffer(i, IID_PPV_ARGS(&g_swapBuf[i]));
        g_dev->CreateRenderTargetView(g_swapBuf[i].Get(), nullptr, RtvCpu(i));
    }
}
void ClientSize(UINT& w, UINT& h) {
    RECT r = {}; GetClientRect(g_hwnd, &r);
    w = (UINT)std::max<LONG>(1, r.right - r.left); h = (UINT)std::max<LONG>(1, r.bottom - r.top);
}
bool CreateSwapChain() {
    ClientSize(g_swapW, g_swapH);
    DXGI_SWAP_CHAIN_DESC1 d = {};
    d.Width = g_swapW; d.Height = g_swapH; d.Format = kRtFormat; d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = kSwapBuffers; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.Flags = g_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    ComPtr<IDXGISwapChain1> sc;
    HRESULT hr = g_factory->CreateSwapChainForHwnd(g_queue.Get(), g_hwnd, &d, nullptr, nullptr, &sc);
    if (FAILED(hr)) { Log("rd: CreateSwapChainForHwnd failed %08lX", hr); return false; }
    g_factory->MakeWindowAssociation(g_hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    sc.As(&g_swap);
    CreateSwapBuffers();
    Log("rd: swap chain %ux%u", g_swapW, g_swapH);
    return true;
}
void WaitIdle() {
    g_queue->Signal(g_fence.Get(), ++g_fenceValue);
    WaitFence(g_fenceValue);
}
void CreateTargets(UINT w, UINT h) {
    g_rtW = std::max(1u, w); g_rtH = std::max(1u, h);
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = g_rtW; rd.Height = g_rtH; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = kRtFormat; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv = {kRtFormat, {0, 0, 0, 1}};
    g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&g_rt));
    g_rtState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_dev->CreateRenderTargetView(g_rt.Get(), nullptr, RtvCpu(kRtvScene));
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = kRtFormat; sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Texture2D.MipLevels = 1;
    g_dev->CreateShaderResourceView(g_rt.Get(), &sd, StagingCpu(g_rtSrv));
    rd.Format = DXGI_FORMAT_D32_FLOAT; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE dv = {DXGI_FORMAT_D32_FLOAT}; dv.DepthStencil.Depth = 1.0f;
    g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dv, IID_PPV_ARGS(&g_depth));
    g_dev->CreateDepthStencilView(g_depth.Get(), nullptr, g_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    Log("rd: scene target %ux%u", g_rtW, g_rtH);
}

// shared world targets
Tex* g_worldColor = nullptr;
Tex* g_worldDepth = nullptr;
Tex* g_worldPreview = nullptr;   // Phase 1E: g2render's inventory preview atlas (kG2PreviewAtlas square)
Tex *g_worldFinal = nullptr, *g_worldBetween = nullptr;   // Phase 2: the finished picture, and g2render's halfway to it
HANDLE g_worldHandle[5] = {};
ComPtr<ID3D12Fence> g_worldFence;
HANDLE g_worldFenceHandle = nullptr;
uint64_t g_worldFenceValue = 0;

void DropWorldTargets() {
    for (Tex** t : {&g_worldColor, &g_worldDepth, &g_worldPreview, &g_worldFinal, &g_worldBetween})
        if (*t) { g_freeSrv.push_back((*t)->srv); delete *t; *t = nullptr; }
    for (HANDLE& h : g_worldHandle)
        if (h) { CloseHandle(h); h = nullptr; }
}

Tex* SharedTarget(DXGI_FORMAT fmt, UINT w, UINT h, const wchar_t* name, HANDLE* handle, bool uav = false) {
    Tex* t = new Tex();
    t->w = w; t->h = h; t->fmt = fmt; t->state = D3D12_RESOURCE_STATE_COMMON;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = fmt; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | (uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_SHARED, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&t->res))) ||
        FAILED(g_dev->CreateSharedHandle(t->res.Get(), nullptr, GENERIC_ALL, name, handle))) {
        delete t;
        return nullptr;
    }
    t->srv = AllocStagingSrv();
    g_dev->CreateShaderResourceView(t->res.Get(), nullptr, StagingCpu(t->srv));
    return t;
}

void ColorF(uint32_t c, float* f) {
    f[0] = ((c >> 16) & 255) / 255.0f; f[1] = ((c >> 8) & 255) / 255.0f; f[2] = (c & 255) / 255.0f; f[3] = (c >> 24) / 255.0f;
}

void FillCB(CB& cb, const DrawState& s) {
    memset(&cb, 0, sizeof(cb));
    cb.rtSize[0] = (float)g_rtW; cb.rtSize[1] = (float)g_rtH; cb.rtSize[2] = 1.0f / g_rtW; cb.rtSize[3] = 1.0f / g_rtH;
    Viewport vp = s.viewport;
    if (vp.w <= 0 || vp.h <= 0) { vp.x = 0; vp.y = 0; vp.w = (float)g_rtW; vp.h = (float)g_rtH; }
    // D3D7 viewport: pixel x = vp.x + (ndc+1)/2 * vp.w with pixel centres on integers; D3D12 centres are at +0.5
    cb.vpX[0] = vp.w / g_rtW; cb.vpX[1] = (2 * vp.x + 1 + vp.w) / g_rtW - 1;
    cb.vpX[2] = vp.h / g_rtH; cb.vpX[3] = 1 - (2 * vp.y + 1 + vp.h) / g_rtH;
    cb.vpZ[0] = vp.maxZ - vp.minZ; cb.vpZ[1] = vp.minZ;
    memcpy(cb.world, s.world, 64); memcpy(cb.view, s.view, 64); memcpy(cb.proj, s.proj, 64);
    memcpy(cb.tex0, s.texm[0], 64); memcpy(cb.tex1, s.texm[1], 64);
    cb.vsf[0] = (s.vmode == VM_WORLD ? 1u : 0u) | (s.lighting ? 2u : 0u) | (s.hasNormal ? 4u : 0u) | (s.hasDiffuse ? 8u : 0u) |
                (s.hasSpecular ? 16u : 0u) | (s.colorVertex ? 32u : 0u) | (s.rangeFog ? 64u : 0u) | (s.specularEnable ? 128u : 0u);
    cb.vsf[1] = s.stage[0].texCoordIndex; cb.vsf[2] = s.stage[1].texCoordIndex;
    cb.vsf[3] = (s.stage[0].ttf & 0xFFFF) | (s.stage[1].ttf << 16);
    int nl = std::min(std::max(s.numLights, 0), kMaxLights);
    cb.vsf2[0] = (uint32_t)nl;
    cb.vsf2[1] = (s.diffuseSrc & 15) | ((s.ambientSrc & 15) << 4) | ((s.specularSrc & 15) << 8) | ((s.emissiveSrc & 15) << 12);
    cb.vsf2[2] = s.fog ? s.fogTable : 0;
    cb.vsf2[3] = s.fog ? s.fogVertex : 0;
    cb.fogP[0] = s.fogStart; cb.fogP[1] = s.fogEnd; cb.fogP[2] = s.fogDensity;
    ColorF(s.ambient, cb.ambient);
    memcpy(cb.matDiffuse, s.material.diffuse, 16); memcpy(cb.matAmbient, s.material.ambient, 16);
    memcpy(cb.matSpecular, s.material.specular, 12); cb.matSpecular[3] = s.material.power;
    memcpy(cb.matEmissive, s.material.emissive, 16);
    for (int k = 0; k < nl; ++k) {
        const Light& l = s.lights[k];
        memcpy(cb.lPos[k], l.pos, 12); cb.lPos[k][3] = (float)l.type;
        memcpy(cb.lDir[k], l.dir, 12); cb.lDir[k][3] = l.range > 0 ? l.range : 3.0e38f;
        memcpy(cb.lDif[k], l.diffuse, 16); memcpy(cb.lSpec[k], l.specular, 16); memcpy(cb.lAmb[k], l.ambient, 16);
        cb.lAtt[k][0] = l.att0; cb.lAtt[k][1] = l.att1; cb.lAtt[k][2] = l.att2; cb.lAtt[k][3] = l.falloff;
        cb.lSpot[k][0] = cosf(l.theta * 0.5f); cb.lSpot[k][1] = cosf(l.phi * 0.5f);
    }
    const Stage& a = s.stage[0];
    const Stage& b = s.stage[1];
    cb.st0[0] = a.colorOp; cb.st0[1] = a.colorArg1 | (a.colorArg2 << 8); cb.st0[2] = a.alphaOp; cb.st0[3] = a.alphaArg1 | (a.alphaArg2 << 8);
    cb.st1[0] = a.colorOp <= 1 ? 1 : b.colorOp; cb.st1[1] = b.colorArg1 | (b.colorArg2 << 8); cb.st1[2] = b.alphaOp; cb.st1[3] = b.alphaArg1 | (b.alphaArg2 << 8);
    cb.misc[0] = (s.fog ? 1u : 0u) | (s.specularEnable ? 2u : 0u) | ((uint32_t)(s.alphaFunc & 15) << 8);
    cb.misc[2] = s.alphaRef;
    ColorF(s.tfactor, cb.tfactor);
    ColorF(s.fogColor, cb.fogColor);
}

void SetScissor(const DrawState& s) {
    Viewport vp = s.viewport;
    D3D12_RECT r = {0, 0, (LONG)g_rtW, (LONG)g_rtH};
    if (vp.w > 0 && vp.h > 0) {
        r.left = std::max<LONG>(0, (LONG)vp.x); r.top = std::max<LONG>(0, (LONG)vp.y);
        r.right = std::min<LONG>((LONG)g_rtW, (LONG)(vp.x + vp.w)); r.bottom = std::min<LONG>((LONG)g_rtH, (LONG)(vp.y + vp.h));
    }
    g_cl->RSSetScissorRects(1, &r);
}
}  // namespace

// ------------------------------------------------------------------ API
bool Init(HWND hwnd, UINT rtW, UINT rtH) {
    if (g_ready) { SetWindow(hwnd); ResizeRT(rtW, rtH); return true; }
    g_hwnd = hwnd;
    HMODULE dc = LoadLibraryA("d3dcompiler_47.dll");
    g_compile = dc ? (PFN_Compile)GetProcAddress(dc, "D3DCompile") : nullptr;
    if (!g_compile) { Log("rd: d3dcompiler_47.dll not found"); return false; }
    if (IniInt("Debug", "D3D12DebugLayer", 0)) {
        ComPtr<ID3D12Debug> dbg;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg)))) { dbg->EnableDebugLayer(); Log("rd: D3D12 debug layer on"); }
    }
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&g_factory)))) { Log("rd: CreateDXGIFactory2 failed"); return false; }
    ComPtr<IDXGIFactory6> f6;
    ComPtr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(g_factory.As(&f6))) f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
    HRESULT hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_dev));
    if (FAILED(hr)) { Log("rd: D3D12CreateDevice failed %08lX", hr); return false; }
    if (IniInt("Debug", "D3D12DebugLayer", 0)) {   // debug layer messages into our log (Windows 11 InfoQueue1)
        ComPtr<ID3D12InfoQueue1> iq;
        DWORD cookie = 0;
        if (SUCCEEDED(g_dev.As(&iq)))
            iq->RegisterMessageCallback([](D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY sev, D3D12_MESSAGE_ID id, LPCSTR text, void*) {
                if (sev <= D3D12_MESSAGE_SEVERITY_WARNING) Log("d3d12 (%d/%d): %s", (int)sev, (int)id, text);
            }, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie);
    }
    if (adapter) {
        DXGI_ADAPTER_DESC1 ad; adapter->GetDesc1(&ad);
        char n[128]; WideCharToMultiByte(CP_UTF8, 0, ad.Description, -1, n, 128, nullptr, nullptr);
        Log("rd: adapter %s", n);
    }
    ComPtr<IDXGIFactory5> f5;
    BOOL tear = FALSE;
    if (SUCCEEDED(g_factory.As(&f5))) f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, sizeof(tear));
    g_tearing = tear != FALSE;

    D3D12_COMMAND_QUEUE_DESC qd = {D3D12_COMMAND_LIST_TYPE_DIRECT};
    g_dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&g_queue));
    g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence));
    g_fenceEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    auto heap = [](D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, bool vis, ComPtr<ID3D12DescriptorHeap>& out) {
        D3D12_DESCRIPTOR_HEAP_DESC d = {t, n, vis ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        return SUCCEEDED(g_dev->CreateDescriptorHeap(&d, IID_PPV_ARGS(&out)));
    };
    if (!heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kSwapBuffers + 4, false, g_rtvHeap) || !heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false, g_dsvHeap) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kStagingSrv, false, g_stagingHeap) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kGpuSrvPerFrame * kFrames, true, g_gpuSrvHeap) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kSamplerHeap, true, g_samplerHeap)) { Log("rd: descriptor heaps failed"); return false; }
    g_rtvInc = g_dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    g_srvInc = g_dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g_sampInc = g_dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);

    for (UINT i = 0; i < kFrames; i++) {
        Frame& f = g_frame[i];
        g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc));
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd = {};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = kRingSize; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
        bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&f.ring)))) {
            Log("rd: upload ring failed"); return false;
        }
        D3D12_RANGE none = {0, 0};
        f.ring->Map(0, &none, (void**)&f.ringCpu);
        f.ringGpu = f.ring->GetGPUVirtualAddress();
    }
    g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_frame[0].alloc.Get(), nullptr, IID_PPV_ARGS(&g_cl));
    g_cl->Close();

    if (!Compile("VS3D", "vs_5_0", g_vs3d) || !Compile("PS3D", "ps_5_0", g_ps3d) || !Compile("VSBlit", "vs_5_0", g_vsBlit) ||
        !Compile("PSBlit", "ps_5_0", g_psBlit) || !Compile("PSPresent", "ps_5_0", g_psPresent) ||
        !Compile("PSComposite", "ps_5_0", g_psComposite))
        return false;
    if (!CreateRootSig()) { Log("rd: root signature failed"); return false; }

    g_rtSrv = AllocStagingSrv();
    if (!CreateSwapChain()) return false;
    CreateTargets(rtW, rtH);
    g_ready = true;
    g_white = CreateTex(1, 1, 1, TexFmt::RGBA8);
    uint32_t white = 0xFFFFFFFF;
    UploadTex(g_white, 0, &white, 4);
    // gamma LUT: 256x1 R16G16B16A16_UNORM
    {
        Tex* t = new Tex();
        t->w = 256; t->h = 1; t->fmt = DXGI_FORMAT_R16G16B16A16_UNORM;
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd = {};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = 256; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.Format = t->fmt; rd.SampleDesc.Count = 1;
        g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&t->res));
        t->srv = AllocStagingSrv();
        g_dev->CreateShaderResourceView(t->res.Get(), nullptr, StagingCpu(t->srv));
        g_gammaLut = t;
    }
    g_vsync = IniInt("Renderer", "VSync", 1);
    Log("rd: ready (tearing %s, vsync %d)", g_tearing ? "supported" : "unsupported", g_vsync);
    return true;
}

bool Ready() { return g_ready; }

HWND Window() { return g_hwnd; }

UINT64 RingSpaceLeft() { return kRingSize - g_frame[g_fi].ringOff; }

static void PacerWait(bool gpu);
void SetWindow(HWND hwnd) {
    if (!g_ready || hwnd == g_hwnd) return;
    DWORD pid = 0;
    if (!hwnd || !IsWindow(hwnd) || (GetWindowThreadProcessId(hwnd, &pid), pid != GetCurrentProcessId())) {
        LogDistinct("rd: present window %p ignored (null, gone or another program's)", hwnd);
        return;
    }
    PacerWait(true);   // its thread may still show the last picture
    SubmitAndWait();
    WaitIdle();
    for (auto& b : g_swapBuf) b.Reset();
    g_swap.Reset();
    g_hwnd = hwnd;
    CreateSwapChain();
}

void ResizeRT(UINT w, UINT h) {
    if (!g_ready || (w == g_rtW && h == g_rtH)) return;
    SubmitAndWait();
    WaitIdle();
    g_rt.Reset(); g_depth.Reset();
    CreateTargets(w, h);
}

void GetRTSize(UINT& w, UINT& h) { w = g_rtW; h = g_rtH; }

static DXGI_FORMAT DxgiOf(TexFmt f) {
    switch (f) {
    case TexFmt::BC1: return DXGI_FORMAT_BC1_UNORM;
    case TexFmt::BC2: return DXGI_FORMAT_BC2_UNORM;
    case TexFmt::BC3: return DXGI_FORMAT_BC3_UNORM;
    default: return DXGI_FORMAT_B8G8R8A8_UNORM;
    }
}
static bool IsBC(DXGI_FORMAT f) { return f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC2_UNORM || f == DXGI_FORMAT_BC3_UNORM; }

Tex* CreateTex(UINT w, UINT h, UINT levels, TexFmt fmt) {
    if (!g_ready) return nullptr;
    Tex* t = new Tex();
    t->w = std::max(1u, w); t->h = std::max(1u, h); t->fmt = DxgiOf(fmt);
    UINT maxLevels = 1;
    while ((std::max(t->w, t->h) >> maxLevels) > 0) ++maxLevels;
    t->levels = std::min(std::max(1u, levels), maxLevels);
    if (IsBC(t->fmt) && ((t->w & 3) || (t->h & 3))) {   // D3D12: BC top level must be a multiple of 4
        t->w = (t->w + 3) & ~3u; t->h = (t->h + 3) & ~3u;
    }
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = t->w; rd.Height = t->h; rd.DepthOrArraySize = 1;
    rd.MipLevels = (UINT16)t->levels; rd.Format = t->fmt; rd.SampleDesc.Count = 1;
    HRESULT hr = g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&t->res));
    if (FAILED(hr)) { Log("rd: CreateTex %ux%u fmt %d failed %08lX", w, h, (int)fmt, hr); delete t; return nullptr; }
    t->state = D3D12_RESOURCE_STATE_COPY_DEST;
    t->srv = AllocStagingSrv();
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = t->fmt; sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Texture2D.MipLevels = t->levels;
    g_dev->CreateShaderResourceView(t->res.Get(), &sd, StagingCpu(t->srv));
    return t;
}

void DestroyTex(Tex* t) {
    if (!t) return;
    g_frame[g_fi].garbage.push_back(t);
}

void GetTexSize(Tex* t, UINT& w, UINT& h) { w = t ? t->w : 0; h = t ? t->h : 0; }

void UploadTex(Tex* t, UINT level, const void* data, UINT rowPitch) {
    if (!t || !g_ready || !data || level >= t->levels) return;
    EnsureList();
    UINT w = std::max(1u, t->w >> level), h = std::max(1u, t->h >> level);
    UINT rows = h, rowBytes = w * (t->fmt == DXGI_FORMAT_R16G16B16A16_UNORM ? 8 : 4);
    UINT fw = w, fh = h;
    if (IsBC(t->fmt)) {
        UINT bw = (w + 3) / 4, bh = (h + 3) / 4;
        rows = bh; rowBytes = bw * (t->fmt == DXGI_FORMAT_BC1_UNORM ? 8 : 16);
        fw = bw * 4; fh = bh * 4;
    }
    UINT pitch = (rowBytes + 255) & ~255u;
    D3D12_GPU_VIRTUAL_ADDRESS gpu; UINT64 off;
    uint8_t* dst = RingAlloc((UINT64)pitch * rows, 512, &gpu, &off);
    if (!dst) return;
    for (UINT y = 0; y < rows; y++) memcpy(dst + (size_t)y * pitch, (const uint8_t*)data + (size_t)y * rowPitch, std::min(rowBytes, rowPitch ? rowPitch : rowBytes));
    TexState(t, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dl = {};
    src.pResource = g_frame[g_fi].ring.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = off;
    src.PlacedFootprint.Footprint = {t->fmt, fw, fh, 1, pitch};
    dl.pResource = t->res.Get(); dl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dl.SubresourceIndex = level;
    g_cl->CopyTextureRegion(&dl, 0, 0, 0, &src, nullptr);
    TexState(t, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

void Draw(const DrawState& s, const Vtx* v, UINT nv, const uint16_t* idx, UINT ni) {
    if (!g_ready || !v || !nv) return;
    EnsureList();
    ID3D12PipelineState* pso = GetPso(PSO_3D, &s);
    if (!pso) return;
    CB cb;
    FillCB(cb, s);
    // Every per-draw allocation first. One of them may flush the frame (SubmitAndWait resets the ring and the
    // descriptor slots): then the ones taken before it belong to the submitted list, so all are taken again.
    D3D12_GPU_DESCRIPTOR_HANDLE srv = {}, smp = {};
    D3D12_GPU_VIRTUAL_ADDRESS cbGpu = 0, vbGpu = 0, ibGpu = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        UINT64 flushes = g_flushes;
        srv = SrvTable((s.tex[0] ? s.tex[0] : g_white)->srv, (s.tex[1] ? s.tex[1] : g_white)->srv);
        smp = SamplerTable(s.samp[0], s.samp[1]);
        cbGpu = PushCB(cb);
        uint8_t* vp = RingAlloc((UINT64)nv * sizeof(Vtx), 16, &vbGpu, nullptr);
        if (!vp) return;
        memcpy(vp, v, (size_t)nv * sizeof(Vtx));
        if (idx && ni) {
            uint8_t* ip = RingAlloc((UINT64)ni * 2, 16, &ibGpu, nullptr);
            if (!ip) return;
            memcpy(ip, idx, (size_t)ni * 2);
        }
        if (g_flushes == flushes) break;
    }
    for (int i = 0; i < 2; i++) if (s.tex[i]) TexState(s.tex[i], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (pso != g_curPso) { g_cl->SetPipelineState(pso); g_curPso = pso; }
    g_cl->SetGraphicsRootConstantBufferView(0, cbGpu);
    g_cl->SetGraphicsRootDescriptorTable(1, srv);
    g_cl->SetGraphicsRootDescriptorTable(2, smp);
    SetScissor(s);
    g_cl->IASetPrimitiveTopology(s.topo == TOPO_LINE ? D3D_PRIMITIVE_TOPOLOGY_LINELIST
                                 : s.topo == TOPO_POINT ? D3D_PRIMITIVE_TOPOLOGY_POINTLIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D12_VERTEX_BUFFER_VIEW vbv = {vbGpu, nv * (UINT)sizeof(Vtx), (UINT)sizeof(Vtx)};
    g_cl->IASetVertexBuffers(0, 1, &vbv);
    if (idx && ni) {
        D3D12_INDEX_BUFFER_VIEW ibv = {ibGpu, ni * 2, DXGI_FORMAT_R16_UINT};
        g_cl->IASetIndexBuffer(&ibv);
        g_cl->DrawIndexedInstanced(ni, 1, 0, 0, 0);
    } else {
        g_cl->DrawInstanced(nv, 1, 0, 0);
    }
}

void Clear(const RECT* rects, UINT n, bool color, uint32_t argb, bool depth, float z) {
    if (!g_ready) return;
    EnsureList();
    std::vector<D3D12_RECT> rs;
    for (UINT i = 0; rects && i < n; ++i) {
        D3D12_RECT r = {std::max<LONG>(0, rects[i].left), std::max<LONG>(0, rects[i].top),
                        std::min<LONG>((LONG)g_rtW, rects[i].right), std::min<LONG>((LONG)g_rtH, rects[i].bottom)};
        if (r.right > r.left && r.bottom > r.top) rs.push_back(r);
    }
    if (rects && n && rs.empty()) return;
    if (color) {
        float c[4]; ColorF(argb, c);
        g_cl->ClearRenderTargetView(RtvCpu(kRtvScene), c, (UINT)rs.size(), rs.empty() ? nullptr : rs.data());
    }
    if (depth) g_cl->ClearDepthStencilView(g_dsvHeap->GetCPUDescriptorHandleForHeapStart(), D3D12_CLEAR_FLAG_DEPTH, z, 0,
                                           (UINT)rs.size(), rs.empty() ? nullptr : rs.data());
}

void BlitImpl(Tex* src, const RECT& sr, const RECT& dr, bool keyed, bool linear, bool premul) {
    if (!g_ready || !src) return;
    EnsureList();
    Sampler sa; sa.addrU = sa.addrV = 3; sa.mag = sa.min = linear ? 2 : 1; sa.mip = 1;
    ID3D12PipelineState* pso = GetPso(premul ? PSO_BLIT_PREMUL : PSO_BLIT, nullptr);
    if (!pso) return;
    CB cb = {};
    cb.blitSrc[0] = (float)sr.left / src->w; cb.blitSrc[1] = (float)sr.top / src->h;
    cb.blitSrc[2] = (float)sr.right / src->w; cb.blitSrc[3] = (float)sr.bottom / src->h;
    cb.blitDst[0] = (float)dr.left / g_rtW * 2 - 1; cb.blitDst[1] = 1 - (float)dr.top / g_rtH * 2;
    cb.blitDst[2] = (float)dr.right / g_rtW * 2 - 1; cb.blitDst[3] = 1 - (float)dr.bottom / g_rtH * 2;
    cb.misc[0] = (keyed ? 1 : 0) | (premul ? 2 : 0);
    D3D12_GPU_DESCRIPTOR_HANDLE srv = {}, smp = {};
    D3D12_GPU_VIRTUAL_ADDRESS cbGpu = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {   // as in Draw: redo the allocations if one of them flushed
        UINT64 flushes = g_flushes;
        srv = SrvTable(src->srv, g_white->srv);
        smp = SamplerTable(sa, sa);
        cbGpu = PushCB(cb);
        if (g_flushes == flushes) break;
    }
    TexState(src, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (pso != g_curPso) { g_cl->SetPipelineState(pso); g_curPso = pso; }
    g_cl->SetGraphicsRootConstantBufferView(0, cbGpu);
    g_cl->SetGraphicsRootDescriptorTable(1, srv);
    g_cl->SetGraphicsRootDescriptorTable(2, smp);
    D3D12_RECT sc = {0, 0, (LONG)g_rtW, (LONG)g_rtH};
    g_cl->RSSetScissorRects(1, &sc);
    g_cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_cl->DrawInstanced(6, 1, 0, 0);
    if (premul) TexState(src, D3D12_RESOURCE_STATE_COMMON);   // the shared atlas: back to COMMON for g2render
}
void Blit(Tex* src, const RECT& sr, const RECT& dr, bool keyed, bool linear) { BlitImpl(src, sr, dr, keyed, linear, false); }
void BlitPremultiplied(Tex* src, const RECT& sr, const RECT& dr) { BlitImpl(src, sr, dr, false, false, true); }

bool ReadRT(const RECT& rIn, std::vector<uint32_t>& out) {
    if (!g_ready) return false;
    RECT r = {std::max<LONG>(0, rIn.left), std::max<LONG>(0, rIn.top), std::min<LONG>((LONG)g_rtW, rIn.right), std::min<LONG>((LONG)g_rtH, rIn.bottom)};
    if (r.right <= r.left || r.bottom <= r.top) return false;
    UINT w = r.right - r.left, h = r.bottom - r.top, pitch = (w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd = {};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = (UINT64)pitch * h; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> rb;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)))) return false;
    EnsureList();
    RTState(D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
    src.pResource = g_rt.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = rb.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint = {kRtFormat, w, h, 1, pitch};
    D3D12_BOX box = {(UINT)r.left, (UINT)r.top, 0, (UINT)r.right, (UINT)r.bottom, 1};
    g_cl->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
    RTState(D3D12_RESOURCE_STATE_RENDER_TARGET);
    SubmitAndWait();
    uint8_t* p = nullptr;
    D3D12_RANGE rr = {0, (SIZE_T)pitch * h};
    if (FAILED(rb->Map(0, &rr, (void**)&p))) return false;
    out.resize((size_t)w * h);
    for (UINT y = 0; y < h; ++y) memcpy(&out[(size_t)y * w], p + (size_t)y * pitch, w * 4);
    D3D12_RANGE none = {0, 0};
    rb->Unmap(0, &none);
    return true;
}

static void PacerWait(bool gpu);   // Phase 2, below
static void PacerStop();
void SetGamma(const uint16_t* r, const uint16_t* g, const uint16_t* b) {
    if (!g_ready) return;
    bool identity = !r || !g || !b;
    if (!identity) {
        identity = true;
        for (int i = 0; i < 256 && identity; ++i) {
            int e = i * 257;
            identity = abs(r[i] - e) <= 257 && abs(g[i] - e) <= 257 && abs(b[i] - e) <= 257;
        }
    }
    g_gammaOn = !identity;
    if (!g_gammaOn) return;
    PacerWait(false);   // it reads the table
    uint16_t lut[256 * 4];
    for (int i = 0; i < 256; ++i) { lut[i * 4] = r[i]; lut[i * 4 + 1] = g[i]; lut[i * 4 + 2] = b[i]; lut[i * 4 + 3] = 0xFFFF; }
    EnsureList();
    UINT pitch = 256 * 8;
    D3D12_GPU_VIRTUAL_ADDRESS gpu; UINT64 off;
    uint8_t* dst = RingAlloc(pitch, 512, &gpu, &off);
    if (!dst) return;
    memcpy(dst, lut, pitch);
    TexState(g_gammaLut, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dl = {};
    src.pResource = g_frame[g_fi].ring.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = off;
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_R16G16B16A16_UNORM, 256, 1, 1, pitch};
    dl.pResource = g_gammaLut->res.Get(); dl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    g_cl->CopyTextureRegion(&dl, 0, 0, 0, &src, nullptr);
    TexState(g_gammaLut, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

// ---- Phase 2: the thread that shows g2render's picture between and then, half a frame later, the real one. While a job is
// under way the swap chain, the shared "final" and "between" targets and the gamma table are its own: PacerWait first.
namespace {
struct Pacer {
    HANDLE thread = nullptr, go = nullptr, idle = nullptr, fenceEvent = nullptr, worldEvent = nullptr, timer = nullptr;
    bool stop = false, failed = false;
    ComPtr<ID3D12CommandAllocator> alloc[2];     // one for each of the last two jobs
    ComPtr<ID3D12GraphicsCommandList> cl;
    ComPtr<ID3D12DescriptorHeap> srv, samp;      // [between, gamma, final, gamma]; [clamp, clamp]
    ComPtr<ID3D12Resource> cb;
    uint8_t* cbCpu = nullptr;
    ComPtr<ID3D12Fence> fence;
    uint64_t value = 0, done[2] = {};
    UINT slot = 0;
    uint64_t ready = 0;                          // the job
    ID3D12PipelineState* pso = nullptr;
    FramePace pace;
    double lastShown = 0;
    PaceStats stats = {};
} g_pacer;
constexpr UINT kPacerCb = 2048;

void PacerSleepUntil(double t) {
    const double left = t - NowMs();
    if (left <= 0 || left > 60) return;
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)((left - 0.3) * 10000);
    if (left > 0.5 && g_pacer.timer && SetWaitableTimer(g_pacer.timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(g_pacer.timer, 100);
    while (NowMs() < t) YieldProcessor();
}
void PacerShow(UINT which) {   // 0 between, 1 the real picture
    Pacer& p = g_pacer;
    const UINT bi = g_swap->GetCurrentBackBufferIndex();
    ID3D12Resource* bb = g_swapBuf[bi].Get();
    p.cl->Reset(p.alloc[p.slot].Get(), nullptr);
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {bb, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
    p.cl->ResourceBarrier(1, &b);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = RtvCpu(bi);
    p.cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const float black[4] = {0, 0, 0, 1};
    p.cl->ClearRenderTargetView(rtv, black, 0, nullptr);
    const D3D12_VIEWPORT vp = {0, 0, (float)g_swapW, (float)g_swapH, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)g_swapW, (LONG)g_swapH};
    p.cl->RSSetViewports(1, &vp);
    p.cl->RSSetScissorRects(1, &sc);
    ID3D12DescriptorHeap* heaps[] = {p.srv.Get(), p.samp.Get()};
    p.cl->SetDescriptorHeaps(2, heaps);
    p.cl->SetGraphicsRootSignature(g_rootSig.Get());
    p.cl->SetPipelineState(p.pso);
    p.cl->SetGraphicsRootConstantBufferView(0, p.cb->GetGPUVirtualAddress() + p.slot * kPacerCb);
    D3D12_GPU_DESCRIPTOR_HANDLE t = p.srv->GetGPUDescriptorHandleForHeapStart();
    t.ptr += (UINT64)which * 2 * g_srvInc;
    p.cl->SetGraphicsRootDescriptorTable(1, t);   // the shared targets are COMMON: promoted for reading, and back by themselves
    p.cl->SetGraphicsRootDescriptorTable(2, p.samp->GetGPUDescriptorHandleForHeapStart());
    p.cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    p.cl->DrawInstanced(6, 1, 0, 0);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    p.cl->ResourceBarrier(1, &b);
    p.cl->Close();
    ID3D12CommandList* l[] = {p.cl.Get()};
    g_queue->ExecuteCommandLists(1, l);
    const HRESULT hr = g_swap->Present(g_vsync ? 1 : 0, (!g_vsync && g_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0);
    if (FAILED(hr)) LOG_ONCE("rd: Present failed %08lX", hr);
    const double now = NowMs();
    if (p.lastShown > 0 && now - p.lastShown < 100) {
        p.stats.gapSum += now - p.lastShown;
        p.stats.gapMax = std::max(p.stats.gapMax, now - p.lastShown);
    }
    p.lastShown = now;
    ++(which ? p.stats.reals : p.stats.betweens);
}
DWORD WINAPI PacerThread(void*) {
    Pacer& p = g_pacer;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        WaitForSingleObject(p.go, INFINITE);
        if (p.stop) return 0;
        uint64_t have = g_worldFence->GetCompletedValue();
        if (have < p.ready && SUCCEEDED(g_worldFence->SetEventOnCompletion(p.ready, p.worldEvent))) {
            const double until = NowMs() + 50;     // the event may also belong to an earlier wait: only the value counts
            while ((have = g_worldFence->GetCompletedValue()) < p.ready && NowMs() < until) WaitForSingleObject(p.worldEvent, 5);
        }
        if (have >= p.ready && have != UINT64_MAX) {
            const double real = p.pace.RealAt(NowMs());
            PacerShow(0);
            PacerSleepUntil(real);
        } else {
            ++p.stats.late;
        }
        PacerShow(1);
        g_queue->Signal(p.fence.Get(), p.done[p.slot] = ++p.value);
        SetEvent(p.idle);
    }
}
bool PacerStart() {
    Pacer& p = g_pacer;
    if (p.thread) return true;
    if (p.failed) return false;
    p.failed = true;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(g_dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&p.srv)))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER; hd.NumDescriptors = 2;
    if (FAILED(g_dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&p.samp)))) return false;
    Sampler sa; sa.addrU = sa.addrV = 3; sa.mag = sa.min = 2; sa.mip = 1;
    D3D12_SAMPLER_DESC sd;
    FillSampler(sd, sa);
    D3D12_CPU_DESCRIPTOR_HANDLE h = p.samp->GetCPUDescriptorHandleForHeapStart();
    g_dev->CreateSampler(&sd, h);
    h.ptr += g_sampInc;
    g_dev->CreateSampler(&sd, h);
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC bd = {};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 2 * kPacerCb; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&p.cb))) ||
        FAILED(p.cb->Map(0, nullptr, (void**)&p.cbCpu))) return false;
    for (auto& a : p.alloc)
        if (FAILED(g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return false;
    if (FAILED(g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, p.alloc[0].Get(), nullptr, IID_PPV_ARGS(&p.cl))) ||
        FAILED(g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&p.fence)))) return false;
    p.cl->Close();
    p.value = p.done[0] = p.done[1] = 0;
    p.go = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    p.idle = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    p.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    p.worldEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    p.timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    if (!p.timer) p.timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    p.stop = false;
    p.thread = CreateThread(nullptr, 0, PacerThread, nullptr, 0, nullptr);
    if (!p.thread) return false;
    p.failed = false;
    Log("rd: frame generation: presenting thread started");
    return true;
}
void PacerFence(uint64_t v) {
    if (g_pacer.fence && g_pacer.fence->GetCompletedValue() < v && SUCCEEDED(g_pacer.fence->SetEventOnCompletion(v, g_pacer.fenceEvent)))
        WaitForSingleObject(g_pacer.fenceEvent, 1000);
}
}  // namespace
// Until the presenting thread has shown its last picture (gpu: and the graphics card is done with it). Lets messages other
// threads send to the game's window through: Present may wait for one.
static void PacerWait(bool gpu) {
    if (!g_pacer.thread) return;
    const double t0 = NowMs();
    while (WaitForSingleObject(g_pacer.idle, 0) != WAIT_OBJECT_0 && NowMs() - t0 < 5000) {
        if (MsgWaitForMultipleObjectsEx(1, &g_pacer.idle, 100, QS_SENDMESSAGE, 0) == WAIT_OBJECT_0 + 1) {
            MSG m;
            PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | (QS_SENDMESSAGE << 16));
        }
    }
    if (gpu) PacerFence(g_pacer.value);
}
static void PacerStop() {
    Pacer& p = g_pacer;
    if (p.thread) {
        PacerWait(true);
        p.stop = true;
        SetEvent(p.go);
        WaitForSingleObject(p.thread, 2000);
        CloseHandle(p.thread);
    }
    for (HANDLE h : {p.go, p.idle, p.fenceEvent, p.worldEvent, p.timer}) if (h) CloseHandle(h);
    g_pacer = Pacer();
}
PaceStats PacingStats(bool reset) {
    PacerWait(false);
    const PaceStats s = g_pacer.stats;
    if (reset) g_pacer.stats = {};
    return s;
}
static void EndFrameSlot() {   // the submitted frame's resources until its fence, and the next frame's slot
    g_frame[g_fi].fence = g_fenceValue;
    g_fi = (g_fi + 1) % kFrames;
    RetireFrame(g_frame[g_fi]);
    g_frame[g_fi].alloc->Reset();
    g_frame[g_fi].ringOff = 0;
    g_frame[g_fi].srvNext = 0;
    ++g_frameIndex;
}
void SetVSync(bool on) { g_vsync = on ? 1 : 0; }
static CB PresentConstants() {   // letterbox: keep the scene's aspect ratio inside the window
    const float sa_ = (float)g_rtW / g_rtH, wa = (float)g_swapW / g_swapH;
    float sx = 1, sy = 1;
    if (wa > sa_) sx = sa_ / wa; else sy = wa / sa_;
    CB cb = {};
    cb.blitSrc[0] = 0; cb.blitSrc[1] = 0; cb.blitSrc[2] = 1; cb.blitSrc[3] = 1;
    cb.blitDst[0] = -sx; cb.blitDst[1] = sy; cb.blitDst[2] = sx; cb.blitDst[3] = -sy;
    cb.misc[0] = g_gammaOn ? 1 : 0;
    return cb;
}
uint64_t ReleaseFinal() {
    if (!g_ready || !g_worldFence || !WorldFinal() || g_worldFinal->w != g_rtW || g_worldFinal->h != g_rtH) return 0;
    ID3D12PipelineState* pso = GetPso(PSO_FINAL, nullptr);
    if (!pso) return 0;
    PacerWait(false);
    EnsureList();
    CB cb = {};
    cb.blitSrc[2] = 1; cb.blitSrc[3] = 1;
    cb.blitDst[0] = -1; cb.blitDst[1] = 1; cb.blitDst[2] = 1; cb.blitDst[3] = -1;
    Sampler sa; sa.addrU = sa.addrV = 3; sa.mag = sa.min = 1; sa.mip = 1;
    D3D12_GPU_DESCRIPTOR_HANDLE srv = {}, smp = {};
    D3D12_GPU_VIRTUAL_ADDRESS cbGpu = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {   // as in Draw
        const UINT64 flushes = g_flushes;
        srv = SrvTable(g_rtSrv, g_gammaLut->srv);
        smp = SamplerTable(sa, sa);
        cbGpu = PushCB(cb);
        if (g_flushes == flushes) break;
    }
    RTState(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    TexState(g_gammaLut, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    TexState(g_worldFinal, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = RtvCpu(kRtvScene + 3);
    g_cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const D3D12_VIEWPORT vp = {0, 0, (float)g_rtW, (float)g_rtH, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)g_rtW, (LONG)g_rtH};
    g_cl->RSSetViewports(1, &vp);
    g_cl->RSSetScissorRects(1, &sc);
    g_cl->SetPipelineState(pso);
    g_cl->SetGraphicsRootConstantBufferView(0, cbGpu);
    g_cl->SetGraphicsRootDescriptorTable(1, srv);
    g_cl->SetGraphicsRootDescriptorTable(2, smp);
    g_cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_cl->DrawInstanced(6, 1, 0, 0);
    TexState(g_worldFinal, D3D12_RESOURCE_STATE_COMMON);
    RTState(D3D12_RESOURCE_STATE_RENDER_TARGET);
    g_cl->Close();                                    // submitted without waiting: the frame's slot stays in use
    ID3D12CommandList* l[] = {g_cl.Get()};
    g_queue->ExecuteCommandLists(1, l);
    g_listOpen = false;
    const uint64_t v = g_worldFenceValue + 1;
    g_queue->Signal(g_worldFence.Get(), v);
    g_worldFenceValue = v + 1;                        // v + 1 is g2render's
    return v;
}
void PresentWithBetween(uint64_t ready) {
    UINT cw = 0, ch = 0;
    if (g_ready && g_swap) ClientSize(cw, ch);
    ID3D12PipelineState* pso = g_ready ? GetPso(PSO_PRESENT, nullptr) : nullptr;
    if (!ready || g_captureReq || !pso || !g_swap || cw != g_swapW || ch != g_swapH || !WorldFinal() || !PacerStart()) { Present(); return; }
    PacerWait(false);
    Pacer& p = g_pacer;
    p.slot ^= 1;
    PacerFence(p.done[p.slot]);
    p.alloc[p.slot]->Reset();
    const CB cb = PresentConstants();
    memcpy(p.cbCpu + p.slot * kPacerCb, &cb, sizeof(cb));
    static_assert(sizeof(CB) <= kPacerCb, "constants fit");
    D3D12_CPU_DESCRIPTOR_HANDLE h = p.srv->GetCPUDescriptorHandleForHeapStart();
    for (UINT s : {g_worldBetween->srv, g_gammaLut->srv, g_worldFinal->srv, g_gammaLut->srv}) {   // the same ones unless the targets are new
        g_dev->CopyDescriptorsSimple(1, h, StagingCpu(s), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        h.ptr += g_srvInc;
    }
    p.pso = pso;
    p.ready = ready;
    if (g_listOpen) {                                 // whatever came after ReleaseFinal
        g_cl->Close();
        ID3D12CommandList* l[] = {g_cl.Get()};
        g_queue->ExecuteCommandLists(1, l);
        g_listOpen = false;
    }
    g_queue->Signal(g_fence.Get(), ++g_fenceValue);
    ResetEvent(p.idle);
    SetEvent(p.go);
    EndFrameSlot();
}

void Present() {
    if (!g_ready || !g_swap) return;
    PacerWait(false);
    UINT cw, ch;
    ClientSize(cw, ch);
    if (cw != g_swapW || ch != g_swapH) {
        PacerWait(true);
        SubmitAndWait();
        WaitIdle();
        for (auto& b : g_swapBuf) b.Reset();
        g_swap->ResizeBuffers(kSwapBuffers, cw, ch, kRtFormat, g_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);
        g_swapW = cw; g_swapH = ch;
        CreateSwapBuffers();
    }
    EnsureList();
    UINT bi = g_swap->GetCurrentBackBufferIndex();
    ID3D12Resource* bb = g_swapBuf[bi].Get();
    Sampler sa; sa.addrU = sa.addrV = 3; sa.mag = sa.min = 2; sa.mip = 1;
    ID3D12PipelineState* pso = GetPso(PSO_PRESENT, nullptr);
    const CB cb = PresentConstants();
    // allocations before the barriers: a flush inside them would submit the barriers and reopen the list with
    // the scene target back in RENDER_TARGET state (see Draw)
    D3D12_GPU_DESCRIPTOR_HANDLE srv = {}, smp = {};
    D3D12_GPU_VIRTUAL_ADDRESS cbGpu = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        UINT64 flushes = g_flushes;
        srv = SrvTable(g_rtSrv, g_gammaLut->srv);
        smp = SamplerTable(sa, sa);
        cbGpu = PushCB(cb);
        if (g_flushes == flushes) break;
    }
    RTState(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    TexState(g_gammaLut, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Barrier(bb, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = RtvCpu(bi);
    g_cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    float black[4] = {0, 0, 0, 1};
    g_cl->ClearRenderTargetView(rtv, black, 0, nullptr);
    D3D12_VIEWPORT vp = {0, 0, (float)g_swapW, (float)g_swapH, 0, 1};
    g_cl->RSSetViewports(1, &vp);
    D3D12_RECT sc = {0, 0, (LONG)g_swapW, (LONG)g_swapH};
    g_cl->RSSetScissorRects(1, &sc);
    if (pso) {
        g_cl->SetPipelineState(pso);
        g_cl->SetGraphicsRootConstantBufferView(0, cbGpu);
        g_cl->SetGraphicsRootDescriptorTable(1, srv);
        g_cl->SetGraphicsRootDescriptorTable(2, smp);
        g_cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_cl->DrawInstanced(6, 1, 0, 0);
    }
    bool capture = g_captureReq && g_swapW && g_swapH;
    g_captureReq = false;
    if (capture) {
        // copy the composed image (letterbox + gamma) to a readback buffer
        g_capW = g_swapW; g_capH = g_swapH; g_capPitch = (g_capW * 4 + 255) & ~255u;
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd = {};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = (UINT64)g_capPitch * g_capH; bd.Height = 1; bd.DepthOrArraySize = 1;
        bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        g_capBuf.Reset();
        capture = SUCCEEDED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_capBuf)));
    }
    if (capture) {
        Barrier(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
        src.pResource = bb; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = g_capBuf.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {kRtFormat, g_capW, g_capH, 1, g_capPitch};
        g_cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Barrier(bb, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    } else {
        Barrier(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    }
    RTState(D3D12_RESOURCE_STATE_RENDER_TARGET);
    g_cl->Close();
    ID3D12CommandList* l[] = {g_cl.Get()};
    g_queue->ExecuteCommandLists(1, l);
    g_listOpen = false;
    HRESULT hr = g_swap->Present(g_vsync ? 1 : 0, (!g_vsync && g_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0);
    if (FAILED(hr)) LOG_ONCE("rd: Present failed %08lX", hr);
    g_queue->Signal(g_fence.Get(), ++g_fenceValue);
    if (capture) { WaitIdle(); g_capReady = true; }
    EndFrameSlot();
}

void SkipPresent() {
    if (!g_ready || !g_swap) return;
    PacerWait(false);
    if (g_listOpen) {
        g_cl->Close();
        ID3D12CommandList* l[] = {g_cl.Get()};
        g_queue->ExecuteCommandLists(1, l);
        g_listOpen = false;
    }
    g_queue->Signal(g_fence.Get(), ++g_fenceValue);
    EndFrameSlot();
}

void CaptureNextPresent() { g_captureReq = true; g_capReady = false; }

bool GetCapture(std::vector<uint32_t>& out, UINT& w, UINT& h) {
    if (!g_capReady || !g_capBuf) return false;
    g_capReady = false;
    uint8_t* p = nullptr;
    D3D12_RANGE rr = {0, (SIZE_T)g_capPitch * g_capH};
    if (FAILED(g_capBuf->Map(0, &rr, (void**)&p))) return false;
    w = g_capW; h = g_capH;
    out.resize((size_t)w * h);
    for (UINT y = 0; y < h; ++y) memcpy(&out[(size_t)y * w], p + (size_t)y * g_capPitch, w * 4);
    D3D12_RANGE none = {0, 0};
    g_capBuf->Unmap(0, &none);
    g_capBuf.Reset();
    return true;
}

uint32_t FrameIndex() { return g_frameIndex; }

static bool g_renewFence = false;
void RenewWorldFence() { g_renewFence = true; }
bool CreateWorldTargets(UINT w, UINT h, uint32_t gen) {
    if (!g_ready || !w || !h) return false;
    PacerWait(true);
    SubmitAndWait();
    WaitIdle();
    DropWorldTargets();
    const DWORD pid = GetCurrentProcessId();
    if (g_worldFence && (g_renewFence || g_worldFence->GetCompletedValue() == UINT64_MAX)) {   // lost with its other process: anew
        g_worldFence.Reset();
        if (g_worldFenceHandle) { CloseHandle(g_worldFenceHandle); g_worldFenceHandle = nullptr; }
    }
    g_renewFence = false;
    wchar_t name[96];
    if (!g_worldFence) {
        swprintf(name, 96, L"Local\\g2r_%lu_fence", pid);
        if (FAILED(g_dev->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&g_worldFence))) ||
            FAILED(g_dev->CreateSharedHandle(g_worldFence.Get(), nullptr, GENERIC_ALL, name, &g_worldFenceHandle))) {
            Log("rd: shared fence failed");
            g_worldFence.Reset();
            return false;
        }
        g_worldFenceValue = 0;
    }
    swprintf(name, 96, L"Local\\g2r_%lu_g%u_color", pid, gen);
    g_worldColor = SharedTarget(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, name, &g_worldHandle[0]);
    swprintf(name, 96, L"Local\\g2r_%lu_g%u_depth", pid, gen);
    g_worldDepth = SharedTarget(DXGI_FORMAT_R32_FLOAT, w, h, name, &g_worldHandle[1]);
    if (!g_worldColor || !g_worldDepth) {
        Log("rd: shared world targets %ux%u (generation %u) failed", w, h, gen);
        DropWorldTargets();
        return false;
    }
    swprintf(name, 96, L"Local\\g2r_%lu_g%u_preview", pid, gen);   // optional: without it items stay with the stream
    g_worldPreview = SharedTarget(DXGI_FORMAT_R8G8B8A8_UNORM, kG2PreviewAtlas, kG2PreviewAtlas, name, &g_worldHandle[2]);
    if (!g_worldPreview) Log("rd: shared preview atlas failed - inventory items stay with the stream");
    swprintf(name, 96, L"Local\\g2r_%lu_g%u_final", pid, gen);   // optional: without them no frame generation
    g_worldFinal = SharedTarget(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, name, &g_worldHandle[3], true);
    swprintf(name, 96, L"Local\\g2r_%lu_g%u_between", pid, gen);
    g_worldBetween = SharedTarget(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, name, &g_worldHandle[4], true);
    if (g_worldFinal && g_worldBetween) g_dev->CreateRenderTargetView(g_worldFinal->res.Get(), nullptr, RtvCpu(kRtvScene + 3));
    g_dev->CreateRenderTargetView(g_worldColor->res.Get(), nullptr, RtvCpu(kRtvScene + 1));
    g_dev->CreateRenderTargetView(g_worldDepth->res.Get(), nullptr, RtvCpu(kRtvScene + 2));
    Log("rd: shared world targets %ux%u, generation %u", w, h, gen);
    return true;
}
Tex* WorldColor() { return g_worldColor; }
Tex* WorldDepth() { return g_worldDepth; }
Tex* WorldPreview() { return g_worldPreview; }
uint64_t AdapterLuid() {
    if (!g_dev) return 0;
    LUID l = g_dev->GetAdapterLuid();
    return ((uint64_t)(uint32_t)l.HighPart << 32) | l.LowPart;
}
uint64_t ReleaseWorldTargets() {
    if (!g_worldFence) return 0;
    SubmitAndWait();
    g_queue->Signal(g_worldFence.Get(), ++g_worldFenceValue);
    return g_worldFenceValue;
}
bool WaitWorldFence(uint64_t v, DWORD ms) {
    if (!g_worldFence || !v) return false;
    uint64_t done = g_worldFence->GetCompletedValue();
    if (done < v && ms) {
        static HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        // The event may also fire for an earlier wait that timed out: only the fence value counts.
        const ULONGLONG until = GetTickCount64() + ms;
        if (evt) ResetEvent(evt);
        if (evt && SUCCEEDED(g_worldFence->SetEventOnCompletion(v, evt)))
            for (DWORD left = ms;;) {
                const DWORD r = WaitForSingleObject(evt, left);
                done = g_worldFence->GetCompletedValue();
                const ULONGLONG now = GetTickCount64();
                if (done >= v || r != WAIT_OBJECT_0 || now >= until) break;
                left = (DWORD)(until - now);
            }
        done = g_worldFence->GetCompletedValue();
    }
    if (done == UINT64_MAX) { LOG_ONCE("rd: the shared world fence is lost (g2render's device or process is gone)"); return false; }
    if (done < v) return false;
    if (v > g_worldFenceValue) g_worldFenceValue = v;   // rd's next release signals above g2render's last signal
    return true;
}
static bool ReadShared(Tex* t, const RECT& rIn, std::vector<uint32_t>& out) {
    if (!g_ready || !t) return false;
    const UINT tw = t->w, th = t->h;
    RECT r = {std::max<LONG>(0, rIn.left), std::max<LONG>(0, rIn.top), std::min<LONG>((LONG)tw, rIn.right), std::min<LONG>((LONG)th, rIn.bottom)};
    if (r.right <= r.left || r.bottom <= r.top) return false;
    UINT w = r.right - r.left, h = r.bottom - r.top, pitch = (w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd = {};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = (UINT64)pitch * h; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> rb;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)))) return false;
    EnsureList();
    TexState(t, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
    src.pResource = t->res.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = rb.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch};
    D3D12_BOX box = {(UINT)r.left, (UINT)r.top, 0, (UINT)r.right, (UINT)r.bottom, 1};
    g_cl->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
    TexState(t, D3D12_RESOURCE_STATE_COMMON);
    SubmitAndWait();
    uint8_t* p = nullptr;
    D3D12_RANGE rr = {0, (SIZE_T)pitch * h};
    if (FAILED(rb->Map(0, &rr, (void**)&p))) return false;
    out.resize((size_t)w * h);
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x) {
            const uint8_t* q = p + (size_t)y * pitch + x * 4;   // R, G, B, A
            out[(size_t)y * w + x] = ((uint32_t)q[3] << 24) | ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2];
        }
    D3D12_RANGE none = {0, 0};
    rb->Unmap(0, &none);
    return true;
}

bool ReadWorldColor(const RECT& r, std::vector<uint32_t>& out) { return ReadShared(g_worldColor, r, out); }
Tex* WorldFinal() { return g_worldFinal && g_worldBetween ? g_worldFinal : nullptr; }
bool ReadWorldFinal(std::vector<uint32_t>& out) { return ReadShared(g_worldFinal, RECT{0, 0, 1 << 20, 1 << 20}, out); }
bool ReadWorldBetween(std::vector<uint32_t>& out) { return ReadShared(g_worldBetween, RECT{0, 0, 1 << 20, 1 << 20}, out); }
bool CompositeWorld(const float toGame[2]) {
    if (!g_ready || !g_worldColor || !g_worldDepth || g_worldColor->w != g_rtW || g_worldColor->h != g_rtH) return false;
    EnsureList();
    ID3D12PipelineState* pso = GetPso(PSO_COMPOSITE, nullptr);
    if (!pso) return false;
    CB cb = {};
    cb.blitSrc[2] = 1; cb.blitSrc[3] = 1;
    cb.blitDst[0] = -1; cb.blitDst[1] = 1; cb.blitDst[2] = 1; cb.blitDst[3] = -1;
    cb.tfactor[0] = toGame ? toGame[0] : 0; cb.tfactor[1] = toGame ? toGame[1] : 1;
    Sampler sa; sa.addrU = sa.addrV = 3; sa.mag = sa.min = 1; sa.mip = 1;
    D3D12_GPU_DESCRIPTOR_HANDLE srv = {}, smp = {};
    D3D12_GPU_VIRTUAL_ADDRESS cbGpu = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {   // as in Draw: redo the allocations if one of them flushed
        UINT64 flushes = g_flushes;
        srv = SrvTable(g_worldColor->srv, g_worldDepth->srv);
        smp = SamplerTable(sa, sa);
        cbGpu = PushCB(cb);
        if (g_flushes == flushes) break;
    }
    TexState(g_worldColor, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    TexState(g_worldDepth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (pso != g_curPso) { g_cl->SetPipelineState(pso); g_curPso = pso; }
    g_cl->SetGraphicsRootConstantBufferView(0, cbGpu);
    g_cl->SetGraphicsRootDescriptorTable(1, srv);
    g_cl->SetGraphicsRootDescriptorTable(2, smp);
    D3D12_RECT sc = {0, 0, (LONG)g_rtW, (LONG)g_rtH};
    g_cl->RSSetScissorRects(1, &sc);
    g_cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_cl->DrawInstanced(6, 1, 0, 0);
    TexState(g_worldColor, D3D12_RESOURCE_STATE_COMMON);   // shared: back to COMMON for g2render
    TexState(g_worldDepth, D3D12_RESOURCE_STATE_COMMON);
    return true;
}

void DebugFillWorld(uint32_t argb, float depth) {
    if (!g_ready || !g_worldColor || !g_worldDepth) return;
    EnsureList();
    TexState(g_worldColor, D3D12_RESOURCE_STATE_RENDER_TARGET);
    TexState(g_worldDepth, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const float c[4] = {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f, (argb & 255) / 255.0f, (argb >> 24) / 255.0f};
    const float d[4] = {depth, depth, depth, depth};
    g_cl->ClearRenderTargetView(RtvCpu(kRtvScene + 1), c, 0, nullptr);
    g_cl->ClearRenderTargetView(RtvCpu(kRtvScene + 2), d, 0, nullptr);
    TexState(g_worldColor, D3D12_RESOURCE_STATE_COMMON);
    TexState(g_worldDepth, D3D12_RESOURCE_STATE_COMMON);
}
bool DeviceAlive() { return g_dev && SUCCEEDED(g_dev->GetDeviceRemovedReason()); }
uint64_t WorldFenceCompleted() { return g_worldFence ? g_worldFence->GetCompletedValue() : 0; }
void DebugSignalWorldFence(uint64_t v) {
    if (g_worldFence) g_worldFence->Signal(v);
}

void Shutdown() {
    if (!g_ready) return;
    PacerStop();
    SubmitAndWait();
    WaitIdle();
    DropWorldTargets();
    g_worldFence.Reset();
    if (g_worldFenceHandle) { CloseHandle(g_worldFenceHandle); g_worldFenceHandle = nullptr; }
    for (auto& f : g_frame) { RetireFrame(f); f.ring.Reset(); f.alloc.Reset(); }
    delete g_white; g_white = nullptr;
    delete g_gammaLut; g_gammaLut = nullptr;
    g_psoCache.clear(); g_samplerCache.clear(); g_samplerNext = 0;
    for (auto& b : g_swapBuf) b.Reset();
    g_capBuf.Reset(); g_capReady = false; g_captureReq = false;
    g_swap.Reset(); g_rt.Reset(); g_depth.Reset(); g_cl.Reset(); g_fence.Reset(); g_queue.Reset();
    g_rtvHeap.Reset(); g_dsvHeap.Reset(); g_stagingHeap.Reset(); g_gpuSrvHeap.Reset(); g_samplerHeap.Reset();
    g_rootSig.Reset(); g_vs3d.Reset(); g_ps3d.Reset(); g_vsBlit.Reset(); g_psBlit.Reset(); g_psPresent.Reset();
    g_dev.Reset(); g_factory.Reset();
    g_freeSrv.clear(); g_nextSrv = 0;
    if (g_fenceEvent) { CloseHandle(g_fenceEvent); g_fenceEvent = nullptr; }
    g_ready = false;
}

}  // namespace rd
