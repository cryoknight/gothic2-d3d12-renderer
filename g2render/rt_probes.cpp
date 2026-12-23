#include "rt_probes.h"
#include "rt_scene.h"
#include "device.h"
#include "log.h"
#include <wrl/client.h>
#include <math.h>
#include <string.h>
#include "rt_probe_rays_cs.h"
#include "rt_probe_light_cs.h"
#include "rt_probe_sight_cs.h"

using Microsoft::WRL::ComPtr;

namespace g2r {
namespace {
constexpr int kDim[3] = {24, 12, 24};
constexpr uint32_t kRays = 96, kColumns = 24 * 12, kGrids = 3;
constexpr float kStep[kGrids] = {150, 600, 2400};
constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
ComPtr<ID3D12PipelineState> g_trace, g_fold, g_sight;
ComPtr<ID3D12Resource> g_pic[3];        // rays, light, sight
struct Grid { int first[3]; bool ready; } g_grid[kGrids] = {};
uint32_t g_count = 0;
float g_from[3];                        // where the camera was; farther than a jump of kJump away nothing near is known
constexpr float kJump = 1500;

bool Make(int i, uint32_t w, uint32_t h) {
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                   D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    return SUCCEEDED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, kRead, nullptr, IID_PPV_ARGS(&g_pic[i])));
}
void State(ID3D12GraphicsCommandList* cl, int i, bool write) {
    D3D12_RESOURCE_BARRIER b = {};
    b.Transition = {g_pic[i].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, write ? kRead : D3D12_RESOURCE_STATE_UNORDERED_ACCESS, write ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : kRead};
    cl->ResourceBarrier(1, &b);
}
float Chance(uint32_t n, uint32_t which) {
    uint32_t x = n * 3 + which;
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return (x >> 8) / 16777216.0f;
}
void Update(ID3D12GraphicsCommandList* cl, RtConstants* c, PutConstants constants, uint32_t level) {
    Grid& g = g_grid[level];
    for (int k = 0; k < 3; ++k) c->probeOld[k] = g.first[k];
    c->probeOld[3] = g.ready;
    for (int k = 0; k < 3; ++k) g.first[k] = (int)floorf(c->cam[k] / kStep[level]) - kDim[k] / 2 + 1;
    c->probeLevel = level;
    const float a = Chance(g_count, 0), b = 6.2831853f * Chance(g_count, 1), d = 6.2831853f * Chance(g_count, 2);   // any turn, all alike
    const float q[4] = {sqrtf(1 - a) * sinf(b), sqrtf(1 - a) * cosf(b), sqrtf(a) * sinf(d), sqrtf(a) * cosf(d)};
    memcpy(c->probeTurn, q, sizeof(q));
    ++g_count;
    // While the rays look for bounced light the grid still stands where it was.
    memcpy(c->probeNow[level], c->probeOld, sizeof(c->probeOld));
    int now[4] = {g.first[0], g.first[1], g.first[2], 1};
    memcpy(c->probeNext, now, sizeof(now));
    constants(cl, *c);
    cl->SetPipelineState(g_trace.Get());
    State(cl, 0, true);
    cl->Dispatch(kRays / 8, kDim[0] * kDim[1] * kDim[2] / 8, 1);
    State(cl, 0, false);
    cl->SetPipelineState(g_fold.Get());
    State(cl, 1, true);
    cl->Dispatch(kColumns, kDim[2], 1);
    State(cl, 1, false);
    cl->SetPipelineState(g_sight.Get());
    State(cl, 2, true);
    cl->Dispatch(kColumns, kDim[2], 1);
    State(cl, 2, false);
    memcpy(c->probeNow[level], now, sizeof(now));
    g.ready = true;
}
}  // namespace

bool ProbesTargets() {
    if (!g_sight) {
        auto pso = [](const void* code, size_t n, ComPtr<ID3D12PipelineState>* out) {
            const D3D12_COMPUTE_PIPELINE_STATE_DESC d = {RtRoot(), {code, n}};
            return SUCCEEDED(Device()->CreateComputePipelineState(&d, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
        };
        if (!pso(g_rtProbeRaysCS, sizeof(g_rtProbeRaysCS), &g_trace) || !pso(g_rtProbeLightCS, sizeof(g_rtProbeLightCS), &g_fold) ||
            !pso(g_rtProbeSightCS, sizeof(g_rtProbeSightCS), &g_sight)) { RLog("bounced light: shader refused"); g_sight.Reset(); return false; }
    }
    if (!g_pic[2] && (!Make(0, kRays, kDim[0] * kDim[1] * kDim[2]) || !Make(1, kColumns * 8, kDim[2] * kGrids * 8) || !Make(2, kColumns * 16, kDim[2] * kGrids * 16))) {
        RLog("bounced light: no memory");
        g_pic[2].Reset();
        return false;
    }
    const uint32_t srv[3] = {6, 4, 5};
    for (uint32_t i = 0; i < 3; ++i) {
        Device()->CreateShaderResourceView(g_pic[i].Get(), nullptr, RtPassSrv(0, srv[i]));
        Device()->CreateUnorderedAccessView(g_pic[i].Get(), nullptr, nullptr, RtPassUav(0, 1 + i));
    }
    return true;
}
void ProbesShare(uint32_t table) {
    const uint32_t srv[3] = {6, 4, 5};
    for (uint32_t i = 0; i < 3; ++i) Device()->CreateShaderResourceView(g_pic[i].Get(), nullptr, RtPassSrv(table, srv[i]));
}
void ProbesReset() { g_trace.Reset(); g_fold.Reset(); g_sight.Reset(); for (auto& p : g_pic) p.Reset(); ProbesNewLevel(); }
void ProbesNewLevel() { for (Grid& g : g_grid) g.ready = false; g_count = 0; }

void ProbesUpdate(ID3D12GraphicsCommandList* cl, RtConstants* c, PutConstants constants, uint32_t quality) {
    float moved = 0;
    for (int k = 0; k < 3; ++k) { moved += (c->cam[k] - g_from[k]) * (c->cam[k] - g_from[k]); g_from[k] = c->cam[k]; }
    if (moved > kJump * kJump) ProbesNewLevel();
    for (uint32_t l = 0; l < kGrids; ++l) {
        c->probeStep[l] = kStep[l];
        for (int k = 0; k < 3; ++k) c->probeNow[l][k] = g_grid[l].first[k];
        c->probeNow[l][3] = g_grid[l].ready;
    }
    if (!g_grid[0].ready) { for (uint32_t l = 0; l < kGrids; ++l) Update(cl, c, constants, l); return; }   // a new place: all of them, at first without bounces
    if (quality == RAYS_LOW && (c->frame & 1)) return;
    const uint32_t turn = (quality == RAYS_LOW ? c->frame >> 1 : c->frame) & 3;   // the near grid every other time
    const uint32_t wide = turn == 1 ? 1 : 2;
    if (turn & 1) Update(cl, c, constants, wide);
    if (!(turn & 1) || quality == RAYS_HIGH) Update(cl, c, constants, 0);
}
}  // namespace g2r
