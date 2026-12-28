#include "rt_light.h"
#include "rt_probes.h"
#include "rt_denoise.h"
#include "air.h"
#include "world.h"
#include "rt_scene.h"
#include "device.h"
#include "log.h"
#include <wrl/client.h>
#include <math.h>
#include <string.h>
#include "rt_direct_cs.h"
#include "rt_screen_vs.h"
#include "rt_compose_ps.h"

using Microsoft::WRL::ComPtr;

namespace g2r {
namespace {
constexpr DXGI_FORMAT kLightFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr uint32_t kSlots = 3;
constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
ComPtr<ID3D12PipelineState> g_direct, g_compose;
ComPtr<ID3D12Resource> g_light, g_cb;
uint8_t* g_cbCpu = nullptr;
D3D12_GPU_VIRTUAL_ADDRESS g_cbLast = 0, g_lamps = 0;   // this frame's, once the picture is lit
bool g_lit = false, g_air = false;
uint32_t g_w = 0, g_h = 0, g_count = 0, g_cbNext = 0, g_cbSlot = 0;
constexpr uint32_t kCbStride = 512, kCbs = 11;   // per frame: up to 3 grids, the picture, 5 to smooth it, the air
bool g_bad = false;

float Smooth(float a, float b, float x) { const float t = fminf(fmaxf((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t); }
bool Setup() {
    if (g_compose) return true;
    if (g_bad || !RtRoot()) return false;
    g_bad = true;
    D3D12_COMPUTE_PIPELINE_STATE_DESC c = {RtRoot(), {g_rtDirectCS, sizeof(g_rtDirectCS)}};
    if (FAILED(Device()->CreateComputePipelineState(&c, IID_PPV_ARGS(&g_direct)))) { RLog("ray-traced light: shader refused"); return false; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {};
    d.pRootSignature = RtRoot();
    d.VS = {g_rtScreenVS, sizeof(g_rtScreenVS)}; d.PS = {g_rtComposePS, sizeof(g_rtComposePS)};
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1; d.RTVFormats[0] = kLightFormat; d.SampleDesc.Count = 1;
    d.BlendState.RenderTarget[0] = {TRUE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_OP_ADD, D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP,
                                    D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE};
    if (FAILED(Device()->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_compose)))) { RLog("ray-traced light: compose shader refused"); return false; }
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC b = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, kCbStride * kCbs * kSlots, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_cb))) ||
        FAILED(g_cb->Map(0, nullptr, (void**)&g_cbCpu))) { g_compose.Reset(); return false; }
    g_bad = false;
    return true;
}
void Barrier(ID3D12GraphicsCommandList* cl, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER t = {};
    t.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    cl->ResourceBarrier(1, &t);
}
void PutCb(ID3D12GraphicsCommandList* cl, const RtConstants& c) {
    const uint32_t at = (g_cbSlot * kCbs + g_cbNext++ % kCbs) * kCbStride;
    memcpy(g_cbCpu + at, &c, sizeof(c));
    g_cbLast = g_cb->GetGPUVirtualAddress() + at;
    cl->SetComputeRootConstantBufferView(0, g_cb->GetGPUVirtualAddress() + at);
    cl->SetGraphicsRootConstantBufferView(0, g_cb->GetGPUVirtualAddress() + at);
}
}  // namespace

SkyLight SkyLightAt(const SkyState& s) {
    SkyLight l = {};
    if (!s.on && !s.sunDir[0] && !s.sunDir[1] && !s.sunDir[2]) return l;   // no sky here; under water it is only not drawn
    const float up = s.sunDir[1], day = Smooth(-0.04f, 0.10f, up), high = Smooth(0.0f, 0.45f, up), dry = 1 - 0.8f * s.rain;
    const float dusk = Smooth(-0.25f, 0.0f, up), night = 1 - Smooth(-0.22f, 0.02f, up);
    const float noon[3] = {1.55f, 1.42f, 1.20f}, low[3] = {1.25f, 0.55f, 0.20f};
    const float skyNoon[3] = {0.20f, 0.25f, 0.34f}, skyLow[3] = {0.25f, 0.19f, 0.22f}, skyNight[3] = {0.040f, 0.058f, 0.112f}, grey[3] = {0.20f, 0.21f, 0.23f};
    const float glow[3] = {1.0f, 0.40f, 0.20f};
    const float moon[3] = {0.32f, 0.39f, 0.49f};
    for (int i = 0; i < 3; ++i) {
        l.sun[i] = (low[i] + (noon[i] - low[i]) * high) * day * dry;
        l.moon[i] = moon[i] * Smooth(-0.02f, 0.2f, s.moonDir[1]) * night * dry;
        const float clear = skyLow[i] + (skyNoon[i] - skyLow[i]) * high;
        l.glow[i] = glow[i] * dusk * (1 - high) * dry;
        l.sky[i] = skyNight[i] + ((clear + (grey[i] * (0.4f + 0.6f * high) - clear) * 0.6f * s.rain) - skyNight[i]) * dusk;
    }
    return l;
}

bool RtLightTargets(uint32_t w, uint32_t h, ID3D12Resource* depth, ID3D12Resource* normal, ID3D12Resource* albedo, ID3D12Resource* motion, ID3D12Resource* bump, ID3D12Resource* waterZ) {
    g_light.Reset();
    g_w = g_h = 0;
    if (!Setup() || !ProbesTargets()) return false;
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, kLightFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, kRead, nullptr, IID_PPV_ARGS(&g_light)))) { RLog("ray-traced light: no memory"); return false; }
    Device()->CreateShaderResourceView(depth, nullptr, RtPassSrv(0, 0));
    Device()->CreateShaderResourceView(normal, nullptr, RtPassSrv(0, 1));
    Device()->CreateShaderResourceView(albedo, nullptr, RtPassSrv(0, 2));
    Device()->CreateShaderResourceView(g_light.Get(), nullptr, RtPassSrv(0, 3));
    Device()->CreateUnorderedAccessView(g_light.Get(), nullptr, nullptr, RtPassUav(0, 0));
    DenoiseTargets(w, h, depth, normal, albedo, g_light.Get(), motion);   // without it: noisy, but there
    ProbesShare(kDenoisedTable);
    for (uint32_t t : {0u, kDenoisedTable}) Device()->CreateShaderResourceView(bump, nullptr, RtPassSrv(t, 7));
    AirTargets(depth, waterZ);                                                // without it: no mist
    g_w = w; g_h = h;
    return true;
}
void RtLightReset() { AirReset(); ProbesReset(); DenoiseReset(); g_direct.Reset(); g_compose.Reset(); g_light.Reset(); g_cb.Reset(); g_cbCpu = nullptr; g_w = g_h = g_count = 0; g_bad = false; }
void RtLightNewLevel() { AirForget(); ProbesNewLevel(); DenoiseForget(); }
void RtLightSkipped() { DenoiseForget(); AirForget(); }
bool RtLit() { return g_lit; }
void RtLightOver() { g_lit = g_air = false; }
bool RtAirDraw(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE scene) {
    if (g_air) AirDraw(cl, g_cbLast, scene);
    return g_air;
}
void RtBindDraw(ID3D12GraphicsCommandList* cl, uint32_t first) {
    cl->SetGraphicsRootConstantBufferView(first, g_cbLast);
    cl->SetGraphicsRootShaderResourceView(first + 1, RtTlas());
    cl->SetGraphicsRootShaderResourceView(first + 2, RtGeometryTable());
    cl->SetGraphicsRootShaderResourceView(first + 3, g_lamps);
    cl->SetGraphicsRootDescriptorTable(first + 4, RtHeap()->GetGPUDescriptorHandleForHeapStart());
    cl->SetGraphicsRootDescriptorTable(first + 5, RtPassTable(0));
}
ID3D12Resource* RtDirectLight() { return g_light.Get(); }
ID3D12Resource* RtSmoothLight() { return DenoisedLight() ? DenoisedLight() : g_light.Get(); }

bool RtLightDraw(ID3D12GraphicsCommandList* cl, const RtFrame& f) {
    g_lit = g_air = false;
    if (!g_light || !RtTlas()) return false;
    const FramePacket& p = *f.p;
    const float* k = RtCamera();
    RtConstants c = {};
    memcpy(c.cam, k, 12); memcpy(c.dirX, k + 4, 12); memcpy(c.dirY, k + 8, 12); memcpy(c.dir0, k + 12, 12);
    c.frame = g_count++;
    c.alphaRef = k[7];
    c.skyOn = p.sky.on ? 1.0f : 0.0f;
    c.roomFog = f.roomFog;
    const float vp[4] = {f.viewport.TopLeftX, f.viewport.TopLeftY, f.viewport.Width, f.viewport.Height};
    memcpy(c.viewport, vp, 16); memcpy(c.jitterNdc, f.jitterNdc, 8); memcpy(c.fogColor, f.fogColor, 16);
    c.depthToZ[0] = p.proj[10]; c.depthToZ[1] = p.proj[14];
    const SkyLight s = SkyLightAt(p.sky);
    memcpy(c.sunDir, p.sky.sunDir, 12); memcpy(c.moonDir, p.sky.moonDir, 12);
    memcpy(c.sunCol, s.sun, 12); memcpy(c.moonCol, s.moon, 12);
    memcpy(c.skyCol, s.sky, 12); memcpy(c.skyGlow, s.glow, 12);
    const float floor[3] = {0.022f, 0.024f, 0.030f};   // nowhere is quite black
    if (!p.pureRays) { memcpy(c.ambient, floor, 12); c.seep = 1; }
    c.picks = p.rays == RAYS_LOW ? 1.0f : p.rays >= RAYS_ULTRA ? 6.0f : p.rays >= RAYS_HIGH ? 4.0f : 2.0f;
    c.gather = p.rays >= RAYS_ULTRA ? 2.0f : p.rays == RAYS_VERY_HIGH ? 1.0f : 0.0f;
    c.bounces = p.rays >= RAYS_ULTRA ? 2.0f : 1.0f;
    c.shineRays = p.rays >= RAYS_ULTRA ? 4.0f : p.rays == RAYS_VERY_HIGH ? 2.0f : 0.0f;
    c.mirrors = p.rays == RAYS_LOW ? 0.0f : 1.0f;
    c.discSize = 0.0087f;               // half a degree: twice the real sun, softer
    c.fogRange[0] = p.fog.start; c.fogRange[1] = p.fog.end;
    c.size[0] = g_w; c.size[1] = g_h;
    g_cbSlot = f.slot; g_cbNext = 0;
    ID3D12DescriptorHeap* heap = RtHeap();
    cl->SetDescriptorHeaps(1, &heap);
    cl->SetComputeRootSignature(RtRoot());
    cl->SetComputeRootShaderResourceView(1, RtTlas());
    cl->SetComputeRootShaderResourceView(2, RtGeometryTable());
    cl->SetComputeRootDescriptorTable(3, heap->GetGPUDescriptorHandleForHeapStart());
    cl->SetComputeRootDescriptorTable(5, RtPassTable(0));
    cl->SetComputeRootShaderResourceView(6, f.lightGrid);
    cl->SetGraphicsRootSignature(RtRoot());
    AirGroundBind(cl, &c);
    ProbesUpdate(cl, &c, PutCb, p.rays);
    GpuStepDone(cl, STEP_PROBES);
    PutCb(cl, c);
    cl->SetPipelineState(g_direct.Get());
    Barrier(cl, g_light.Get(), kRead, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cl->Dispatch((g_w + 7) / 8, (g_h + 7) / 8, 1);
    Barrier(cl, g_light.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kRead);
    GpuStepDone(cl, STEP_LIGHT);
    AirFrame af = {&p, {}, f.time, f.follows, f.water};
    memcpy(af.prevViewProj, f.prevViewProj, sizeof(af.prevViewProj));
    const uint32_t table = Denoise(cl, c, f.viewZ, f.follows, PutCb);
    GpuStepDone(cl, STEP_SMOOTH);
    cl->SetPipelineState(g_compose.Get());
    cl->SetGraphicsRootShaderResourceView(1, RtTlas());          // for what polished metal mirrors
    cl->SetGraphicsRootShaderResourceView(2, RtGeometryTable());
    cl->SetGraphicsRootDescriptorTable(3, heap->GetGPUDescriptorHandleForHeapStart());
    cl->SetGraphicsRootShaderResourceView(6, f.lightGrid);
    cl->SetGraphicsRootDescriptorTable(5, RtPassTable(table));
    cl->OMSetRenderTargets(1, &f.scene, FALSE, nullptr);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
    g_lamps = f.lightGrid;
    g_air = AirLight(cl, &c, af, PutCb);
    return g_lit = true;
}
}  // namespace g2r
