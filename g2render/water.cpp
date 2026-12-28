#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <wrl/client.h>
#include "device.h"
#include "log.h"
#include "motion.h"
#include "water.h"
#include "water_vs.h"
#include "water_hs.h"
#include "water_ds.h"
#include "water_ps.h"
#include "spray_vs.h"
#include "spray_ps.h"
#include "water_r_vs.h"
#include "water_r_hs.h"
#include "water_r_ds.h"
#include "water_r_ps.h"
#include "spray_r_vs.h"
#include "spray_r_ps.h"
#include "falls.h"
#include "fall_vs.h"
#include "fall_ps.h"
#include "fall_r_vs.h"
#include "fall_r_ps.h"
#include "mist_vs.h"
#include "mist_ps.h"
#include "mist_r_vs.h"
#include "mist_r_ps.h"
#include "under_vs.h"
#include "under_ps.h"
#include "under_r_vs.h"
#include "under_r_ps.h"
#include "rt_light.h"
#include "rt_scene.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
namespace {
constexpr UINT kFrames = 3, kDropsPerBurst = 40, kConstantBytes = 512;
struct Vertex { float pos[3]; float uv[2]; uint32_t color; float flow[2]; };
struct FrameConstants {   // water.hlsl, cbuffer Water
    float viewProj[16], viewZ[4], cam[3], time, fogColor[4], fogRange[2], depthToZ[2], sunDir[3], rain, moonDir[3], skyOn, screen[4], clearness, pad[3];
};
static_assert(sizeof(FrameConstants) <= kConstantBytes, "constant buffer slot too small");
struct BodyConstants { float amp, slope, foamy, density; };
struct FallConstants { uint32_t kind; float pad[3]; };
constexpr uint32_t kPuffsPerBase = 18;              // as in water.hlsl
struct SprayConstants { float right[3], pad0, up[3], pad1, light[3], pad2; };
struct UnderConstants { float x[3], level, y[3], pad0, z[3], pad1, light[3], pad2, hue[3], pad3; };
DXGI_FORMAT g_format = DXGI_FORMAT_UNKNOWN;
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_pso, g_sprayPso;
ComPtr<ID3D12RootSignature> g_rayRoot;                  // with rt_draw.hlsli's parameters
ComPtr<ID3D12PipelineState> g_rayPso, g_raySprayPso, g_underPso, g_rayUnderPso;
ComPtr<ID3D12PipelineState> g_fallPso, g_rayFallPso, g_mistPso, g_rayMistPso;
ComPtr<ID3D12DescriptorHeap> g_copyRtv;
ComPtr<ID3D12Resource> g_fallBuf;            // vertices, indices, then the bases
UINT64 g_fallBasesAt = 0;
D3D12_VERTEX_BUFFER_VIEW g_fallVbv = {};
D3D12_INDEX_BUFFER_VIEW g_fallIbv = {};
std::vector<FallPart> g_fallParts;
std::vector<FallBase> g_fallBases;
FallPart g_mistBox;                                      // all that the mist can reach
ComPtr<ID3D12Resource> g_copy, g_buf, g_frameBuf;   // g_buf: vertices, then indices
uint8_t* g_frameCpu = nullptr;
D3D12_VERTEX_BUFFER_VIEW g_vbv = {};
D3D12_INDEX_BUFFER_VIEW g_ibv = {};
std::vector<WaterBody> g_bodies;
std::vector<WaterVertex> g_corners;        // and what WaterAbove needs of them
std::vector<uint32_t> g_order;
std::vector<ShorePoint> g_shore;
constexpr UINT64 kSlotBytes = kConstantBytes + sizeof(SprayBurst) * kMaxBursts;
constexpr UINT64 kSlotStride = (kSlotBytes + 255) & ~255ull;

ComPtr<ID3D12Resource> Upload(UINT64 size) {
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> r;
    Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&r));
    return r;
}
float Hash01(uint32_t h) {
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return ((h ^ (h >> 15)) & 0xFFFFFF) / 16777215.0f;
}
float Clearness(const FramePacket& p) { return p.waterClear > 0 ? std::clamp(p.waterClear, 0.2f, 10.0f) : 1.0f; }
BodyConstants Look(const WaterBody& b) {
    const bool waves = b.waveAmp > 0 && b.kind == WATER_SEA;
    const float amp = std::min(b.waveAmp, 60.0f) * 0.72f;
    if (waves) return {amp, 0.105f, 1.0f, 0.0042f};
    return {0, b.kind == WATER_POND ? 0.026f : 0.045f, b.kind == WATER_POND ? 0.08f : 0.25f, 0.0062f};
}

// 512 x 512, repeating, with mips: see noiseMap in water.hlsl
constexpr UINT kNoise = 512, kNoiseMips = 8;
struct NoiseTexel { int16_t v[4]; };
std::vector<std::vector<NoiseTexel>> MakeNoise() {
    std::vector<float> f(kNoise * kNoise * 4);
    auto rnd = [](int x, int y, int n, uint32_t salt) { return Hash01((uint32_t)((x + n) % n) * 0x8da6b343u ^ (uint32_t)((y + n) % n) * 0xd8163841u ^ salt); };
    for (int y = 0; y < (int)kNoise; ++y)
        for (int x = 0; x < (int)kNoise; ++x) {
            float* o = &f[(y * kNoise + x) * 4];
            const float px = (x + 0.5f) / 8, py = (y + 0.5f) / 8;
            const int ix = (int)px, iy = (int)py;
            const float fx = px - ix, fy = py - iy;
            auto curve = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
            auto rise = [](float t) { return 30 * t * t * (t * (t - 2) + 1); };
            const float a = rnd(ix, iy, 64, 1), b = rnd(ix + 1, iy, 64, 1), c = rnd(ix, iy + 1, 64, 1), d = rnd(ix + 1, iy + 1, 64, 1), k = a - b - c + d;
            o[0] = rise(fx) * (b - a + k * curve(fy)) / 4;
            o[1] = rise(fy) * (c - a + k * curve(fx)) / 4;
            o[2] = (a + (b - a) * curve(fx) + (c - a) * curve(fy) + k * curve(fx) * curve(fy)) * 2 - 1;
            const float qx = (x + 0.5f) / 16, qy = (y + 0.5f) / 16;
            float best = 9;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const int cx = (int)qx + i, cy = (int)qy + j;
                    const float ex = cx + 0.1f + 0.8f * rnd(cx, cy, 32, 7) - qx, ey = cy + 0.1f + 0.8f * rnd(cx, cy, 32, 99) - qy;
                    best = std::min(best, ex * ex + ey * ey);
                }
            o[3] = std::min(sqrtf(best), 1.0f);
        }
    std::vector<std::vector<NoiseTexel>> mips;
    for (UINT n = kNoise, m = 0; m < kNoiseMips; ++m, n /= 2) {
        mips.emplace_back(n * n);
        for (size_t i = 0; i < mips.back().size(); ++i)
            for (int c = 0; c < 4; ++c) mips.back()[i].v[c] = (int16_t)(std::max(-1.0f, std::min(1.0f, f[i * 4 + c])) * 32767);
        std::vector<float> half(n * n);   // (n / 2)^2 * 4
        for (UINT y = 0; y < n / 2; ++y)
            for (UINT x = 0; x < n / 2; ++x)
                for (int c = 0; c < 4; ++c)
                    half[(y * (n / 2) + x) * 4 + c] = (f[(2 * y * n + 2 * x) * 4 + c] + f[(2 * y * n + 2 * x + 1) * 4 + c] + f[((2 * y + 1) * n + 2 * x) * 4 + c] + f[((2 * y + 1) * n + 2 * x + 1) * 4 + c]) / 4;
        f.swap(half);
    }
    return mips;
}
ComPtr<ID3D12Resource> g_noise, g_noiseUpload;
bool g_noiseSent = false;
void SendNoise(ID3D12GraphicsCommandList* cl) {   // with the first frame that needs it
    const D3D12_RESOURCE_DESC d = g_noise->GetDesc();
    for (UINT m = 0; m < kNoiseMips; ++m) {
        D3D12_TEXTURE_COPY_LOCATION to = {g_noise.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, from = {g_noiseUpload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        to.SubresourceIndex = m;
        Device()->GetCopyableFootprints(&d, m, 1, 0, &from.PlacedFootprint, nullptr, nullptr, nullptr);
        UINT64 before = 0;
        if (m) Device()->GetCopyableFootprints(&d, 0, m, 0, nullptr, nullptr, nullptr, &before);
        from.PlacedFootprint.Offset = (before + 511) & ~511ull;
        cl->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    D3D12_RESOURCE_BARRIER b = {};
    b.Transition = {g_noise.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    cl->ResourceBarrier(1, &b);
    g_noiseSent = true;
}
bool NoiseSetup() {
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kNoise, kNoise, 1, kNoiseMips, DXGI_FORMAT_R16G16B16A16_SNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_noise)))) return false;
    UINT64 bytes = 0;
    Device()->GetCopyableFootprints(&d, 0, kNoiseMips, 0, nullptr, nullptr, nullptr, &bytes);
    g_noiseUpload = Upload(bytes + 512);
    uint8_t* cpu = nullptr;
    if (!g_noiseUpload || FAILED(g_noiseUpload->Map(0, nullptr, (void**)&cpu))) return false;
    const auto mips = MakeNoise();
    for (UINT m = 0; m < kNoiseMips; ++m) {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT f;
        UINT64 before = 0;
        Device()->GetCopyableFootprints(&d, m, 1, 0, &f, nullptr, nullptr, nullptr);
        if (m) Device()->GetCopyableFootprints(&d, 0, m, 0, nullptr, nullptr, nullptr, &before);
        const UINT n = kNoise >> m;
        for (UINT y = 0; y < n; ++y) memcpy(cpu + ((before + 511) & ~511ull) + (UINT64)y * f.Footprint.RowPitch, &mips[m][y * n], n * sizeof(NoiseTexel));
    }
    g_noiseUpload->Unmap(0, nullptr);
    g_noiseSent = false;
    return true;
}

// Triangles of one body by 5 m cells: is there water at (x, z)?
struct Footprint {
    static constexpr float kCell = 500;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells;   // -> first index of each triangle
    const WaterVertex* v; const uint32_t* idx;
    static uint64_t Key(int x, int z) { return (uint64_t)(uint32_t)x << 32 | (uint32_t)z; }
    void Add(uint32_t at) {
        float lo[2] = {3e38f, 3e38f}, hi[2] = {-3e38f, -3e38f};
        for (int k = 0; k < 3; ++k)
            for (int a = 0; a < 2; ++a) { const float q = v[idx[at + k]].pos[a * 2]; lo[a] = std::min(lo[a], q); hi[a] = std::max(hi[a], q); }
        if (!(hi[0] - lo[0] < 500000 && hi[1] - lo[1] < 500000)) return;
        for (int z = (int)floorf(lo[1] / kCell); z <= (int)floorf(hi[1] / kCell); ++z)
            for (int x = (int)floorf(lo[0] / kCell); x <= (int)floorf(hi[0] / kCell); ++x) cells[Key(x, z)].push_back(at);
    }
    bool Has(float x, float z) const {
        auto c = cells.find(Key((int)floorf(x / kCell), (int)floorf(z / kCell)));
        if (c == cells.end()) return false;
        for (uint32_t at : c->second) {
            const float *a = v[idx[at]].pos, *b = v[idx[at + 1]].pos, *d = v[idx[at + 2]].pos;
            const float s0 = (b[0] - a[0]) * (z - a[2]) - (b[2] - a[2]) * (x - a[0]);
            const float s1 = (d[0] - b[0]) * (z - b[2]) - (d[2] - b[2]) * (x - b[0]);
            const float s2 = (a[0] - d[0]) * (z - d[2]) - (a[2] - d[2]) * (x - d[0]);
            if ((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)) return true;
        }
        return false;
    }
};

// Where water stands at a slope it runs: each corner gets the way down, smoothed over the triangles around it (cm/s).
void FlowOf(std::vector<Vertex>* v, const std::vector<uint32_t>& idx) {
    struct N { float x, y, z; };
    std::unordered_map<uint64_t, N> at;
    auto key = [](const float* q) {
        auto k = [](float f) { return (uint64_t)((int64_t)floorf(f * 0.5f + 0.5f) & 0x1FFFFF); };
        return k(q[0]) << 42 | k(q[1]) << 21 | k(q[2]);
    };
    for (size_t i = 0; i + 2 < idx.size(); i += 3) {
        const float *a = (*v)[idx[i]].pos, *b = (*v)[idx[i + 1]].pos, *c = (*v)[idx[i + 2]].pos;
        const float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, f[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        N n = {e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]};
        if (n.y < 0) n = {-n.x, -n.y, -n.z};
        for (int k = 0; k < 3; ++k) { N& s = at[key((*v)[idx[i + k]].pos)]; s.x += n.x; s.y += n.y; s.z += n.z; }
    }
    for (Vertex& q : *v) {
        q.flow[0] = q.flow[1] = 0;
        auto i = at.find(key(q.pos));
        if (i == at.end() || !(i->second.y > 0)) continue;
        const float x = i->second.x / i->second.y, z = i->second.z / i->second.y, s = sqrtf(x * x + z * z);
        if (!(s > 0.004f)) continue;
        const float speed = std::min(sqrtf(s) * 380, 260.0f);
        q.flow[0] = x / s * speed; q.flow[1] = z / s * speed;
    }
}
}  // namespace

void FindShore(const WaterVertex* wv, uint32_t, const uint32_t* wi, const WaterBody* bodies, uint32_t bodyCount,
               const WorldVertex* v, uint32_t vCount, const uint32_t* idx, uint32_t idxCount, std::vector<ShorePoint>* out) {
    out->clear();
    for (uint32_t b = 0; b < bodyCount; ++b) {
        const WaterBody& w = bodies[b];
        if (!(w.waveAmp > 0) || w.kind != WATER_SEA) continue;
        Footprint foot;
        foot.v = wv; foot.idx = wi;
        for (uint32_t i = 0; i + 2 < w.indexCount; i += 3) foot.Add(w.firstIndex + i);
        for (uint32_t i = 0; i + 2 < idxCount; i += 3) {
            if (idx[i] >= vCount || idx[i + 1] >= vCount || idx[i + 2] >= vCount) continue;
            const WorldVertex* t[3] = {&v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]]};
            float cut[2][2]; int n = 0;
            for (int k = 0; k < 3 && n < 2; ++k) {
                const float *a = t[k]->pos, *c = t[(k + 1) % 3]->pos;
                const float da = a[1] - w.level, dc = c[1] - w.level;
                if ((da < 0) == (dc < 0)) continue;
                const float s = da / (da - dc);
                cut[n][0] = a[0] + (c[0] - a[0]) * s; cut[n][1] = a[2] + (c[2] - a[2]) * s; ++n;
            }
            if (n < 2) continue;
            const float *a = t[0]->pos, *c = t[1]->pos, *d = t[2]->pos;   // the triangle's own normal, on the side it is drawn from
            float nx = (c[1] - a[1]) * (d[2] - a[2]) - (c[2] - a[2]) * (d[1] - a[1]), ny = (c[2] - a[2]) * (d[0] - a[0]) - (c[0] - a[0]) * (d[2] - a[2]),
                  nz = (c[0] - a[0]) * (d[1] - a[1]) - (c[1] - a[1]) * (d[0] - a[0]);
            if (nx * (t[0]->nrm[0] + t[1]->nrm[0] + t[2]->nrm[0]) + ny * (t[0]->nrm[1] + t[1]->nrm[1] + t[2]->nrm[1]) + nz * (t[0]->nrm[2] + t[1]->nrm[2] + t[2]->nrm[2]) < 0) { nx = -nx; ny = -ny; nz = -nz; }
            const float flat = sqrtf(nx * nx + nz * nz), len = sqrtf(flat * flat + ny * ny);
            if (!(flat > 1e-3f)) continue;
            const float ex = cut[1][0] - cut[0][0], ez = cut[1][1] - cut[0][1], edge = sqrtf(ex * ex + ez * ez);
            if (!(edge < 100000)) continue;
            // a short piece gets a point by chance, so that finely modelled rocks do not get more of them
            const float want = edge / kShoreStep, whole = floorf(want);
            const int points = (int)whole + (Hash01(i * 2654435761u + 7) < want - whole ? 1 : 0);
            for (int k = 0; k < points; ++k) {
                const float s = (k + 0.5f) / points;
                ShorePoint p = {{cut[0][0] + ex * s, w.level, cut[0][1] + ez * s}, {nx / flat, nz / flat}, flat / len, Hash01(i * 2654435761u + 977 * k)};
                if (foot.Has(p.pos[0] + p.dir[0] * 45, p.pos[2] + p.dir[1] * 45)) out->push_back(p);
            }
        }
    }
}

uint32_t ShoreBursts(const std::vector<ShorePoint>& shore, const float cam[3], double time, SprayBurst* out, uint32_t max) {
    uint32_t n = 0;
    for (const ShorePoint& s : shore) {
        const float dx = s.pos[0] - cam[0], dy = s.pos[1] - cam[1], dz = s.pos[2] - cam[2];
        if (dx * dx + dy * dy + dz * dz > kSprayReach * kSprayReach) continue;
        // one wave hits some metres of shore, running along them
        const uint32_t part = (uint32_t)(int)floorf(s.pos[0] / 700) * 0x8da6b343u ^ (uint32_t)(int)floorf(s.pos[2] / 700) * 0xd8163841u;
        const float own = Hash01(part), every = 7 + 10 * own;
        const double turn = (time - 0.35 * s.seed) / every + own * 53;
        const uint32_t round = (uint32_t)turn;
        const float age = (float)((turn - floor(turn)) * every);
        const float luck = Hash01(round * 7919u + part) * (0.8f + 0.2f * s.seed);
        const float power = std::min(std::max((s.steep - 0.4f) / 0.4f, 0.0f), 1.0f) * luck;   // on a beach they only wash up
        if (age > 1.5f || power < 0.33f) continue;
        out[n++] = {{s.pos[0], s.pos[1], s.pos[2]}, age, {s.dir[0], s.dir[1]}, power, Hash01(round * 31u + (uint32_t)(s.seed * 1e6f))};
        if (n == max) break;
    }
    return n;
}

bool WaterSetup(DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE noiseView) {
    g_format = format;
    if (!NoiseSetup()) return false;
    Device()->CreateShaderResourceView(g_noise.Get(), nullptr, noiseView);
    ID3D12Device* dev = Device();
    const D3D12_DESCRIPTOR_RANGE t0 = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0}, t1[2] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 6, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 1, 0, 1}};
    D3D12_ROOT_PARAMETER rp[7 + kRtDrawParams] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[1].Constants = {1, 0, sizeof(UnderConstants) / 4};
    rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rp[2].Descriptor.ShaderRegister = 2;
    rp[3].ParameterType = rp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[3].DescriptorTable = {1, &t0};
    rp[4].DescriptorTable = {2, t1};
    rp[3].ShaderVisibility = rp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rp[5].ParameterType = rp[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[5].Descriptor.ShaderRegister = 4;
    rp[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rp[6].Descriptor.ShaderRegister = 5;
    rp[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_STATIC_SAMPLER_DESC s[3] = {};
    s[2] = RtDrawSampler();
    for (int i = 0; i < 2; ++i) {
        s[i].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s[i].AddressU = s[i].AddressV = s[i].AddressW = i ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        s[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        s[i].MaxLOD = D3D12_FLOAT32_MAX;
        s[i].ShaderRegister = i;
        s[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    auto root = [&](UINT params, UINT samplers, ComPtr<ID3D12RootSignature>* out) {
        const D3D12_ROOT_SIGNATURE_DESC rs = {params, rp, samplers, s, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> blob, err;
        return SUCCEEDED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) &&
               SUCCEEDED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
    };
    if (!root(7, 2, &g_root)) return false;
    bool rays = RtAvailable();
    if (rays) { RtDrawParams(rp + 7); if (!root(7 + kRtDrawParams, 3, &g_rayRoot)) { RtRefuse("no root signature for water"); rays = false; } }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = g_root.Get();
    q.VS = {g_waterVS, sizeof(g_waterVS)};
    q.HS = {g_waterHS, sizeof(g_waterHS)};
    q.DS = {g_waterDS, sizeof(g_waterDS)};
    q.PS = {g_waterPS, sizeof(g_waterPS)};
    const D3D12_INPUT_ELEMENT_DESC il[4] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"FLOW", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    q.InputLayout = {il, 4};
    D3D12_RENDER_TARGET_BLEND_DESC& b = q.BlendState.RenderTarget[0];
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;   // alpha 1: a pixel of g2render's, also where nothing solid is behind
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;   // as the level: it has the underside as polygons of its own, in the same plane
    q.RasterizerState.DepthClipEnable = TRUE;
    q.DepthStencilState.DepthEnable = TRUE;
    q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;   // a wave hides the one behind it
    q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
    q.NumRenderTargets = 2;   // both blended alike
    q.RTVFormats[0] = format;
    q.RTVFormats[1] = kReactiveFormat;
    q.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    q.SampleDesc.Count = 1;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_pso)))) return false;
    if (rays) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC g = q;
        g.pRootSignature = g_rayRoot.Get();
        g.VS = {g_waterRVS, sizeof(g_waterRVS)}; g.HS = {g_waterRHS, sizeof(g_waterRHS)};
        g.DS = {g_waterRDS, sizeof(g_waterRDS)}; g.PS = {g_waterRPS, sizeof(g_waterRPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&g, IID_PPV_ARGS(&g_rayPso)))) { RtRefuse("water shaders refused"); rays = false; }
    }
    q.InputLayout = {};
    q.HS = q.DS = {};
    q.VS = {g_sprayVS, sizeof(g_sprayVS)};
    q.PS = {g_sprayPS, sizeof(g_sprayPS)};
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_SRC_ALPHA; b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ZERO; b.DestBlendAlpha = D3D12_BLEND_ONE; b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_sprayPso)))) return false;
    if (rays) {
        q.pRootSignature = g_rayRoot.Get();
        q.VS = {g_sprayRVS, sizeof(g_sprayRVS)}; q.PS = {g_sprayRPS, sizeof(g_sprayRPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_raySprayPso)))) RtRefuse("spray shaders refused");
    }
    const D3D12_INPUT_ELEMENT_DESC fl[5] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    static_assert(sizeof(FallVertex) == 44, "the layout above");
    q.pRootSignature = g_root.Get();
    q.InputLayout = {fl, 5};
    q.VS = {g_fallVS, sizeof(g_fallVS)};
    q.PS = {g_fallPS, sizeof(g_fallPS)};
    q.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
    b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;   // g2render's pixel, also where nothing solid is behind
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_fallPso)))) return false;
    if (rays) {
        q.pRootSignature = g_rayRoot.Get();
        q.VS = {g_fallRVS, sizeof(g_fallRVS)}; q.PS = {g_fallRPS, sizeof(g_fallRPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_rayFallPso)))) RtRefuse("waterfall shaders refused");
    }
    q.InputLayout = {};
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.pRootSignature = g_root.Get();
    q.VS = {g_mistVS, sizeof(g_mistVS)};
    q.PS = {g_mistPS, sizeof(g_mistPS)};
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_mistPso)))) return false;
    if (rays) {
        q.pRootSignature = g_rayRoot.Get();
        q.VS = {g_mistRVS, sizeof(g_mistRVS)}; q.PS = {g_mistRPS, sizeof(g_mistRPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_rayMistPso)))) RtRefuse("mist shaders refused");
    }
    q.pRootSignature = g_root.Get();
    q.VS = {g_underVS, sizeof(g_underVS)};
    q.PS = {g_underPS, sizeof(g_underPS)};
    b.BlendEnable = FALSE;
    q.DepthStencilState.DepthEnable = FALSE;
    q.NumRenderTargets = 1;
    q.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
    q.DSVFormat = DXGI_FORMAT_UNKNOWN;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_underPso)))) return false;
    if (rays) {
        q.pRootSignature = g_rayRoot.Get();
        q.VS = {g_underRVS, sizeof(g_underRVS)}; q.PS = {g_underRPS, sizeof(g_underRPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_rayUnderPso)))) RtRefuse("under water shaders refused");
    }
    g_frameBuf = Upload(kSlotStride * kFrames);
    return g_frameBuf && SUCCEEDED(g_frameBuf->Map(0, nullptr, (void**)&g_frameCpu));
}

bool WaterTargets(uint32_t w, uint32_t h, D3D12_CPU_DESCRIPTOR_HANDLE copyView) {
    g_copy.Reset();
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, g_format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g_copy)))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    if (!g_copyRtv && FAILED(Device()->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_copyRtv)))) return false;
    Device()->CreateRenderTargetView(g_copy.Get(), nullptr, g_copyRtv->GetCPUDescriptorHandleForHeapStart());
    Device()->CreateShaderResourceView(g_copy.Get(), nullptr, copyView);
    return true;
}

bool WaterHasFalls() { return !g_fallParts.empty() || !g_fallBases.empty(); }
static void LoadFalls(const std::vector<WaterVertex>& wv, const std::vector<uint32_t>& wi, const std::vector<WaterBody>& bodies, uint32_t seq) {
    FallMesh m;
    const ULONGLONG t0 = GetTickCount64();
    BuildFalls(wv.data(), wi.data(), bodies.data(), (uint32_t)bodies.size(), &m);
    if (m.idx.empty() && m.bases.empty()) return;
    const UINT64 vb = m.v.size() * sizeof(FallVertex), ib = m.idx.size() * 4, bb = m.bases.size() * sizeof(FallBase);
    static_assert(sizeof(FallBase) == 32, "as in water.hlsl");
    g_fallBasesAt = (vb + ib + 255) & ~255ull;
    g_fallBuf = Upload(g_fallBasesAt + bb + 4);
    uint8_t* cpu = nullptr;
    if (!g_fallBuf || FAILED(g_fallBuf->Map(0, nullptr, (void**)&cpu))) { RLog("world %u: no buffer for the waterfalls", seq); g_fallBuf.Reset(); return; }
    memcpy(cpu, m.v.data(), (size_t)vb);
    memcpy(cpu + vb, m.idx.data(), (size_t)ib);
    if (bb) memcpy(cpu + g_fallBasesAt, m.bases.data(), (size_t)bb);
    g_fallBuf->Unmap(0, nullptr);
    g_fallVbv = {g_fallBuf->GetGPUVirtualAddress(), (UINT)vb, sizeof(FallVertex)};
    g_fallIbv = {g_fallBuf->GetGPUVirtualAddress() + vb, (UINT)ib, DXGI_FORMAT_R32_UINT};
    g_fallParts.swap(m.parts);
    g_fallBases.swap(m.bases);
    for (int k = 0; k < 3; ++k) { g_mistBox.lo[k] = 3e38f; g_mistBox.hi[k] = -3e38f; }
    for (const FallBase& b : g_fallBases) for (int k = 0; k < 3; ++k) { g_mistBox.lo[k] = std::min(g_mistBox.lo[k], b.pos[k] - 400); g_mistBox.hi[k] = std::max(g_mistBox.hi[k], b.pos[k] + 400); }
    RLog("world %u: waterfalls: %zu parts, %zu triangles, %zu places where mist rises (%llu ms)", seq, g_fallParts.size(), m.idx.size() / 3, g_fallBases.size(), GetTickCount64() - t0);
}

bool WaterLoad(const uint8_t* region, size_t cap) {
    g_bodies.clear();
    g_corners.clear(); g_order.clear();
    g_shore.clear();
    g_buf.Reset(); g_fallBuf.Reset();
    g_vbv = {}; g_ibv = {}; g_fallVbv = {}; g_fallIbv = {};
    g_fallParts.clear(); g_fallBases.clear();
    WorldHeader h;
    memcpy(&h, region, sizeof(h));
    auto fits = [&](uint64_t off, uint64_t count, uint64_t size) { return off <= cap && count <= (cap - off) / size; };
    if (!fits(h.waterVtxOffset, h.waterVtxCount, sizeof(WaterVertex)) || !fits(h.waterIdxOffset, h.waterIdxCount, 4) ||
        !fits(h.waterBodyOffset, h.waterBodyCount, sizeof(WaterBody))) { RLog("world %u: water outside the region", h.worldSeq); return false; }
    if (!h.waterBodyCount || !h.waterVtxCount || !h.waterIdxCount) return true;
    std::vector<WaterVertex> wv(h.waterVtxCount);
    std::vector<uint32_t> wi(h.waterIdxCount);
    std::vector<WaterBody> bodies(h.waterBodyCount);
    memcpy(wv.data(), region + h.waterVtxOffset, wv.size() * sizeof(WaterVertex));
    memcpy(wi.data(), region + h.waterIdxOffset, wi.size() * 4);
    memcpy(bodies.data(), region + h.waterBodyOffset, bodies.size() * sizeof(WaterBody));
    for (uint32_t i : wi) if (i >= h.waterVtxCount) { RLog("world %u: bad water index", h.worldSeq); return false; }
    for (const WaterBody& b : bodies)
        if (b.firstIndex > h.waterIdxCount || b.indexCount > h.waterIdxCount - b.firstIndex) { RLog("world %u: bad water body", h.worldSeq); return false; }
    std::vector<Vertex> v(wv.size());
    for (size_t i = 0; i < v.size(); ++i) { memcpy(v[i].pos, wv[i].pos, 12); memcpy(v[i].uv, wv[i].uv, 8); v[i].color = wv[i].color; }
    std::vector<uint32_t> level;                         // of the surfaces: falls have no flow of their own there
    for (const WaterBody& b : bodies) if (!IsFall(b)) level.insert(level.end(), wi.begin() + b.firstIndex, wi.begin() + b.firstIndex + b.indexCount);
    FlowOf(&v, level);
    const UINT64 vb = v.size() * sizeof(Vertex), ib = wi.size() * 4;
    g_buf = Upload(vb + ib);
    uint8_t* cpu = nullptr;
    if (!g_buf || FAILED(g_buf->Map(0, nullptr, (void**)&cpu))) { RLog("world %u: no buffer for the water", h.worldSeq); g_buf.Reset(); return false; }
    memcpy(cpu, v.data(), (size_t)vb);
    memcpy(cpu + vb, wi.data(), (size_t)ib);
    g_buf->Unmap(0, nullptr);
    g_vbv = {g_buf->GetGPUVirtualAddress(), (UINT)vb, sizeof(Vertex)};
    g_ibv = {g_buf->GetGPUVirtualAddress() + vb, (UINT)ib, DXGI_FORMAT_R32_UINT};
    if (fits(h.vtxOffset, h.vtxCount, sizeof(WorldVertex)) && fits(h.idxOffset, h.idxCount, 4))
        FindShore(wv.data(), h.waterVtxCount, wi.data(), bodies.data(), h.waterBodyCount, (const WorldVertex*)(region + h.vtxOffset), h.vtxCount,
                  (const uint32_t*)(region + h.idxOffset), h.idxCount, &g_shore);
    LoadFalls(wv, wi, bodies, h.worldSeq);
    bodies.erase(std::remove_if(bodies.begin(), bodies.end(), IsFall), bodies.end());   // what follows is of surfaces
    g_bodies.swap(bodies);
    g_corners.swap(wv);
    g_order.swap(wi);
    uint32_t kinds[4] = {}, runs = 0;
    for (const WaterBody& b : g_bodies) ++kinds[b.kind & 3];
    for (const Vertex& q : v) runs += q.flow[0] != 0 || q.flow[1] != 0;
    RLog("world %u: water: %u seas, %u lakes, %u rivers, %u ponds, %u of %u corners run, %u shore points", h.worldSeq, kinds[0], kinds[1], kinds[2], kinds[3],
         runs, h.waterVtxCount, (uint32_t)g_shore.size());
    for (const WaterBody& b : g_bodies)
        RLog("  body kind %u level %.0f, x %.0f..%.0f z %.0f..%.0f, wave %.0f", b.kind, b.level, b.boundsMin[0], b.boundsMax[0], b.boundsMin[2], b.boundsMax[2], b.waveAmp);
    for (size_t n = 0, i = 0; i < v.size() && n < 6; i += 97)   // where to look when testing
        if (fabsf(v[i].flow[0]) + fabsf(v[i].flow[1]) > 60) { RLog("  runs at %.0f %.0f %.0f: %.0f, %.0f cm/s", v[i].pos[0], v[i].pos[1], v[i].pos[2], v[i].flow[0], v[i].flow[1]); ++n; }
    for (size_t n = 0, i = 0; i < g_shore.size() && n < 12; i += 1 + g_shore.size() / 12, ++n)
        RLog("  shore at %.0f %.0f %.0f towards %.2f %.2f, steep %.2f", g_shore[i].pos[0], g_shore[i].pos[1], g_shore[i].pos[2], g_shore[i].dir[0], g_shore[i].dir[1], g_shore[i].steep);
    return true;
}
D3D12_VERTEX_BUFFER_VIEW WaterVertices() { return g_vbv; }
D3D12_INDEX_BUFFER_VIEW WaterIndices() { return g_ibv; }
uint32_t WaterShorePoints() { return (uint32_t)g_shore.size(); }

static void CopyPicture(ID3D12GraphicsCommandList* cl, ID3D12Resource* scene) {
    D3D12_RESOURCE_BARRIER br[2] = {};
    br[0].Transition = {scene, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    br[1].Transition = {g_copy.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    cl->ResourceBarrier(2, br);
    cl->CopyResource(g_copy.Get(), scene);
    for (auto& b : br) std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    cl->ResourceBarrier(2, br);
}
float WaterAbove(const float cam[3]) {
    float best = 1e9f;
    for (const WaterBody& b : g_bodies) {
        if (cam[0] < b.boundsMin[0] || cam[0] > b.boundsMax[0] || cam[2] < b.boundsMin[2] || cam[2] > b.boundsMax[2]) continue;
        for (uint32_t i = b.firstIndex; i + 2 < b.firstIndex + b.indexCount; i += 3) {
            const float *p = g_corners[g_order[i]].pos, *q = g_corners[g_order[i + 1]].pos, *r = g_corners[g_order[i + 2]].pos;
            const float ax = q[0] - p[0], az = q[2] - p[2], bx = r[0] - p[0], bz = r[2] - p[2], x = cam[0] - p[0], z = cam[2] - p[2];
            const float d = ax * bz - bx * az;
            if (fabsf(d) < 1) continue;                         // standing upright: a fall
            const float s = (x * bz - bx * z) / d, t = (ax * z - x * az) / d;
            if (s < -1e-4f || t < -1e-4f || s + t > 1.0001f) continue;
            const float y = p[1] + s * (q[1] - p[1]) + t * (r[1] - p[1]);
            if (y > cam[1] - 30 && y < best) best = y;
        }
    }
    return best < cam[1] + 20000 ? best : cam[1] + 200;
}
void WaterUnder(ID3D12GraphicsCommandList* cl, const FramePacket& p, const WaterFrame& f, D3D12_GPU_DESCRIPTOR_HANDLE surfaceZ, const float hue[3]) {
    CopyPicture(cl, f.sceneRes);
    UnderConstants u = {};
    for (int i = 0; i < 3; ++i) {
        u.x[i] = p.view[i * 4] / p.proj[0]; u.y[i] = p.view[i * 4 + 1] / p.proj[5]; u.z[i] = p.view[i * 4 + 2];
        u.light[i] = f.sprayLight[i]; u.hue[i] = hue[i];
    }
    u.level = WaterAbove(f.cam);
    cl->OMSetRenderTargets(1, &f.scene, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {f.heap};
    cl->SetDescriptorHeaps(1, heaps);
    const bool lit = g_rayUnderPso && RtLit();
    cl->SetGraphicsRootSignature((lit ? g_rayRoot : g_root).Get());
    if (lit) RtBindDraw(cl, 7);
    const UINT64 at = kSlotStride * f.slot;
    cl->SetGraphicsRootConstantBufferView(0, g_frameBuf->GetGPUVirtualAddress() + at);
    cl->SetGraphicsRoot32BitConstants(1, sizeof(u) / 4, &u, 0);
    cl->SetGraphicsRootConstantBufferView(2, f.lightCB);
    cl->SetGraphicsRootDescriptorTable(3, surfaceZ);
    cl->SetGraphicsRootDescriptorTable(4, f.views);
    cl->SetGraphicsRootShaderResourceView(5, f.pointLights);
    cl->SetGraphicsRootShaderResourceView(6, g_frameBuf->GetGPUVirtualAddress() + at + kConstantBytes);
    cl->SetPipelineState((lit ? g_rayUnderPso : g_underPso).Get());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
}
static bool InView(const FallPart& q, const float* m) {
    int out[5] = {};
    for (int c = 0; c < 8; ++c) {
        const float p[3] = {c & 1 ? q.hi[0] + 10 : q.lo[0] - 10, c & 2 ? q.hi[1] + 10 : q.lo[1] - 10, c & 4 ? q.hi[2] + 10 : q.lo[2] - 10};
        float s[4];
        for (int k = 0; k < 4; ++k) s[k] = p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k] + m[12 + k];
        out[0] += s[0] < -s[3]; out[1] += s[0] > s[3]; out[2] += s[1] < -s[3]; out[3] += s[1] > s[3]; out[4] += s[3] < 0;
    }
    for (int k : out) if (k == 8) return false;
    return true;
}
static bool MistSeen(const float* viewProj) { return g_fallBuf && !g_fallBases.empty() && InView(g_mistBox, viewProj); }
static bool FallsSeen(const float* viewProj) {
    if (MistSeen(viewProj)) return true;
    return g_fallBuf && std::any_of(g_fallParts.begin(), g_fallParts.end(), [&](const FallPart& q) { return InView(q, viewProj); });
}
static void DrawFalls(ID3D12GraphicsCommandList* cl, const float* viewProj, bool lit, bool froth, const SprayConstants& view) {
    cl->SetPipelineState((lit && g_rayFallPso ? g_rayFallPso : g_fallPso).Get());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->IASetVertexBuffers(0, 1, &g_fallVbv);
    cl->IASetIndexBuffer(&g_fallIbv);
    for (uint32_t kind : {FALL_FROTH, FALL_SHEET}) {   // the pool's first: the sheet stands before it
        if (kind == FALL_FROTH && !froth) continue;
        const FallConstants c = {kind};
        cl->SetGraphicsRoot32BitConstants(1, sizeof(c) / 4, &c, 0);
        for (const FallPart& q : g_fallParts) if (q.kind == kind && InView(q, viewProj)) cl->DrawIndexedInstanced(q.indexCount, 1, q.firstIndex, 0, 0);
    }
    if (!froth || !MistSeen(viewProj)) return;   // not in the copy: the pool behind it would show it once more
    cl->SetPipelineState((lit && g_rayMistPso ? g_rayMistPso : g_mistPso).Get());
    cl->SetGraphicsRoot32BitConstants(1, sizeof(view) / 4, &view, 0);
    cl->SetGraphicsRootShaderResourceView(6, g_fallBuf->GetGPUVirtualAddress() + g_fallBasesAt);
    cl->DrawInstanced(6, (UINT)g_fallBases.size() * kPuffsPerBase, 0, 0);
}
// Drops thrown up at the foot, all the time; the same places from frame to frame, fewer of them when many are near
static uint32_t FallBursts(const std::vector<FallBase>& bases, const float cam[3], double time, SprayBurst* out, uint32_t max) {
    constexpr float kReach = 4500;
    auto away = [&](const FallBase& b) { const float x = b.pos[0] - cam[0], y = b.pos[1] - cam[1], z = b.pos[2] - cam[2]; return sqrtf(x * x + y * y + z * z); };
    float near1 = 0;
    for (const FallBase& b : bases) near1 += std::max(0.0f, 1 - away(b) / kReach) > 0 ? 1 : 0;
    const float share = near1 > 0 ? std::min(1.0f, max * 0.8f / near1) : 0;
    uint32_t n = 0;
    for (const FallBase& b : bases) {
        if (n == max) break;
        if (away(b) >= kReach || b.seed > share) continue;
        const double turn = time / 1.25 + b.seed * 41;
        const uint32_t round = (uint32_t)turn;
        const float age = (float)((turn - floor(turn)) * 1.25), own = Hash01(round * 7919u + (uint32_t)(b.seed * 1e6f));
        out[n++] = {{b.pos[0] + b.dir[0] * 25, b.pos[1], b.pos[2] + b.dir[1] * 25}, age, {b.dir[0], b.dir[1]}, 0.10f + 0.45f * own, own};
    }
    return n;
}
bool WaterDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const WaterFrame& f) {
    if (!g_copy || !g_buf || (g_bodies.empty() && !WaterHasFalls())) return false;
    if (!g_noiseSent) SendNoise(cl);
    CopyPicture(cl, f.sceneRes);

    FrameConstants k = {};
    memcpy(k.viewProj, f.viewProj, sizeof(k.viewProj));
    memcpy(k.viewZ, f.viewZ, sizeof(k.viewZ));
    memcpy(k.cam, f.cam, sizeof(k.cam));
    k.time = (float)fmod(f.time, 3600);
    memcpy(k.fogColor, f.fogColor, sizeof(k.fogColor));
    k.fogRange[0] = p.fog.start; k.fogRange[1] = p.fog.end;
    k.depthToZ[0] = p.proj[10]; k.depthToZ[1] = p.proj[14];
    memcpy(k.sunDir, p.sky.sunDir, 12); memcpy(k.moonDir, p.sky.moonDir, 12);
    if (!p.sky.on) { k.sunDir[1] = -1; k.moonDir[1] = -1; }
    k.rain = p.sky.snow > 0.5f ? 0 : p.sky.rain;
    k.skyOn = p.sky.on ? 1.0f : 0.0f;
    k.screen[0] = f.vp.TopLeftX; k.screen[1] = f.vp.TopLeftY; k.screen[2] = f.vp.Width; k.screen[3] = f.vp.Height;
    k.clearness = Clearness(p);
    const UINT64 at = kSlotStride * f.slot;
    memcpy(g_frameCpu + at, &k, sizeof(k));
    SprayBurst bursts[kMaxBursts];
    uint32_t n = ShoreBursts(g_shore, f.cam, f.time, bursts, kMaxBursts);
    if (!f.under) n += FallBursts(g_fallBases, f.cam, f.time, bursts + n, kMaxBursts - n);
    memcpy(g_frameCpu + at + kConstantBytes, bursts, n * sizeof(SprayBurst));

    const D3D12_CPU_DESCRIPTOR_HANDLE rtv[2] = {f.scene, f.reactive};
    cl->OMSetRenderTargets(2, rtv, FALSE, &f.dsv);
    ID3D12DescriptorHeap* heaps[] = {f.heap};
    cl->SetDescriptorHeaps(1, heaps);
    const bool lit = g_rayPso && RtLit();
    cl->SetGraphicsRootSignature((lit ? g_rayRoot : g_root).Get());
    if (lit) RtBindDraw(cl, 7);
    cl->SetGraphicsRootConstantBufferView(0, g_frameBuf->GetGPUVirtualAddress() + at);
    cl->SetGraphicsRootConstantBufferView(2, f.lightCB);
    cl->SetGraphicsRootDescriptorTable(4, f.views);
    cl->SetGraphicsRootShaderResourceView(5, f.pointLights);
    cl->SetGraphicsRootShaderResourceView(6, g_frameBuf->GetGPUVirtualAddress() + at + kConstantBytes);
    const bool falls = FallsSeen(f.viewProj);
    SprayConstants s = {};
    for (int i = 0; i < 3; ++i) { s.right[i] = p.view[i * 4]; s.up[i] = p.view[i * 4 + 1]; s.light[i] = f.sprayLight[i]; }
    if (falls) {                                         // first into the copy, so that the pools show them and mirror them
        D3D12_RESOURCE_BARRIER br = {};
        br.Transition = {g_copy.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
        cl->ResourceBarrier(1, &br);
        const D3D12_CPU_DESCRIPTOR_HANDLE into[2] = {g_copyRtv->GetCPUDescriptorHandleForHeapStart(), f.reactive};
        cl->OMSetRenderTargets(2, into, FALSE, &f.dsv);
        DrawFalls(cl, f.viewProj, lit, false, s);
        std::swap(br.Transition.StateBefore, br.Transition.StateAfter);
        cl->ResourceBarrier(1, &br);
        cl->OMSetRenderTargets(2, rtv, FALSE, &f.dsv);
    }
    cl->SetPipelineState((lit ? g_rayPso : g_pso).Get());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
    cl->IASetVertexBuffers(0, 1, &g_vbv);
    cl->IASetIndexBuffer(&g_ibv);
    for (const WaterBody& b : g_bodies) {
        D3D12_GPU_DESCRIPTOR_HANDLE srv;
        f.texture(b.texId, &srv);   // not here yet: white, for a moment
        BodyConstants c = Look(b);
        c.density /= Clearness(p);
        cl->SetGraphicsRoot32BitConstants(1, sizeof(c) / 4, &c, 0);
        cl->SetGraphicsRootDescriptorTable(3, srv);
        cl->DrawIndexedInstanced(b.indexCount, 1, b.firstIndex, 0, 0);
    }
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (falls && !f.under) DrawFalls(cl, f.viewProj, lit, true, s);   // from below they are seen through the surface
    if (n) {
        cl->SetGraphicsRootShaderResourceView(6, g_frameBuf->GetGPUVirtualAddress() + at + kConstantBytes);
        cl->SetPipelineState((lit ? g_raySprayPso : g_sprayPso).Get());
        cl->SetGraphicsRoot32BitConstants(1, sizeof(s) / 4, &s, 0);
        cl->DrawInstanced(6, n * kDropsPerBurst, 0, 0);
    }
    return true;
}

void WaterReset() {
    if (g_frameBuf && g_frameCpu) g_frameBuf->Unmap(0, nullptr);
    g_frameCpu = nullptr;
    g_noise.Reset(); g_noiseUpload.Reset();
    g_root.Reset(); g_pso.Reset(); g_sprayPso.Reset(); g_rayRoot.Reset(); g_rayPso.Reset(); g_raySprayPso.Reset(); g_underPso.Reset(); g_rayUnderPso.Reset(); g_copy.Reset(); g_buf.Reset(); g_frameBuf.Reset();
    g_bodies.clear(); g_shore.clear();
    g_fallPso.Reset(); g_rayFallPso.Reset(); g_mistPso.Reset(); g_rayMistPso.Reset(); g_copyRtv.Reset(); g_fallBuf.Reset();
    g_fallParts.clear(); g_fallBases.clear();
    g_fallVbv = {}; g_fallIbv = {};
    g_vbv = {}; g_ibv = {};
}
}  // namespace g2r
