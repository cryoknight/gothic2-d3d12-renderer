#include <math.h>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include "clutter.h"

namespace g2r {
namespace {
constexpr float kCell = 800.0f;               // cm
struct Tri {
    float p[3][3];
    uint32_t color[3];
    uint32_t id;                              // first index: stable for the world
    float area;                               // m2, horizontal
};
std::vector<Tri> g_tris;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_cells;
std::vector<uint32_t> g_stamp;                // per triangle: the gather that visited it last
uint32_t g_visit = 0, g_seq = 0;

uint64_t CellId(int x, int z) { return ((uint64_t)(uint32_t)x << 32) | (uint32_t)z; }
int CellOf(float a) { return (int)floorf(a / kCell); }
uint64_t Mix(uint64_t h) {
    h += 0x9E3779B97F4A7C15ull;
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
    return h ^ (h >> 31);
}
float Unit(uint64_t h);
// Smooth noise 0..1 over the ground, one hill per `size` cm: taller and shorter patches of grass.
float Patch(float x, float z, float size) {
    x /= size; z /= size;
    const float fx = floorf(x), fz = floorf(z);
    float u = x - fx, v = z - fz;
    u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
    auto at = [&](int i, int k) { return Unit(Mix(CellId((int)fx + i, (int)fz + k) ^ 0x5DEECE66Dull)); };
    return (at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v;
}
float Unit(uint64_t h) { return (float)(h & 0xFFFFFF) / 16777216.0f; }
}  // namespace

void ClutterBuild(const WorldVertex* v, uint32_t vtxCount, const uint32_t* idx, uint32_t idxCount, const WorldGroup* groups,
                  uint32_t groupCount, const WorldMaterial* mats, uint32_t worldSeq) {
    g_tris.clear(); g_cells.clear();
    g_seq = worldSeq;
    for (uint32_t g = 0; g < groupCount; ++g) {
        if (mats[groups[g].matIndex].clutter != 1 || groups[g].lmTexId) continue;
        const uint32_t end = (std::min)(groups[g].firstIndex + groups[g].indexCount, idxCount);
        for (uint32_t i = groups[g].firstIndex; i + 2 < end; i += 3) {
            Tri t;
            float ny = 0;
            bool ok = true;
            for (int k = 0; k < 3 && ok; ++k) {
                if (idx[i + k] >= vtxCount) { ok = false; break; }
                const WorldVertex& w = v[idx[i + k]];
                for (int a = 0; a < 3; ++a) { t.p[k][a] = w.pos[a]; ok = ok && fabsf(w.pos[a]) < 1e7f; }
                t.color[k] = w.color;
                ny += w.nrm[1];
            }
            if (!ok || ny < 2.1f) continue;
            t.area = fabsf((t.p[1][0] - t.p[0][0]) * (t.p[2][2] - t.p[0][2]) - (t.p[1][2] - t.p[0][2]) * (t.p[2][0] - t.p[0][0])) * 0.5f / 1e4f;
            if (t.area < 1e-4f) continue;
            t.id = i;
            const int x0 = CellOf((std::min)({t.p[0][0], t.p[1][0], t.p[2][0]})), x1 = CellOf((std::max)({t.p[0][0], t.p[1][0], t.p[2][0]}));
            const int z0 = CellOf((std::min)({t.p[0][2], t.p[1][2], t.p[2][2]})), z1 = CellOf((std::max)({t.p[0][2], t.p[1][2], t.p[2][2]}));
            if ((int64_t)(x1 - x0 + 1) * (z1 - z0 + 1) > 4096) continue;   // a horizon-sized triangle is no meadow
            for (int x = x0; x <= x1; ++x)
                for (int z = z0; z <= z1; ++z) g_cells[CellId(x, z)].push_back((uint32_t)g_tris.size());
            g_tris.push_back(t);
        }
    }
    g_stamp.assign(g_tris.size(), 0);
    g_visit = 0;
}
uint32_t ClutterWorld() { return g_seq; }
uint32_t ClutterTriangles() { return (uint32_t)g_tris.size(); }

uint32_t ClutterGather(const float cam[3], float radius, float slack, float density, uint32_t protoCount, ClutterInstance* out,
                       uint32_t cap, uint32_t protoStart[5]) {
    for (int k = 0; k < 5; ++k) protoStart[k] = 0;
    if (g_tris.empty() || !(radius > 0) || !(density > 0) || !protoCount || !cap) return 0;
    protoCount = (std::min)(protoCount, 4u);
    ++g_visit;
    radius += slack;
    uint32_t n = 0;
    const float r2 = radius * radius;
    // nearest cells first, so that a full buffer loses the far grass, not the grass at the player's feet
    const int cx = CellOf(cam[0]), cz = CellOf(cam[2]), rings = (int)ceilf(radius / kCell) + 1;
    auto cell = [&](int x, int z) {
        auto it = g_cells.find(CellId(x, z));
        if (it == g_cells.end()) return;
        for (uint32_t ti : it->second) {
            if (g_stamp[ti] == g_visit) continue;
            g_stamp[ti] = g_visit;
            const Tri& t = g_tris[ti];
            const uint64_t th = Mix(t.id);
            const uint32_t count = (uint32_t)(t.area * density + Unit(th));
            // nothing on this triangle is nearer than its bounds: later ranks than that keeps are not looked at
            float near2 = 0;
            for (int k = 0; k < 3; k += 2) {
                const float lo = (std::min)({t.p[0][k], t.p[1][k], t.p[2][k]}), hi = (std::max)({t.p[0][k], t.p[1][k], t.p[2][k]});
                const float d = cam[k] < lo ? lo - cam[k] : cam[k] > hi ? cam[k] - hi : 0.0f;
                near2 += d * d;
            }
            if (near2 > r2) continue;
            const float most = ClutterKeep(sqrtf(near2) - slack), jitter = Unit(th >> 24);
            for (uint32_t i = 0; i < count && n < cap; ++i) {
                const float rank = ((float)i + jitter) / (float)count;
                if (rank >= most) break;
                const uint64_t h = Mix(th ^ ((uint64_t)i << 32)), h2 = Mix(h);
                float a = Unit(h), b = Unit(h >> 24);
                if (a + b > 1) { a = 1 - a; b = 1 - b; }
                const float c = 1 - a - b;
                ClutterInstance o = {};
                for (int k = 0; k < 3; ++k) o.pos[k] = c * t.p[0][k] + a * t.p[1][k] + b * t.p[2][k];
                const float dx = o.pos[0] - cam[0], dz = o.pos[2] - cam[2];
                const float d2 = dx * dx + dz * dz;
                if (d2 > r2 || rank >= ClutterKeep(sqrtf(d2) - slack)) continue;
                o.rank = rank;
                for (int s = 0; s < 32; s += 8)
                    o.color |= (uint32_t)(c * ((t.color[0] >> s) & 255) + a * ((t.color[1] >> s) & 255) + b * ((t.color[2] >> s) & 255) + 0.5f) << s;
                o.yaw = Unit(h2) * 6.2831853f;
                const float patch = 0.65f * Patch(o.pos[0], o.pos[2], 900) + 0.35f * Patch(o.pos[0], o.pos[2], 260);
                o.scale = (0.8f + 0.4f * Unit(h2 >> 24)) * (0.55f + 0.95f * patch);
                o.proto = (uint32_t)((h2 >> 48) % protoCount);
                out[n++] = o;
            }
        }
    };
    cell(cx, cz);
    for (int r = 1; r <= rings && n < cap; ++r)
        for (int d = -r; d <= r; ++d) {
            cell(cx + d, cz - r); cell(cx + d, cz + r);
            if (d != -r && d != r) { cell(cx - r, cz + d); cell(cx + r, cz + d); }
        }
    if (protoCount > 1) std::stable_sort(out, out + n, [](const ClutterInstance& a, const ClutterInstance& b) { return a.proto < b.proto; });
    for (uint32_t i = 0; i < n; ++i) ++protoStart[out[i].proto + 1];
    for (int k = 1; k < 5; ++k) protoStart[k] += protoStart[k - 1];
    return n;
}

uint32_t ClutterVisible(const ClutterInstance* in, const uint32_t start[5], const float v[16], const float proj[16],
                        ClutterInstance* out, uint32_t outStart[5]) {
    const float margin = 200.0f;                  // cm: a widened clump and its sway
    const float px = proj[0], side = margin * sqrtf(px * px + 1);
    uint32_t n = 0;
    outStart[0] = 0;
    for (int k = 0; k < 4; ++k) {
        for (uint32_t i = start[k]; i < start[k + 1]; ++i) {
            const float* p = in[i].pos;
            const float z = p[0] * v[2] + p[1] * v[6] + p[2] * v[10] + v[14];
            if (z < -margin) continue;
            const float x = p[0] * v[0] + p[1] * v[4] + p[2] * v[8] + v[12];
            if (fabsf(x) * px - z > side) continue;
            out[n++] = in[i];
        }
        outStart[k + 1] = n;
    }
    return n;
}
}  // namespace g2r
