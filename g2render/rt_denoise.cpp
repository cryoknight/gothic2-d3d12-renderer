#include "rt_denoise.h"
#include "rt_scene.h"
#include "device.h"
#include "log.h"
#include <wrl/client.h>
#include <string.h>
#include "rt_time_cs.h"
#include "rt_space_cs.h"

using Microsoft::WRL::ComPtr;

namespace g2r {
namespace {
constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr uint32_t kTime = 1, kSpace = 3, kResult = kDenoisedTable;   // pass tables: over time 1, 2; over space 3..6; the picture 7
ComPtr<ID3D12PipelineState> g_time, g_space;
struct Kept { ComPtr<ID3D12Resource> light, moments, place; } g_kept[2];
ComPtr<ID3D12Resource> g_tmp[2];
uint32_t g_cur = 0, g_w = 0, g_h = 0;
bool g_have = false, g_bad = false;
float g_prevViewZ[4] = {};

bool Setup() {
    if (g_space) return true;
    if (g_bad || !RtRoot()) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC a = {RtRoot(), {g_rtTimeCS, sizeof(g_rtTimeCS)}}, b = {RtRoot(), {g_rtSpaceCS, sizeof(g_rtSpaceCS)}};
    g_bad = FAILED(Device()->CreateComputePipelineState(&a, IID_PPV_ARGS(&g_time))) || FAILED(Device()->CreateComputePipelineState(&b, IID_PPV_ARGS(&g_space)));
    if (g_bad) { RLog("ray-traced light: smoothing shader refused"); g_space.Reset(); }
    return !g_bad;
}
void Flip(ID3D12GraphicsCommandList* cl, std::initializer_list<ID3D12Resource*> r, bool write) {
    D3D12_RESOURCE_BARRIER t[4] = {};
    UINT n = 0;
    for (ID3D12Resource* x : r)
        t[n++].Transition = {x, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, write ? kRead : D3D12_RESOURCE_STATE_UNORDERED_ACCESS, write ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : kRead};
    cl->ResourceBarrier(n, t);
}
}  // namespace

bool DenoiseTargets(uint32_t w, uint32_t h, ID3D12Resource* depth, ID3D12Resource* normal, ID3D12Resource* albedo, ID3D12Resource* light, ID3D12Resource* motion) {
    for (Kept& k : g_kept) k = {};
    for (auto& t : g_tmp) t.Reset();
    g_have = false;
    g_w = g_h = 0;
    if (!Setup()) return false;
    auto make = [&](DXGI_FORMAT f, ComPtr<ID3D12Resource>* out) {
        const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, f, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        return SUCCEEDED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, kRead, nullptr, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
    };
    const DXGI_FORMAT four = DXGI_FORMAT_R16G16B16A16_FLOAT;
    bool ok = make(four, &g_tmp[0]) && make(four, &g_tmp[1]);
    for (Kept& k : g_kept) ok = ok && make(four, &k.light) && make(DXGI_FORMAT_R32G32_FLOAT, &k.moments) && make(four, &k.place);
    if (!ok) { RLog("ray-traced light: no memory to smooth it"); for (auto& t : g_tmp) t.Reset(); return false; }
    auto srv = [](uint32_t pass, uint32_t i, ID3D12Resource* r) { Device()->CreateShaderResourceView(r, nullptr, RtPassSrv(pass, i)); };
    auto uav = [](uint32_t pass, uint32_t i, ID3D12Resource* r) { Device()->CreateUnorderedAccessView(r, nullptr, nullptr, RtPassUav(pass, i)); };
    for (uint32_t pass = kTime; pass <= kResult; ++pass) { srv(pass, 0, depth); srv(pass, 1, normal); srv(pass, 2, albedo); }
    for (uint32_t i = 0; i < 2; ++i) {
        const Kept &to = g_kept[i], &from = g_kept[1 - i];
        srv(kTime + i, 3, light); srv(kTime + i, 4, from.light.Get()); srv(kTime + i, 5, from.moments.Get()); srv(kTime + i, 6, from.place.Get()); srv(kTime + i, 7, motion);
        uav(kTime + i, 0, to.light.Get()); uav(kTime + i, 1, to.moments.Get()); uav(kTime + i, 2, to.place.Get()); uav(kTime + i, 3, g_tmp[0].Get());
        for (uint32_t k = 0; k < 2; ++k) {   // i: which place is this frame's
            const uint32_t pass = kSpace + 2 * i + k;
            srv(pass, 3, g_tmp[k].Get()); srv(pass, 6, to.place.Get()); uav(pass, 0, g_tmp[1 - k].Get());
        }
    }
    srv(kResult, 3, g_tmp[0].Get());
    g_w = w; g_h = h;
    return true;
}
void DenoiseReset() {
    for (Kept& k : g_kept) k = {};
    for (auto& t : g_tmp) t.Reset();
    g_time.Reset(); g_space.Reset();
    g_have = g_bad = false;
}
void DenoiseForget() { g_have = false; }
ID3D12Resource* DenoisedLight() { return g_tmp[0].Get(); }

uint32_t Denoise(ID3D12GraphicsCommandList* cl, RtConstants c, const float viewZ[4], bool follows, PutConstants constants) {
    if (!g_tmp[0]) return 0;
    g_cur ^= 1;
    c.historyOn = g_have && follows;
    memcpy(c.prevViewZ, g_prevViewZ, 16);
    memcpy(g_prevViewZ, viewZ, 16);
    g_have = true;
    const Kept& to = g_kept[g_cur];
    constants(cl, c);
    cl->SetPipelineState(g_time.Get());
    cl->SetComputeRootDescriptorTable(5, RtPassTable(kTime + g_cur));
    Flip(cl, {to.light.Get(), to.moments.Get(), to.place.Get(), g_tmp[0].Get()}, true);
    cl->Dispatch((g_w + 7) / 8, (g_h + 7) / 8, 1);
    Flip(cl, {to.light.Get(), to.moments.Get(), to.place.Get(), g_tmp[0].Get()}, false);
    cl->SetPipelineState(g_space.Get());
    for (uint32_t i = 0; i < 4; ++i) {
        c.passStep = (float)(1u << i);
        constants(cl, c);
        cl->SetComputeRootDescriptorTable(5, RtPassTable(kSpace + 2 * g_cur + (i & 1)));
        Flip(cl, {g_tmp[1 - (i & 1)].Get()}, true);
        cl->Dispatch((g_w + 7) / 8, (g_h + 7) / 8, 1);
        Flip(cl, {g_tmp[1 - (i & 1)].Get()}, false);
    }
    return kResult;
}
}  // namespace g2r
