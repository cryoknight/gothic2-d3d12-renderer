#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <unordered_map>
#include <wrl/client.h>
#include "device.h"
#include "effects.h"
#include "log.h"
#include "motion.h"
#include "effects_vs.h"
#include "effects_ps.h"
#include "effects_r_vs.h"
#include "effects_r_ps.h"
#include "rt_light.h"
#include "rt_scene.h"
#include "glow_vs.h"
#include "glow_down_ps.h"
#include "glow_up_ps.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
namespace {
constexpr UINT kFrames = 3, kMips = 6;   // of the glow: full size, then five halvings
constexpr uint64_t kSlotBytes = (uint64_t)kG2MaxEffectVerts * sizeof(EffectVertex);
struct EffectConstants { float viewProj[16], fogColor[4], fogRange[2], depthToZ[2]; uint32_t flags, kind; float share, webbed, tile[2][4], eye[3], flat; };   // effects.hlsl
DXGI_FORMAT g_scene = DXGI_FORMAT_UNKNOWN;
constexpr uint32_t kLit = 16;             // effects.hlsl: takes the light of its place
ComPtr<ID3D12RootSignature> g_root, g_rayRoot, g_glowRoot;   // g_rayRoot: with rt_draw.hlsli's parameters
std::unordered_map<uint32_t, ComPtr<ID3D12PipelineState>> g_pso;   // rays << 16 | srcBlend << 8 | dstBlend
ComPtr<ID3D12PipelineState> g_down, g_up;
ComPtr<ID3D12Resource> g_verts, g_glow;
uint8_t* g_cpu = nullptr;
ComPtr<ID3D12DescriptorHeap> g_rtv, g_srv;
UINT g_w = 0, g_h = 0;

D3D12_CPU_DESCRIPTOR_HANDLE MipRtv(UINT m) {
    auto h = g_rtv->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)m * Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return h;
}
void MipState(ID3D12GraphicsCommandList* cl, UINT m, bool target) {
    const D3D12_RESOURCE_STATES a = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, b = D3D12_RESOURCE_STATE_RENDER_TARGET;
    D3D12_RESOURCE_BARRIER br = {};
    br.Transition = {g_glow.Get(), m, target ? a : b, target ? b : a};
    cl->ResourceBarrier(1, &br);
}
bool Root(const D3D12_ROOT_SIGNATURE_DESC& d, ComPtr<ID3D12RootSignature>* out) {
    ComPtr<ID3DBlob> blob, err;
    return SUCCEEDED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) &&
           SUCCEEDED(Device()->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
}
D3D12_STATIC_SAMPLER_DESC Linear(D3D12_TEXTURE_ADDRESS_MODE mode) {
    D3D12_STATIC_SAMPLER_DESC s = {};
    s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = mode;
    s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    s.MaxLOD = D3D12_FLOAT32_MAX;
    s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    return s;
}
ID3D12PipelineState* PsoFor(uint32_t src, uint32_t dst, bool rays) {
    ComPtr<ID3D12PipelineState>& pso = g_pso[(rays ? 1u << 16 : 0) | src << 8 | dst];
    if (pso) return pso.Get();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = (rays ? g_rayRoot : g_root).Get();
    q.VS = {g_effectsVS, sizeof(g_effectsVS)};
    q.PS = {g_effectsPS, sizeof(g_effectsPS)};
    if (rays) { q.VS = {g_effectsRVS, sizeof(g_effectsRVS)}; q.PS = {g_effectsRPS, sizeof(g_effectsRPS)}; }
    const D3D12_INPUT_ELEMENT_DESC il[4] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"SOFT", 0, DXGI_FORMAT_R32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    q.InputLayout = {il, 4};
    for (int i = 0; i < 2; ++i) {   // [1]: the glow - smoke in front of a flame takes its light, as in the picture
        D3D12_RENDER_TARGET_BLEND_DESC& b = q.BlendState.RenderTarget[i];
        b.BlendEnable = TRUE;
        b.SrcBlend = (D3D12_BLEND)src; b.DestBlend = (D3D12_BLEND)dst; b.BlendOp = D3D12_BLEND_OP_ADD;   // same numbers as D3DBLEND
        b.SrcBlendAlpha = D3D12_BLEND_ZERO; b.DestBlendAlpha = D3D12_BLEND_ONE; b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.RasterizerState.DepthClipEnable = TRUE;
    q.DepthStencilState.DepthEnable = TRUE;
    q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.BlendState.IndependentBlendEnable = TRUE;
    D3D12_RENDER_TARGET_BLEND_DESC& r = q.BlendState.RenderTarget[2];   // Phase 2: how reactive, the most of all that lie here
    r.BlendEnable = TRUE;
    r.SrcBlend = r.DestBlend = r.SrcBlendAlpha = r.DestBlendAlpha = D3D12_BLEND_ONE;
    r.BlendOp = r.BlendOpAlpha = D3D12_BLEND_OP_MAX;
    r.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    q.NumRenderTargets = 3;
    q.RTVFormats[0] = q.RTVFormats[1] = g_scene;
    q.RTVFormats[2] = kReactiveFormat;
    q.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    q.SampleDesc.Count = 1;
    if (FAILED(Device()->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&pso)))) RLog("effects: no pipeline for blend %u/%u", src, dst);
    return pso.Get();
}

void Viewport(ID3D12GraphicsCommandList* cl, UINT w, UINT h) {
    const D3D12_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)w, (LONG)h};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);
}
void GlowPass(ID3D12GraphicsCommandList* cl, UINT from, UINT to, float weight) {
    const auto size = [](UINT v, UINT m) { return v >> m ? v >> m : 1u; };
    MipState(cl, to, true);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = MipRtv(to);
    cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    Viewport(cl, size(g_w, to), size(g_h, to));
    const float k[4] = {1.0f / size(g_w, from), 1.0f / size(g_h, from), weight, 0};
    cl->SetGraphicsRoot32BitConstants(0, 4, k, 0);
    auto srv = g_srv->GetGPUDescriptorHandleForHeapStart();
    srv.ptr += (UINT64)from * Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cl->SetGraphicsRootDescriptorTable(1, srv);
    cl->DrawInstanced(3, 1, 0, 0);
    MipState(cl, to, false);
}
}  // namespace

bool EffectsSetup(DXGI_FORMAT scene) {
    g_scene = scene;
    ID3D12Device* dev = Device();
    const D3D12_DESCRIPTOR_RANGE t0 = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0}, t1 = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1};
    D3D12_ROOT_PARAMETER rp[3 + kRtDrawParams] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(EffectConstants) / 4;
    rp[1].ParameterType = rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable = {1, &t0};
    rp[2].DescriptorTable = {1, &t1};
    rp[1].ShaderVisibility = rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_STATIC_SAMPLER_DESC wrap = Linear(D3D12_TEXTURE_ADDRESS_MODE_WRAP), clamp = Linear(D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
    if (!Root({3, rp, 1, &wrap, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT}, &g_root)) return false;
    if (RtAvailable()) {
        const D3D12_STATIC_SAMPLER_DESC both[2] = {wrap, RtDrawSampler()};
        RtDrawParams(rp + 3);
        if (!Root({3 + kRtDrawParams, rp, 2, both, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT}, &g_rayRoot)) RtRefuse("no root signature for effects");
    }
    rp[0].Constants.Num32BitValues = 4;
    if (!Root({2, rp, 1, &clamp, D3D12_ROOT_SIGNATURE_FLAG_NONE}, &g_glowRoot)) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = g_glowRoot.Get();
    q.VS = {g_glowVS, sizeof(g_glowVS)};
    q.PS = {g_glowDownPS, sizeof(g_glowDownPS)};
    D3D12_RENDER_TARGET_BLEND_DESC& b = q.BlendState.RenderTarget[0];
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.NumRenderTargets = 1;
    q.RTVFormats[0] = scene;
    q.SampleDesc.Count = 1;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_down)))) return false;
    q.PS = {g_glowUpPS, sizeof(g_glowUpPS)};
    b.BlendEnable = TRUE;
    b.SrcBlend = b.DestBlend = b.SrcBlendAlpha = b.DestBlendAlpha = D3D12_BLEND_ONE;
    b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_up)))) return false;

    const D3D12_HEAP_PROPERTIES up = {D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC bd = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, kSlotBytes * kFrames, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    const D3D12_DESCRIPTOR_HEAP_DESC rh = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kMips};
    const D3D12_DESCRIPTOR_HEAP_DESC sh = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMips, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_verts))) &&
           SUCCEEDED(g_verts->Map(0, nullptr, (void**)&g_cpu)) && SUCCEEDED(dev->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&g_rtv))) &&
           SUCCEEDED(dev->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&g_srv)));
}

bool EffectsTargets(uint32_t w, uint32_t h, D3D12_CPU_DESCRIPTOR_HANDLE glowView, D3D12_CPU_DESCRIPTOR_HANDLE glowView2) {
    g_glow.Reset();
    if (!g_srv || w < 1u << kMips || h < 1u << kMips) return false;
    ID3D12Device* dev = Device();
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, kMips, g_scene, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                   D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    const D3D12_CLEAR_VALUE cv = {g_scene};
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv, IID_PPV_ARGS(&g_glow)))) return false;
    g_w = w; g_h = h;
    auto srv = g_srv->GetCPUDescriptorHandleForHeapStart();
    for (UINT m = 0; m < kMips; ++m) {
        D3D12_RENDER_TARGET_VIEW_DESC rv = {g_scene, D3D12_RTV_DIMENSION_TEXTURE2D};
        rv.Texture2D.MipSlice = m;
        dev->CreateRenderTargetView(g_glow.Get(), &rv, MipRtv(m));
        D3D12_SHADER_RESOURCE_VIEW_DESC sv = {g_scene, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
        sv.Texture2D.MostDetailedMip = m;
        sv.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(g_glow.Get(), &sv, srv);
        if (m == 1) { dev->CreateShaderResourceView(g_glow.Get(), &sv, glowView); dev->CreateShaderResourceView(g_glow.Get(), &sv, glowView2); }
        srv.ptr += dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    return true;
}

bool EffectsDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const uint8_t* effectSlot, const EffectsFrame& f) {
    if (!g_glow || !effectSlot || !p.effectDraws || p.effectDraws > kG2MaxEffectDraws || p.effectVerts > kG2MaxEffectVerts) return false;
    const EffectDraw* draws = (const EffectDraw*)effectSlot;
    memcpy(g_cpu + kSlotBytes * f.slot, effectSlot + kG2MaxEffectDraws * sizeof(EffectDraw), p.effectVerts * sizeof(EffectVertex));
    MipState(cl, 0, true);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv[3] = {f.scene, MipRtv(0), f.reactive};
    const float black[4] = {};
    cl->ClearRenderTargetView(rtv[1], black, 0, nullptr);
    cl->OMSetRenderTargets(3, rtv, FALSE, &f.dsv);
    ID3D12DescriptorHeap* heaps[] = {f.heap};
    cl->SetDescriptorHeaps(1, heaps);
    const bool rays = f.traced && g_rayRoot && RtLit();
    cl->SetGraphicsRootSignature((rays ? g_rayRoot : g_root).Get());
    if (rays) RtBindDraw(cl, 3);
    cl->SetGraphicsRootDescriptorTable(2, f.depth);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VERTEX_BUFFER_VIEW vb = {g_verts->GetGPUVirtualAddress() + kSlotBytes * f.slot, (UINT)(p.effectVerts * sizeof(EffectVertex)), sizeof(EffectVertex)};
    cl->IASetVertexBuffers(0, 1, &vb);
    EffectConstants k = {};
    memcpy(k.viewProj, f.viewProj, sizeof(k.viewProj));
    memcpy(k.fogColor, f.fogColor, sizeof(k.fogColor));
    k.fogRange[0] = p.fog.start; k.fogRange[1] = p.fog.end;
    k.depthToZ[0] = p.proj[10]; k.depthToZ[1] = p.proj[14];
    memcpy(k.eye, f.eye, sizeof(k.eye));
    const EffectVertex* const verts = (const EffectVertex*)(effectSlot + kG2MaxEffectDraws * sizeof(EffectDraw));
    bool light = false;
    for (uint32_t i = 0; i < p.effectDraws; ++i) {
        const EffectDraw& d = draws[i];
        if (d.first > p.effectVerts || d.count > p.effectVerts - d.first || d.srcBlend < 1 || d.srcBlend > 10 || d.dstBlend < 1 || d.dstBlend > 10) continue;
        if (f.traced && d.dstBlend == D3D12_BLEND_ZERO && !(d.flags & EFFECT_LEVEL)) continue;   // only darkens: a round shadow
        D3D12_GPU_DESCRIPTOR_HANDLE srv;
        if (!f.texture(d.texId, &srv)) continue;
        ID3D12PipelineState* pso = PsoFor(d.srcBlend, d.dstBlend, rays);
        if (!pso) continue;
        k.flags = d.flags & ~(p.fog.enabled ? 0u : (uint32_t)EFFECT_FOG);
        if (d.srcBlend == D3D12_BLEND_ONE) k.flags |= 64;      // effects.hlsl
        if (d.srcBlend == D3D12_BLEND_SRC_ALPHA && d.dstBlend == D3D12_BLEND_INV_SRC_ALPHA) k.flags |= kLit;   // covers what is behind it: smoke, dust, glass
        k.kind = d.dstBlend == D3D12_BLEND_ONE ? 1 : d.dstBlend == D3D12_BLEND_ZERO ? 2 : 0;
        light |= k.kind == 1;
        cl->SetPipelineState(pso);
        WebDraw web = {};
        const bool blends = d.srcBlend == D3D12_BLEND_SRC_ALPHA && (d.dstBlend == D3D12_BLEND_ONE || d.dstBlend == D3D12_BLEND_INV_SRC_ALPHA);   // what is half there can be drawn half
        if (d.count && blends && (d.flags & (d.dstBlend == D3D12_BLEND_ONE ? EFFECT_TEX_ALPHA | EFFECT_TEX_COLOR : EFFECT_TEX_ALPHA))) {
            const float* at = verts[d.first].pos;
            const float x = at[0] - f.eye[0], y = at[1] - f.eye[1], z = at[2] - f.eye[2];
            if (!f.web(d.texId, sqrtf(x * x + y * y + z * z), &web)) web.share = 0;
        }
        for (int webbed = web.share >= 1 ? 1 : 0; webbed <= (web.share > 0 ? 1 : 0); ++webbed) {   // the game's picture goes as the threads come
            k.webbed = (float)webbed;
            k.share = webbed ? web.share : 1 - web.share;
            if (webbed) { memcpy(k.tile, web.kind->tile, sizeof(k.tile)); k.flat = web.kind->flat; k.flags |= kLit; }   // the game shows its own as bright in the dark
            cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
            cl->SetGraphicsRootDescriptorTable(1, webbed ? web.srv : srv);
            cl->DrawInstanced(d.count, 1, d.first, 0);
        }
    }
    MipState(cl, 0, false);
    if (!light || p.glow <= 0) return false;
    ID3D12DescriptorHeap* own[] = {g_srv.Get()};
    cl->SetDescriptorHeaps(1, own);
    cl->SetGraphicsRootSignature(g_glowRoot.Get());
    cl->SetPipelineState(g_down.Get());
    for (UINT m = 1; m < kMips; ++m) GlowPass(cl, m - 1, m, 1);
    cl->SetPipelineState(g_up.Get());
    for (UINT m = kMips - 1; m > 1; --m) GlowPass(cl, m, m - 1, 0.85f);
    return true;
}

void EffectsReset() {
    if (g_verts && g_cpu) g_verts->Unmap(0, nullptr);
    g_cpu = nullptr;
    g_pso.clear();
    g_root.Reset(); g_rayRoot.Reset(); g_glowRoot.Reset(); g_down.Reset(); g_up.Reset(); g_verts.Reset(); g_glow.Reset(); g_rtv.Reset(); g_srv.Reset();
}
}  // namespace g2r
