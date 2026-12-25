#include "air.h"
#include "device.h"
#include "log.h"
#include "rt_scene.h"
#include "rt_denoise.h"
#include <wrl/client.h>
#include <algorithm>
#include <memory>
#include <math.h>
#include <string.h>
#include "air_cs.h"
#include "air_sum_cs.h"
#include "air_ps.h"
#include "rt_screen_vs.h"

using Microsoft::WRL::ComPtr;

namespace g2r {
AirGround AirGroundOf(const WorldVertex* v, const uint32_t* idx, uint32_t ni, const std::vector<bool>& ground, const std::vector<bool>* nature) {
    AirGround g;
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (uint32_t t = 0; t < ni / 3; ++t) {
        if (!ground[t]) continue;
        for (int k = 0; k < 3; ++k) for (int a = 0; a < 2; ++a) {
            const float x = v[idx[t * 3 + k]].pos[a * 2];
            lo[a] = (std::min)(lo[a], x); hi[a] = (std::max)(hi[a], x);
        }
    }
    if (lo[0] > hi[0]) return g;
    const float size = (std::max)(hi[0] - lo[0], hi[1] - lo[1]);
    g.w = g.h = 512;
    g.cell = (std::max)(size / 512, 25.0f);
    g.at[0] = lo[0]; g.at[1] = lo[1];
    const int n = 512;
    constexpr float kNone = -1e30f;
    std::vector<float> y((size_t)n * n, kNone);
    g.nature.assign((size_t)n * n, 1);
    for (uint32_t t = 0; t < ni / 3; ++t) {
        if (!ground[t]) continue;
        const float *a = v[idx[t * 3]].pos, *b = v[idx[t * 3 + 1]].pos, *c = v[idx[t * 3 + 2]].pos;
        auto X = [&](const float* p) { return (p[0] - lo[0]) / g.cell - 0.5f; };
        auto Z = [&](const float* p) { return (p[2] - lo[1]) / g.cell - 0.5f; };
        const float ax = X(a), az = Z(a), ux = X(b) - ax, uz = Z(b) - az, wx = X(c) - ax, wz = Z(c) - az, det = ux * wz - uz * wx;
        if (fabsf(det) < 1e-6f) continue;             // a wall
        const int x0 = (std::max)(0, (int)ceilf((std::min)({ax, X(b), X(c)}))), x1 = (std::min)(n - 1, (int)floorf((std::max)({ax, X(b), X(c)})));
        const int z0 = (std::max)(0, (int)ceilf((std::min)({az, Z(b), Z(c)}))), z1 = (std::min)(n - 1, (int)floorf((std::max)({az, Z(b), Z(c)})));
        for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
            const float px = x - ax, pz = z - az, s = (px * wz - pz * wx) / det, r = (ux * pz - uz * px) / det;
            if (s < -1e-4f || r < -1e-4f || s + r > 1.0002f) continue;
            float& at = y[(size_t)z * n + x];
            const float here = a[1] + s * (b[1] - a[1]) + r * (c[1] - a[1]);
            if (here > at) { at = here; g.nature[(size_t)z * n + x] = !nature || (*nature)[t]; }
        }
    }
    // holes take the lowest of what is next to them, a row at a time from both sides
    for (int pass = 0; pass < 2; ++pass) for (int o = 0; o < n; ++o) for (int back = 0; back < 2; ++back) {
        float last = kNone;
        for (int i = 0; i < n; ++i) {
            const int k = back ? n - 1 - i : i;
            float& at = y[pass ? (size_t)k * n + o : (size_t)o * n + k];
            if (at == kNone) at = last; else last = at;
        }
    }
    // the land around: averaged over 60 m to each side, twice
    std::vector<float> around = y, line(n + 1);
    const int r = (std::max)(1, (int)(6000 / g.cell / 2));
    for (int pass = 0; pass < 4; ++pass) for (int o = 0; o < n; ++o) {
        auto At = [&](int i) -> float& { return around[pass & 1 ? (size_t)i * n + o : (size_t)o * n + i]; };
        double sum = 0;
        std::vector<double> add(n + 1);
        for (int i = 0; i < n; ++i) { add[i] = sum; sum += At(i); }
        add[n] = sum;
        for (int i = 0; i < n; ++i) { const int a = (std::max)(0, i - r), b = (std::min)(n, i + r + 1); line[i] = (float)((add[b] - add[a]) / (b - a)); }
        for (int i = 0; i < n; ++i) At(i) = line[i];
    }
    g.data.resize((size_t)n * n * 2);
    for (size_t i = 0; i < y.size(); ++i) { g.data[i * 2] = y[i]; g.data[i * 2 + 1] = around[i] - y[i]; }
    return g;
}

namespace {
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
ComPtr<ID3D12PipelineState> g_light, g_sum, g_draw;
ComPtr<ID3D12Resource> g_grid[2], g_total, g_map, g_mapUp;
AirGround g_ground;
bool g_bad = false, g_known = false, g_mapNew = false;
uint32_t g_now = 0;

void Barrier(ID3D12GraphicsCommandList* cl, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER t = {};
    t.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    cl->ResourceBarrier(1, &t);
}
bool Setup() {
    if (g_draw) return true;
    if (g_bad || !RtRoot()) return false;
    g_bad = true;
    D3D12_COMPUTE_PIPELINE_STATE_DESC c = {RtRoot(), {g_airCS, sizeof(g_airCS)}};
    if (FAILED(Device()->CreateComputePipelineState(&c, IID_PPV_ARGS(&g_light)))) { RLog("air: shader refused"); return false; }
    c.CS = {g_airSumCS, sizeof(g_airSumCS)};
    if (FAILED(Device()->CreateComputePipelineState(&c, IID_PPV_ARGS(&g_sum)))) { RLog("air: shader refused"); return false; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {};
    d.pRootSignature = RtRoot();
    d.VS = {g_rtScreenVS, sizeof(g_rtScreenVS)}; d.PS = {g_airPS, sizeof(g_airPS)};
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1; d.RTVFormats[0] = kFormat; d.SampleDesc.Count = 1;
    d.BlendState.RenderTarget[0] = {TRUE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_OP_ADD, D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP,
                                    D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE};
    if (FAILED(Device()->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&g_draw)))) { RLog("air: draw shader refused"); return false; }
    g_bad = false;
    return true;
}
void MapViews() {                       // without a map: reads give 0
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    v.Texture2D.MipLevels = 1;
    for (uint32_t t : {0u, kDenoisedTable, kAirTable, kAirTable + 1}) Device()->CreateShaderResourceView(g_map.Get(), &v, RtPassSrv(t, 11));
}
bool MapUpload(ID3D12GraphicsCommandList* cl) {
    if (!g_mapNew) return g_map != nullptr;
    g_mapNew = false;
    g_map.Reset(); g_mapUp.Reset();
    const uint32_t w = g_ground.w ? g_ground.w : 1, h = g_ground.h ? g_ground.h : 1, pitch = (w * 16 + 255) & ~255u;
    const D3D12_HEAP_PROPERTIES def = {D3D12_HEAP_TYPE_DEFAULT}, up = {D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC t = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
    const D3D12_RESOURCE_DESC b = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, (UINT64)pitch * h, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    uint8_t* p = nullptr;
    if (FAILED(Device()->CreateCommittedResource(&def, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_map))) ||
        FAILED(Device()->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_mapUp))) ||
        FAILED(g_mapUp->Map(0, nullptr, (void**)&p))) { RLog("air: no memory for the ground"); g_map.Reset(); return false; }
    memset(p, 0, (size_t)pitch * h);
    for (uint32_t y = 0; y < g_ground.h; ++y) for (uint32_t x = 0; x < w; ++x) {
        const size_t i = (size_t)y * w + x;
        const float of[4] = {g_ground.data[i * 2], g_ground.data[i * 2 + 1], (float)g_ground.nature[i], 0};
        memcpy(p + (size_t)y * pitch + x * 16, of, 16);
    }
    g_mapUp->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION from = {g_mapUp.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, to = {g_map.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    from.PlacedFootprint.Footprint = {DXGI_FORMAT_R32G32B32A32_FLOAT, w, h, 1, pitch};
    cl->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Barrier(cl, g_map.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kRead);
    MapViews();
    return true;
}
float Smooth(float a, float b, float x) { const float t = fminf(fmaxf((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t); }
}  // namespace

bool AirTargets(ID3D12Resource* depth, ID3D12Resource* waterZ) {
    if (!Setup()) return false;
    if (!g_total) {
        const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE3D, 0, kAirW, kAirH, kAirD, 1, kFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        for (ComPtr<ID3D12Resource>* r : {std::addressof(g_grid[0]), std::addressof(g_grid[1]), std::addressof(g_total)})
            if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, kRead, nullptr, IID_PPV_ARGS(r->ReleaseAndGetAddressOf())))) { RLog("air: no memory"); g_total.Reset(); return false; }
        g_known = false;
    }
    for (uint32_t i = 0; i < 2; ++i) {                 // table i writes grid i
        const uint32_t t = kAirTable + i;
        Device()->CreateShaderResourceView(depth, nullptr, RtPassSrv(t, 0));
        for (uint32_t k = 1; k < 4; ++k) Device()->CreateShaderResourceView(depth, nullptr, RtPassSrv(t, k));   // not read: something that exists
        Device()->CreateShaderResourceView(depth, nullptr, RtPassSrv(t, 7));
        Device()->CreateShaderResourceView(g_grid[1 - i].Get(), nullptr, RtPassSrv(t, 8));
        Device()->CreateShaderResourceView(g_grid[i].Get(), nullptr, RtPassSrv(t, 9));
        Device()->CreateShaderResourceView(g_total.Get(), nullptr, RtPassSrv(t, 10));
        Device()->CreateShaderResourceView(waterZ, nullptr, RtPassSrv(t, 12));
        Device()->CreateUnorderedAccessView(g_grid[i].Get(), nullptr, nullptr, RtPassUav(t, 4));
        Device()->CreateUnorderedAccessView(g_total.Get(), nullptr, nullptr, RtPassUav(t, 5));
        ProbesShare(t);
    }
    MapViews();
    return true;
}
void AirReset() {
    g_light.Reset(); g_sum.Reset(); g_draw.Reset(); g_total.Reset(); g_map.Reset(); g_mapUp.Reset();
    for (auto& g : g_grid) g.Reset();
    g_mapNew = !g_ground.data.empty();
    g_bad = g_known = false;
}
void AirNewLevel(AirGround&& ground) { g_ground = std::move(ground); g_mapNew = true; g_known = false; }
constexpr float kGold = 0.75f;
bool AirUnderWater(const SkyState& s) { return !s.on && (s.sunDir[0] || s.sunDir[1] || s.sunDir[2]); }
uint32_t AirWarm(uint32_t color, float air, float rain) {
    const float gold[3] = {1.26f, 0.97f, 0.62f}, k = kGold * fminf(air, 1) * (1 - 0.7f * rain);   // brightness 1
    float c[3] = {(float)(color >> 16 & 255), (float)(color >> 8 & 255), (float)(color & 255)};
    const float lum = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2];
    uint32_t r = color & 0xFF000000u;
    for (int i = 0; i < 3; ++i) r |= (uint32_t)fminf(c[i] + (lum * gold[i] - c[i]) * k + 0.5f, 255) << (16 - 8 * i);
    return r;
}
void AirForget() { g_known = false; }

void AirGroundBind(ID3D12GraphicsCommandList* cl, RtConstants* c) {
    if (!g_total || !MapUpload(cl) || !g_ground.w) return;
    c->airMap[0] = g_ground.at[0]; c->airMap[1] = g_ground.at[1];
    c->airMap[2] = 1 / (g_ground.cell * g_ground.w);
}
bool AirLight(ID3D12GraphicsCommandList* cl, RtConstants* c, const AirFrame& f, PutConstants constants) {
    const FramePacket& p = *f.p;
    const float amount = fminf(p.air, 4);
    if (!g_total || !(p.air > 0) || AirUnderWater(p.sky)) { g_known = false; return false; }
    const float up = p.sky.sunDir[1], day = Smooth(0.10f, 0.60f, up);
    // mornings and evenings are misty, nights less so, noon is nearly clear; rain hangs in the air
    c->airHaze = amount * (0.0022f + 0.0020f * Smooth(-0.2f, 0.05f, up) * (1 - day) + 0.0015f * p.sky.rain);
    c->airMist = c->airMap[2] > 0 && p.sky.on ? amount * (0.022f + 0.018f * Smooth(-0.25f, 0.0f, up) - 0.028f * day + 0.004f * p.sky.rain) : 0;
    c->airGold = kGold * (1 - 0.7f * p.sky.rain);
    c->airTime = (float)fmod(f.time, 36000);
    memcpy(c->airBack, f.prevViewProj, sizeof(c->airBack));
    c->airWater = f.water ? 1.0f : 0.0f;
    c->historyOn = g_known && f.follows ? 1.0f : 0.0f;
    constants(cl, *c);
    g_now ^= 1;
    cl->SetComputeRootDescriptorTable(5, RtPassTable(kAirTable + g_now));
    cl->SetPipelineState(g_light.Get());
    Barrier(cl, g_grid[g_now].Get(), kRead, kWrite);
    cl->Dispatch((kAirW + 3) / 4, (kAirH + 3) / 4, (kAirD + 3) / 4);
    Barrier(cl, g_grid[g_now].Get(), kWrite, kRead);
    cl->SetPipelineState(g_sum.Get());
    Barrier(cl, g_total.Get(), kRead, kWrite);
    cl->Dispatch((kAirW + 7) / 8, (kAirH + 7) / 8, 1);
    Barrier(cl, g_total.Get(), kWrite, kRead);
    return g_known = true;
}
void AirDraw(ID3D12GraphicsCommandList* cl, D3D12_GPU_VIRTUAL_ADDRESS constants, D3D12_CPU_DESCRIPTOR_HANDLE scene) {
    ID3D12DescriptorHeap* heap = RtHeap();
    cl->SetDescriptorHeaps(1, &heap);
    cl->SetGraphicsRootSignature(RtRoot());
    cl->SetGraphicsRootConstantBufferView(0, constants);
    cl->SetGraphicsRootDescriptorTable(5, RtPassTable(kAirTable + g_now));
    cl->SetPipelineState(g_draw.Get());
    cl->OMSetRenderTargets(1, &scene, FALSE, nullptr);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
}
}  // namespace g2r
