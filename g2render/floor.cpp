#include <math.h>
#include <algorithm>
#include <unordered_map>
#include "floor.h"

namespace g2r {
namespace {
constexpr float kCell = 800.0f, kCrown = 400.0f;      // cm: of the ground, of the map of crowns
//                                   most  full  radius wind
const FloorRule kRules[FLOOR_KINDS] = {{4.0f, 900, 3500, 0},          // leaves, clumps of nine
                                       {0.26f, 2200, 8000, 0.10f},    // ferns
                                       {1.0f, 1200, 4500, 0.06f},     // sprouts
                                       {1.0f, 1500, 6500, 0.16f},     // tall grass
                                       {0.3f, 900, 3000, 0},          // twigs
                                       {0.03f, 4500, 4500, 0}};      // fireflies
struct Tri { float p[3][3]; uint32_t color[3], id, nrm; float area; bool dark; };
std::vector<Tri> g_tris;
std::unordered_map<uint64_t, std::vector<uint32_t>> g_cells;
std::unordered_map<uint64_t, float> g_crowns;         // m2 of leaves over a cell
std::vector<uint32_t> g_stamp;
uint32_t g_visit = 0, g_seq = 0;

uint64_t CellId(int x, int z) { return ((uint64_t)(uint32_t)x << 32) | (uint32_t)z; }
int CellOf(float a, float size) { return (int)floorf(a / size); }
uint64_t Mix(uint64_t h) {
    h += 0x9E3779B97F4A7C15ull;
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
    return h ^ (h >> 31);
}
float Unit(uint64_t h) { return (float)(h & 0xFFFFFF) / 16777216.0f; }
float Smooth(float a, float b, float x) { const float t = (std::min)((std::max)((x - a) / (b - a), 0.0f), 1.0f); return t * t * (3 - 2 * t); }
float Patch(float x, float z, float size, uint64_t seed) {   // smooth noise 0..1
    x /= size; z /= size;
    const float fx = floorf(x), fz = floorf(z), u = Smooth(0, 1, x - fx), v = Smooth(0, 1, z - fz);
    auto at = [&](int i, int k) { return Unit(Mix(CellId((int)fx + i, (int)fz + k) ^ seed)); };
    return (at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v;
}
// Share of the places of a kind that are taken: they stand in groups with free ground between
float Share(uint32_t kind, float x, float z, float wood) {
    switch (kind) {
    case FLOOR_LEAVES: return wood * (0.35f + 0.65f * Smooth(0.25f, 0.7f, Patch(x, z, 500, 11)));
    case FLOOR_FERN: return wood * Smooth(0.5f, 0.85f, 0.7f * Patch(x, z, 1100, 23) + 0.3f * Patch(x, z, 380, 29));
    case FLOOR_SPROUT: return wood * Smooth(0.4f, 0.8f, Patch(x, z, 700, 37));
    case FLOOR_BLADES: return (0.35f + 0.45f * (1 - wood)) * Smooth(0.5f, 0.85f, Patch(x, z, 1500, 53));
    case FLOOR_TWIGS: return wood;
    default: return wood * Smooth(0.3f, 0.7f, Patch(x, z, 2500, 71));
    }
}
float Keep(float full, float dist) { return dist <= 1 ? 1e6f : (full / dist) * (full / dist); }
}  // namespace

const FloorRule& FloorRuleOf(uint32_t kind) { return kRules[kind < FLOOR_KINDS ? kind : 0]; }
uint32_t FloorWorld() { return g_seq; }
uint32_t FloorTriangles() { return (uint32_t)g_tris.size(); }

float FloorWood(float x, float z) {
    const float fx = x / kCrown - 0.5f, fz = z / kCrown - 0.5f, x0 = floorf(fx), z0 = floorf(fz);
    float cover = 0;
    for (int i = 0; i < 4; ++i) {
        auto it = g_crowns.find(CellId((int)x0 + (i & 1), (int)z0 + (i >> 1)));
        if (it != g_crowns.end()) cover += it->second * (i & 1 ? fx - x0 : 1 - fx + x0) * (i >> 1 ? fz - z0 : 1 - fz + z0);
    }
    return Smooth(0.15f, 0.8f, cover);
}

void FloorBuild(const WorldVertex* v, uint32_t nv, const uint32_t* idx, uint32_t ni, const WorldGroup* groups, uint32_t groupCount, const WorldMaterial* mats, uint32_t worldSeq) {
    g_tris.clear(); g_cells.clear(); g_crowns.clear();
    g_seq = worldSeq;
    std::unordered_map<uint64_t, float> raw;
    for (uint32_t g = 0; g < groupCount; ++g) {
        const WorldMaterial& m = mats[groups[g].matIndex];
        const bool crown = m.treePart != WORLD_NO_TREE && m.treePart != WORLD_BARK;
        if (!crown && (!m.clutter || groups[g].lmTexId)) continue;
        const uint32_t end = (std::min)(groups[g].firstIndex + groups[g].indexCount, ni);
        for (uint32_t i = groups[g].firstIndex; i + 2 < end; i += 3) {
            Tri t;
            bool ok = true;
            for (int k = 0; k < 3 && ok; ++k) {
                if (idx[i + k] >= nv) { ok = false; break; }
                const WorldVertex& w = v[idx[i + k]];
                for (int a = 0; a < 3; ++a) { t.p[k][a] = w.pos[a]; ok = ok && fabsf(w.pos[a]) < 1e7f; }
                t.color[k] = w.color;
            }
            if (!ok) continue;
            const float a[3] = {t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2]}, b[3] = {t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2]};
            float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            const float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            t.area = fabsf(n[1]) * 0.5f / 1e4f;
            if (len < 1e-3f) continue;
            if (crown) {   // spread over the cells it reaches, in up to 8 x 8 pieces
                const float reach = (std::max)({fabsf(a[0]), fabsf(a[2]), fabsf(b[0]), fabsf(b[2])});
                const int parts = (std::min)(1 + (int)(reach / kCrown), 8);
                for (int x = 0; x < parts; ++x) for (int z = 0; z < parts; ++z) {
                    float p = (x + 0.5f) / parts, q = (z + 0.5f) / parts;
                    if (p + q > 1) { p = 1 - p; q = 1 - q; }
                    raw[CellId(CellOf(t.p[0][0] + p * a[0] + q * b[0], kCrown), CellOf(t.p[0][2] + p * a[2] + q * b[2], kCrown))] += t.area / (parts * parts);
                }
                continue;
            }
            if (v[idx[i]].nrm[1] + v[idx[i + 1]].nrm[1] + v[idx[i + 2]].nrm[1] < 2.1f || t.area < 1e-4f) continue;
            const float up = n[1] < 0 ? -1 / len : 1 / len;
            t.nrm = 0;
            for (int k = 0; k < 3; ++k) t.nrm |= (uint32_t)((n[k] * up * 0.5f + 0.5f) * 1023 + 0.5f) << (10 * k);
            t.id = i; t.dark = m.clutter == 2;
            const int x0 = CellOf((std::min)({t.p[0][0], t.p[1][0], t.p[2][0]}), kCell), x1 = CellOf((std::max)({t.p[0][0], t.p[1][0], t.p[2][0]}), kCell);
            const int z0 = CellOf((std::min)({t.p[0][2], t.p[1][2], t.p[2][2]}), kCell), z1 = CellOf((std::max)({t.p[0][2], t.p[1][2], t.p[2][2]}), kCell);
            if ((int64_t)(x1 - x0 + 1) * (z1 - z0 + 1) > 4096) continue;
            for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) g_cells[CellId(x, z)].push_back((uint32_t)g_tris.size());
            g_tris.push_back(t);
        }
    }
    for (const auto& c : raw) {   // a crown shades what is beside it too
        const int x = (int)(uint32_t)(c.first >> 32), z = (int)(uint32_t)c.first;
        for (int i = -1; i <= 1; ++i) for (int k = -1; k <= 1; ++k)
            g_crowns[CellId(x + i, z + k)] += c.second / (kCrown * kCrown / 1e4f) * (i ? 0.25f : 0.5f) * (k ? 0.25f : 0.5f);
    }
    g_stamp.assign(g_tris.size(), 0);
    g_visit = 0;
}

uint32_t FloorGather(const float cam[3], float slack, float amount, FloorInstance* out, uint32_t cap, uint32_t start[FLOOR_KINDS + 1]) {
    for (uint32_t k = 0; k <= FLOOR_KINDS; ++k) start[k] = 0;
    if (g_tris.empty() || !(amount > 0) || !cap) return 0;
    amount = (std::min)(amount, 4.0f);
    ++g_visit;
    float most = 0;
    for (const FloorRule& r : kRules) most = (std::max)(most, r.radius);
    most += slack;
    static thread_local std::vector<FloorInstance> kind[FLOOR_KINDS];
    for (auto& k : kind) k.clear();
    uint32_t n = 0;
    const int cx = CellOf(cam[0], kCell), cz = CellOf(cam[2], kCell), rings = (int)ceilf(most / kCell) + 1;
    auto cell = [&](int x, int z) {
        auto it = g_cells.find(CellId(x, z));
        if (it == g_cells.end()) return;
        for (uint32_t ti : it->second) {
            if (g_stamp[ti] == g_visit) continue;
            g_stamp[ti] = g_visit;
            const Tri& t = g_tris[ti];
            float near2 = 0;
            for (int k = 0; k < 3; k += 2) {
                const float lo = (std::min)({t.p[0][k], t.p[1][k], t.p[2][k]}), hi = (std::max)({t.p[0][k], t.p[1][k], t.p[2][k]});
                const float d = cam[k] < lo ? lo - cam[k] : cam[k] > hi ? cam[k] - hi : 0.0f;
                near2 += d * d;
            }
            const float nearest = sqrtf(near2) - slack;
            for (uint32_t k = 0; k < FLOOR_KINDS; ++k) {
                const FloorRule& r = kRules[k];
                if (nearest > r.radius) continue;
                const uint64_t th = Mix(((uint64_t)(k + 1) << 40) ^ t.id);
                const uint32_t count = (uint32_t)(t.area * r.most * amount + Unit(th));
                const float stay = Keep(r.full, nearest), jitter = Unit(th >> 24);
                for (uint32_t i = 0; i < count && n < cap; ++i) {
                    FloorInstance o;
                    o.rank = ((float)i + jitter) / (float)count;
                    if (o.rank >= stay) break;
                    const uint64_t h = Mix(th ^ ((uint64_t)i << 32)), h2 = Mix(h);
                    float a = Unit(h), b = Unit(h >> 24);
                    if (a + b > 1) { a = 1 - a; b = 1 - b; }
                    const float c = 1 - a - b;
                    for (int j = 0; j < 3; ++j) o.pos[j] = c * t.p[0][j] + a * t.p[1][j] + b * t.p[2][j];
                    const float dist = hypotf(o.pos[0] - cam[0], o.pos[2] - cam[2]) - slack;
                    if (dist > r.radius || o.rank >= Keep(r.full, dist)) continue;
                    if (Unit(h2) >= Share(k, o.pos[0], o.pos[2], t.dark ? 1.0f : FloorWood(o.pos[0], o.pos[2]))) continue;
                    const uint64_t h3 = Mix(h2);
                    o.yaw = Unit(h3) * 6.2831853f;
                    o.scale = 0.6f + 0.65f * Unit(h3 >> 24);
                    o.nrm = t.nrm;
                    o.color = 0;
                    for (int s = 0; s < 32; s += 8) o.color |= (uint32_t)(c * ((t.color[0] >> s) & 255) + a * ((t.color[1] >> s) & 255) + b * ((t.color[2] >> s) & 255) + 0.5f) << s;
                    kind[k].push_back(o);
                    ++n;
                }
            }
        }
    };
    cell(cx, cz);   // the nearest first: a full buffer loses the far ones
    for (int r = 1; r <= rings && n < cap; ++r)
        for (int d = -r; d <= r; ++d) {
            cell(cx + d, cz - r); cell(cx + d, cz + r);
            if (d != -r && d != r) { cell(cx - r, cz + d); cell(cx + r, cz + d); }
        }
    for (uint32_t k = 0; k < FLOOR_KINDS; ++k) {
        std::copy(kind[k].begin(), kind[k].end(), out + start[k]);
        start[k + 1] = start[k] + (uint32_t)kind[k].size();
    }
    return n;
}

uint32_t FloorVisible(const FloorInstance* in, const uint32_t start[FLOOR_KINDS + 1], const float v[16], const float proj[16], FloorInstance* out, uint32_t outStart[FLOOR_KINDS + 1]) {
    const float margin = 250, px = proj[0], side = margin * sqrtf(px * px + 1);
    uint32_t n = 0;
    outStart[0] = 0;
    for (uint32_t k = 0; k < FLOOR_KINDS; ++k) {
        for (uint32_t i = start[k]; i < start[k + 1]; ++i) {
            const float* p = in[i].pos;
            const float z = p[0] * v[2] + p[1] * v[6] + p[2] * v[10] + v[14];
            if (z < -margin || fabsf(p[0] * v[0] + p[1] * v[4] + p[2] * v[8] + v[12]) * px - z > side) continue;
            out[n++] = in[i];
        }
        outStart[k + 1] = n;
    }
    return n;
}

namespace {
struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Unit(V3 a) { const float l = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); return l > 1e-6f ? a * (1 / l) : V3{0, 1, 0}; }
struct Maker {
    FloorMesh m;
    uint32_t seed = 7;
    float R(float a, float b) { seed = seed * 1664525u + 1013904223u; return a + (b - a) * (float)(seed >> 8) / 16777216.0f; }
    uint16_t Point(V3 p, V3 n, float along, float leaf) {
        n = Unit(n);
        if (n.y < 0) n = n * -1;
        m.v.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {(std::min)((std::max)(along, 0.0f), 1.0f), leaf}});
        m.height = (std::max)(m.height, p.y);
        return (uint16_t)(m.v.size() - 1);
    }
    void Tri(uint16_t a, uint16_t b, uint16_t c) { m.i.insert(m.i.end(), {a, b, c}); }
    // a leaf from `at` along `dir`, folded along its middle and hanging by `sag` of its length. u0 .. u1: uv.x
    void Leaf(V3 at, V3 dir, float len, float wide, float sag, float fold, float leaf, float u0, float u1, bool simple) {
        dir = Unit(dir);
        const V3 side = Unit(Cross({0, 1, 0}, dir)), up = Unit(Cross(dir, side));
        auto mid = [&](float t) { return at + dir * (len * t) + V3{0, -sag * len * t * t, 0}; };
        const uint16_t a = Point(at, up, u0, leaf), tip = Point(mid(1), up, u1, leaf);
        const float s = simple ? 0.4f : 0.3f;
        const uint16_t l = Point(mid(s) + side * (wide / 2) + up * (fold * wide), up + side * -fold, u0 + (u1 - u0) * s, leaf);
        const uint16_t r = Point(mid(s) - side * (wide / 2) + up * (fold * wide), up + side * fold, u0 + (u1 - u0) * s, leaf);
        if (simple) { Tri(a, l, tip); Tri(a, tip, r); return; }
        const uint16_t c = Point(mid(0.5f), up, (u0 + u1) / 2, leaf);
        const uint16_t l2 = Point(mid(0.7f) + side * (wide * 0.34f) + up * (fold * wide * 0.7f), up + side * -fold, u0 + (u1 - u0) * 0.7f, leaf);
        const uint16_t r2 = Point(mid(0.7f) - side * (wide * 0.34f) + up * (fold * wide * 0.7f), up + side * fold, u0 + (u1 - u0) * 0.7f, leaf);
        Tri(a, l, c); Tri(l, l2, c); Tri(l2, tip, c); Tri(a, c, r); Tri(r, c, r2); Tri(r2, c, tip);
    }
    // a thin strip through points; its width w0 .. w1
    void Strip(const V3* p, int n, V3 side, float w0, float w1, float leaf, float u0, float u1) {
        uint16_t a = 0, b = 0;
        for (int i = 0; i < n; ++i) {
            const float t = (float)i / (n - 1), w = (w0 + (w1 - w0) * t) / 2;
            const V3 along = p[(std::min)(i + 1, n - 1)] - p[(std::max)(i - 1, 0)], nrm = Cross(along, side);
            const uint16_t c = Point(p[i] + side * w, nrm + side * 0.3f, u0 + (u1 - u0) * t, leaf), d = Point(p[i] - side * w, nrm - side * 0.3f, u0 + (u1 - u0) * t, leaf);
            if (i) { Tri(a, c, b); Tri(b, c, d); }
            a = c; b = d;
        }
    }
};
}  // namespace

FloorMesh FloorMeshOf(uint32_t kind) {
    Maker k;
    k.seed = 1234 + kind * 77;
    constexpr float kTurn = 6.2831853f;
    if (kind == FLOOR_LEAVES) {
        for (int i = 0; i < 9; ++i) {
            const float a = k.R(0, kTurn), r = 48 * sqrtf(k.R(0, 1)), d = k.R(0, kTurn);
            k.Leaf({r * cosf(a), k.R(0.5f, 1.6f), r * sinf(a)}, {cosf(d), k.R(-0.02f, 0.2f), sinf(d)}, k.R(6, 11), k.R(3.6f, 6), 0.12f, k.R(0.05f, 0.3f), k.R(0, 1), 0.3f, 1, false);
        }
    } else if (kind == FLOOR_FERN) {   // a ring of fronds that rise and bow, each with two rows of leaflets
        const int fronds = 9, pairs = 13;
        for (int f = 0; f < fronds; ++f) {
            const float a = (f + k.R(-0.3f, 0.3f)) * kTurn / fronds, len = k.R(52, 78), rise = k.R(0.75f, 1.15f), leaf = k.R(0, 1);
            const V3 out = {cosf(a), 0, sinf(a)}, side = {-sinf(a), 0, cosf(a)};
            auto at = [&](float t) { return out * (len * (0.25f * t + 0.75f * t * t * (1.5f - 0.5f * t)) * 0.92f) + V3{0, len * rise * (1.75f * t - 1.25f * t * t), 0}; };
            V3 rib[6];
            for (int i = 0; i < 6; ++i) rib[i] = at(i / 5.0f);
            k.Strip(rib, 6, side, 1.2f, 0.3f, leaf, 0, 1);
            for (int p = 0; p < pairs; ++p) {
                const float t = 0.2f + 0.78f * p / (pairs - 1), size = len * 0.30f * powf(sinf((0.18f + 0.80f * (float)p / (pairs - 1)) * 3.14159f), 0.8f);
                const V3 along = Unit(at((std::min)(t + 0.03f, 1.0f)) - at(t - 0.03f));
                for (int s = -1; s <= 1; s += 2) k.Leaf(at(t), side * (float)s + along * 0.45f, (std::max)(size, 1.5f), len * 0.043f, 0.25f, 0.15f, leaf, t, t, true);
            }
        }
    } else if (kind == FLOOR_SPROUT) {   // a few stems with broad leaves
        for (int st = 0; st < 4; ++st) {
            const float a = k.R(0, kTurn), h = k.R(13, 27), lean = k.R(3, 9), leaf = k.R(0, 1);
            const V3 foot = {k.R(-7, 7), 0, k.R(-7, 7)}, top = foot + V3{lean * cosf(a), h, lean * sinf(a)};
            const V3 stem[3] = {foot, (foot + top) * 0.5f + V3{0, 1.5f, 0}, top};
            k.Strip(stem, 3, {-sinf(a), 0, cosf(a)}, 0.8f, 0.4f, leaf, 0, 0.7f);
            for (int l = 0; l < 6; ++l) {
                const float d = l * 2.4f + a, y = 0.4f + 0.6f * l / 5;
                k.Leaf(foot * (1 - y) + top * y, {cosf(d), 0.35f, sinf(d)}, k.R(8, 13) * (1.15f - 0.35f * y), k.R(4.5f, 6.5f), 0.35f, 0.15f, leaf, y, 1, false);
            }
        }
    } else if (kind == FLOOR_BLADES) {
        for (int b = 0; b < 26; ++b) {
            const float a = k.R(0, kTurn), h = k.R(30, 72), bow = k.R(8, 34), r = 9 * sqrtf(k.R(0, 1)), o = a + k.R(-0.8f, 0.8f);
            const V3 foot = {r * cosf(o), 0, r * sinf(o)}, out = {cosf(a), 0, sinf(a)};
            V3 p[5];
            for (int i = 0; i < 5; ++i) { const float t = i / 4.0f; p[i] = foot + out * (bow * t * t) + V3{0, h * (t - 0.14f * t * t * t), 0}; }
            k.Strip(p, 5, {-out.z, 0, out.x}, k.R(1.0f, 1.7f), 0.12f, k.R(0, 1), 0, 1);
        }
    } else if (kind == FLOOR_TWIGS) {
        for (int t = 0; t < 4; ++t) {
            const float a = k.R(0, kTurn), len = k.R(18, 42), leaf = k.R(0, 1), bend = k.R(-0.35f, 0.35f);
            const V3 dir = {cosf(a), 0, sinf(a)}, side = {-sinf(a), 0, cosf(a)}, at = {k.R(-22, 22), k.R(0.8f, 1.6f), k.R(-22, 22)};
            const V3 p[4] = {at, at + dir * (len * 0.35f) + side * (bend * 5) + V3{0, 0.8f, 0}, at + dir * (len * 0.7f) - side * (bend * 3) + V3{0, 1.2f, 0}, at + dir * len + side * (bend * 9)};
            k.Strip(p, 4, side, 1.7f, 0.5f, leaf, 0.3f, 1);
            const V3 q[2] = {p[1], p[1] + (dir * 0.7f + side * (bend < 0 ? -0.7f : 0.7f)) * (len * 0.35f)};
            k.Strip(q, 2, Unit(Cross({0, 1, 0}, q[1] - q[0])), 1.0f, 0.3f, leaf, 0.4f, 1);
        }
    }
    return k.m;
}
}  // namespace g2r
