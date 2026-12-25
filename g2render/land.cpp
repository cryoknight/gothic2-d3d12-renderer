#include "land.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <unordered_map>
#include <map>
#include <array>

namespace g2r {
namespace {
struct P3 { float x, y, z; };
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
P3 Cross(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Len(P3 a) { return sqrtf(Dot(a, a)); }
P3 Unit(P3 a) { const float l = Len(a); return l > 1e-9f ? a * (1 / l) : P3{0, 0, 0}; }
P3 Pos(const WorldVertex& v) { return {v.pos[0], v.pos[1], v.pos[2]}; }
struct Key { int32_t x, y, z; bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; } };
struct Hash { size_t operator()(const Key& k) const { uint64_t h = (uint32_t)k.x * 0x9E3779B97F4A7C15ull; h = (h ^ (uint32_t)k.y) * 0xC2B2AE3D27D4EB4Full; h = (h ^ (h >> 31) ^ (uint32_t)k.z) * 0x165667B19E3779F9ull; return (size_t)(h ^ (h >> 29)); } };
struct Edge { uint32_t n = 0, land = 0; uint32_t f[2] = {}; };
}  // namespace

uint32_t LandPack(const float n[3]) {
    uint32_t r = 1u << 30;
    for (int k = 0; k < 3; ++k) r |= (uint32_t)lroundf(((std::min)(1.0f, (std::max)(-1.0f, n[k])) * 0.5f + 0.5f) * 1023) << (10 * k);
    return r;
}

std::vector<LandTri> LandShape(const WorldVertex* v, uint32_t nv, const uint32_t* idx, uint32_t ni, const std::vector<bool>& land, uint32_t* bent) {
    if (bent) *bent = 0;
    const uint32_t tris = ni / 3;
    for (uint32_t i = 0; i < tris * 3; ++i) if (idx[i] >= nv) return {};
    std::unordered_map<Key, uint32_t, Hash> at;
    at.reserve(tris);
    std::vector<uint32_t> id(tris * 3);
    std::vector<P3> face(tris);
    std::vector<P3> up;                                      // per place: the ground's direction there
    std::vector<uint8_t> mixed;                              // something else meets the ground there
    auto natural = [&](uint32_t t) { return t < land.size() && land[t]; };
    std::unordered_map<Key, uint32_t, Hash> once;            // corners -> the first triangle there: many lie twice in one place
    once.reserve(tris);
    std::vector<uint32_t> first(tris);
    std::vector<uint8_t> all(tris, 1);                       // of a first one: all that lie there are natural
    for (uint32_t t = 0; t < tris; ++t) {
        const P3 p[3] = {Pos(v[idx[t * 3]]), Pos(v[idx[t * 3 + 1]]), Pos(v[idx[t * 3 + 2]])};
        face[t] = Unit(Cross(p[1] - p[0], p[2] - p[0]));
        for (int k = 0; k < 3; ++k) {
            const Key key = {(int32_t)lroundf(p[k].x * 8), (int32_t)lroundf(p[k].y * 8), (int32_t)lroundf(p[k].z * 8)};
            const uint32_t i = at.emplace(key, (uint32_t)up.size()).first->second;
            if (i == up.size()) { up.push_back({0, 0, 0}); mixed.push_back(0); }
            id[t * 3 + k] = i;
            if (!natural(t)) mixed[i] = 1;
        }
        int32_t c[3] = {(int32_t)id[t * 3], (int32_t)id[t * 3 + 1], (int32_t)id[t * 3 + 2]};
        std::sort(c, c + 3);
        first[t] = once.emplace(Key{c[0], c[1], c[2]}, t).first->second;
        if (!natural(t)) all[first[t]] = 0;
        if (first[t] != t || !natural(t)) continue;
        for (int k = 0; k < 3; ++k) {
            const float d = Dot(Unit(p[(k + 1) % 3] - p[k]), Unit(p[(k + 2) % 3] - p[k])), w = acosf((std::min)(1.0f, (std::max)(-1.0f, d)));
            P3& n = up[id[t * 3 + k]];
            n = {n.x + face[t].x * w, n.y + face[t].y * w, n.z + face[t].z * w};
        }
    }
    for (P3& n : up) n = Unit(n);
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(tris * 2);
    auto keyOf = [&](uint32_t t, int k) { const uint32_t a = id[t * 3 + k], b = id[t * 3 + (k + 1) % 3]; return (uint64_t)(std::min)(a, b) << 32 | (std::max)(a, b); };
    for (uint32_t t = 0; t < tris; ++t) if (first[t] == t) for (int k = 0; k < 3; ++k) {
        Edge& e = edges[keyOf(t, k)];
        if (e.n < 2) e.f[e.n] = t;
        ++e.n; e.land += all[t];
    }
    std::vector<LandTri> out(tris);
    if (tris) memset(out.data(), 0, out.size() * sizeof(LandTri));
    uint32_t count = 0;
    for (uint32_t t = 0; t < tris; ++t) {
        if (!natural(t)) continue;
        for (int k = 0; k < 3; ++k) {
            const uint32_t i = id[t * 3 + k];
            const P3 own = {v[idx[t * 3 + k]].nrm[0], v[idx[t * 3 + k]].nrm[1], v[idx[t * 3 + k]].nrm[2]};
            const float way = Dot(face[t], face[first[t]]) < 0 ? -1.0f : 1.0f;   // a copy that goes round the other way is seen from the other side
            if (mixed[i] || way * Dot(face[t], up[i]) < 0.35f || Dot(own, own) == 0) continue;   // a sharp point or a fold: as it was
            const P3 n = up[i] * -way;                       // to the side one sees, whatever the game's normal says
            out[t].nrm[k] = LandPack(&n.x);
        }
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = id[t * 3 + k], b = id[t * 3 + (k + 1) % 3];
            const Edge& e = edges[keyOf(t, k)];
            if (a == b || e.n != 2 || e.land != 2) continue;
            const float turn = Dot(face[e.f[0]], face[e.f[1]]);
            if (turn < 0.1f || turn > 0.99999f) continue;
            const P3 along = Pos(v[idx[t * 3 + (k + 1) % 3]]) - Pos(v[idx[t * 3 + k]]);
            const float level = (std::max)(fabsf(face[e.f[0]].y), fabsf(face[e.f[1]].y));   // by the flatter of the two: one walks up to the edge
            const float steep = (std::min)(1.0f, (std::max)(0.0f, (0.75f - level) / 0.25f));
            const float most = (std::min)(kLandFar + (kLandSteep - kLandFar) * steep, Len(along) * 0.12f) / 0.75f;   // a curve goes three quarters as far as its control points
            P3 c[2] = {up[a] * (-Dot(along, up[a]) / 3), up[b] * (Dot(along, up[b]) / 3)};
            for (int s = 0; s < 2; ++s) {                    // the side one sees is the one its corners go round backwards on: not the game's normals, which differ from triangle to triangle
                const float l = Len(c[s]), m = Dot(c[s], up[s ? b : a]) > 0 ? (std::min)(most, kLandSunk) : most;
                if (l > m) c[s] = c[s] * (m / l);
            }
            out[t].near_[k] = (kLandWalked + (kLandSteep - kLandWalked) * steep) / 0.75f;
            memcpy(out[t].c[k * 2], &c[0], 12); memcpy(out[t].c[k * 2 + 1], &c[1], 12);
            count += first[t] == t;
        }
    }
    if (bent) *bent = count / 2;
    return out;
}

void LandSplit(const WorldVertex* v, const uint32_t* idx, uint32_t first, uint32_t count, const std::vector<LandTri>& all, float size, LandCells* out) {
    std::map<std::array<int, 3>, std::vector<uint32_t>> in;
    for (uint32_t t = first / 3; t < (first + count) / 3; ++t) {
        std::array<int, 3> c;
        for (int k = 0; k < 3; ++k) c[k] = (int)floorf((std::min)(1e7f, (std::max)(-1e7f, (v[idx[t * 3]].pos[k] + v[idx[t * 3 + 1]].pos[k] + v[idx[t * 3 + 2]].pos[k]) / 3)) / size);
        in[c].push_back(t);
    }
    auto plain = [&](uint32_t t) {                           // neither bent nor shaded another way
        const LandTri& l = all[t];
        for (int k = 0; k < 18; ++k) if (l.c[k / 3][k % 3] != 0) return false;
        for (int k = 0; k < 3; ++k) {
            if (!l.nrm[k]) continue;
            const float* n = v[idx[t * 3 + k]].nrm;
            float d = 0, a = 0, b = 0;
            for (int i = 0; i < 3; ++i) { const float q = ((l.nrm[k] >> (10 * i)) & 1023) / 1023.0f * 2 - 1; d += q * n[i]; a += q * q; b += n[i] * n[i]; }
            if (d < 0.999f * sqrtf(a * b)) return false;
        }
        return true;
    };
    for (auto& kv : in) {
        LandCell c = {};
        c.firstIndex = (uint32_t)out->idx.size(); c.firstTri = (uint32_t)out->tris.size();
        float lo[3] = {3e38f, 3e38f, 3e38f}, hi[3] = {-3e38f, -3e38f, -3e38f};
        for (int pass = 0; pass < 2; ++pass) for (uint32_t t : kv.second) {
            if (plain(t) != (pass == 1)) continue;
            for (int k = 0; k < 3; ++k) {
                out->idx.push_back(idx[t * 3 + k]);
                for (int i = 0; i < 3; ++i) { lo[i] = (std::min)(lo[i], v[idx[t * 3 + k]].pos[i]); hi[i] = (std::max)(hi[i], v[idx[t * 3 + k]].pos[i]); }
            }
            if (pass == 0) { out->tris.push_back(all[t]); ++c.bent; } else ++c.plain;
        }
        for (int i = 0; i < 3; ++i) c.at[i] = (lo[i] + hi[i]) / 2;
        c.radius = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])) + kLandSteep / 0.75f;
        out->cells.push_back(c);
    }
}
bool LandSeen(const LandCell& c, const float m[16]) {
    for (int s = 0; s < 5; ++s) {                            // left, right, bottom, top, behind: clip = pos * m
        float p[4];
        for (int r = 0; r < 4; ++r) p[r] = s == 4 ? m[r * 4 + 3] : m[r * 4 + 3] + (s & 1 ? -1.0f : 1.0f) * m[r * 4 + s / 2];
        if (p[0] * c.at[0] + p[1] * c.at[1] + p[2] * c.at[2] + p[3] < -c.radius * sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2])) return false;
    }
    return true;
}
}  // namespace g2r
