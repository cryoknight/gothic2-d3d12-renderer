#include "shape.h"
#include <set>
#include <array>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <unordered_map>

namespace g2r {
namespace {
struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Len(V3 a) { return sqrtf(Dot(a, a)); }
V3 Unit(V3 a) { const float l = Len(a); return l > 1e-12f ? a * (1 / l) : V3{0, 0, 0}; }
V3 At(const float* p) { return {p[0], p[1], p[2]}; }

constexpr float kSoft = 0.80f, kSoftIfShaded = 0.42f;   // cos 37: always round; cos 65: round when it is also shaded round
constexpr float kRim = 0.42f, kMost = 0.25f, kThick = 0.3f, kThin = 0.1f, kBevel = 3, kStrip = 3;            // how sharply a rim may turn; how far a point may move, of the edge

// Points at the same place are one; what is different there (texture, shading) does not matter to the shape.
template <size_t N> std::vector<uint32_t> Weld(uint32_t n, const float* first, size_t stride) {
    struct Key { int32_t k[N]; bool operator==(const Key& o) const { return !memcmp(k, o.k, sizeof(k)); } };
    struct Hash { size_t operator()(const Key& a) const { size_t h = 1469598103u; for (int32_t i : a.k) h = (h ^ (uint32_t)i) * 16777619u; return h; } };
    std::unordered_map<Key, uint32_t, Hash> seen;
    std::vector<uint32_t> id(n);
    for (uint32_t i = 0; i < n; ++i) {
        const float* p = (const float*)((const uint8_t*)first + stride * i);
        Key k;
        for (size_t c = 0; c < N; ++c) k.k[c] = (int32_t)floorf(p[c] * 50 + 0.5f);   // 0.02 cm
        id[i] = seen.emplace(k, (uint32_t)seen.size()).first->second;
    }
    return id;
}
struct Edge { uint32_t a, b; int f[2] = {-1, -1}, e[2] = {0, 0}; int n = 0; bool soft = false; };   // f, e: triangle and its edge
struct Edges {
    std::vector<Edge> all;
    std::vector<int> of;               // 3 per triangle; -1: a triangle without area
};
Edges Find(const std::vector<uint32_t>& id, const uint32_t* ix, uint32_t ni) {
    Edges r;
    std::unordered_map<uint64_t, int> seen;
    r.of.assign(ni, -1);
    for (uint32_t t = 0; t + 2 < ni; t += 3) {
        const uint32_t p[3] = {id[ix[t]], id[ix[t + 1]], id[ix[t + 2]]};
        if (p[0] == p[1] || p[1] == p[2] || p[2] == p[0]) continue;
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = p[k], b = p[(k + 1) % 3];
            const uint64_t key = (uint64_t)(std::min)(a, b) << 32 | (std::max)(a, b);
            const auto it = seen.emplace(key, (int)r.all.size());
            if (it.second) { Edge e; e.a = a; e.b = b; r.all.push_back(e); }
            Edge& e = r.all[it.first->second];
            if (e.n < 2) { e.f[e.n] = (int)(t / 3); e.e[e.n] = k; }
            // a second one going the same way is another surface's back, not a neighbour
            e.n += e.n == 1 && e.a == a ? 2 : 1;
            r.of[t + k] = it.first->second;
        }
    }
    return r;
}
}  // namespace

std::vector<ShapeTri> RoundShape(const MeshVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat) {
    const uint32_t tris = ni / 3;
    for (uint32_t i = 0; i < ni; ++i) if (ix[i] >= nv) return {};
    const std::vector<uint32_t> id = Weld<3>(nv, v->pos, sizeof(MeshVertex));
    Edges es = Find(id, ix, ni);
    std::vector<V3> face(tris);
    for (uint32_t t = 0; t < tris; ++t) face[t] = Unit(Cross(At(v[ix[t * 3 + 1]].pos) - At(v[ix[t * 3]].pos), At(v[ix[t * 3 + 2]].pos) - At(v[ix[t * 3]].pos)));
    auto flatTri = [&](int t) { return t >= 0 && (size_t)t < flat.size() && flat[t]; };
    // panels: triangles in one plane. A bevel is much narrower than the panel beside it, and that panel is meant to be flat
    std::vector<int> panel(tris);
    for (uint32_t t = 0; t < tris; ++t) panel[t] = (int)t;
    auto panelOf = [&](int t) { while (panel[t] != t) t = panel[t] = panel[panel[t]]; return t; };
    for (const Edge& e : es.all) if (e.n == 2 && Dot(face[e.f[0]], face[e.f[1]]) > 0.9998f) panel[panelOf(e.f[0])] = panelOf(e.f[1]);
    std::vector<std::vector<uint32_t>> corners(tris);
    for (uint32_t i = 0; i < tris * 3; ++i) corners[panelOf(i / 3)].push_back(ix[i]);
    auto width = [&](const Edge& e, int s) {
        const uint32_t* t = ix + e.f[s] * 3;
        const V3 p = At(v[t[e.e[s]]].pos), across = Cross(face[e.f[s]], Unit(At(v[t[(e.e[s] + 1) % 3]].pos) - p));
        float w = 0;
        for (uint32_t c : corners[panelOf(e.f[s])]) w = (std::max)(w, fabsf(Dot(At(v[c].pos) - p, across)));
        return w;
    };
    bool any = false;
    for (Edge& e : es.all) {
        if (e.n != 2 || flatTri(e.f[0]) || flatTri(e.f[1])) continue;
        const float turn = Dot(face[e.f[0]], face[e.f[1]]);
        bool shaded = true;                                 // the same normals on both sides
        for (int k = 0; k < 2; ++k) {
            const uint32_t p = ix[e.f[0] * 3 + (e.e[0] + k) % 3], q = ix[e.f[1] * 3 + (e.e[1] + 1 - k) % 3];
            shaded = shaded && Dot(Unit(At(v[p].nrm)), Unit(At(v[q].nrm))) > 0.98f;
        }
        e.soft = turn > kSoft || (shaded && turn > kSoftIfShaded);
        if (e.soft && turn < 0.9998f) { 
            const uint32_t* t = ix + e.f[0] * 3;
            const float a = width(e, 0), b = width(e, 1), len = Len(At(v[t[(e.e[0] + 1) % 3]].pos) - At(v[t[e.e[0]]].pos));
            e.soft = a < b * kBevel && b < a * kBevel && (std::min)(a, b) < len * kStrip;   // nor where long strips meet at their ends
        }
        any = any || (e.soft && turn < 0.9998f);
    }
    if (!any) return {};
    // a corner's direction: the triangles reached over soft edges around its point
    std::vector<int> group(ni);
    for (uint32_t i = 0; i < ni; ++i) group[i] = (int)i;
    auto root = [&](int i) { while (group[i] != i) i = group[i] = group[group[i]]; return i; };
    for (const Edge& e : es.all) if (e.soft)
        for (int k = 0; k < 2; ++k) group[root(e.f[0] * 3 + (e.e[0] + k) % 3)] = root(e.f[1] * 3 + (e.e[1] + 1 - k) % 3);
    std::vector<V3> sum(ni, V3{0, 0, 0});
    for (uint32_t i = 0; i < ni; ++i) {
        if (es.of[i] < 0) continue;
        const uint32_t t = i / 3 * 3, k = i - t;
        const V3 p = At(v[ix[i]].pos), a = Unit(At(v[ix[t + (k + 1) % 3]].pos) - p), b = Unit(At(v[ix[t + (k + 2) % 3]].pos) - p);
        V3& s = sum[root((int)i)];
        s = s + face[i / 3] * acosf((std::min)(1.0f, (std::max)(-1.0f, Dot(a, b))));
    }
    // sharp edges and open borders at each point: a rim goes on over it when there are just two
    std::vector<std::vector<int>> sharp(nv);
    for (size_t i = 0; i < es.all.size(); ++i) if (!es.all[i].soft) { sharp[es.all[i].a].push_back((int)i); sharp[es.all[i].b].push_back((int)i); }
    std::vector<V3> place(nv);
    for (uint32_t i = 0; i < nv; ++i) place[id[i]] = At(v[i].pos);
    std::vector<ShapeTri> out(tris);
    memset(out.data(), 0, out.size() * sizeof(ShapeTri));
    for (size_t i = 0; i < es.all.size(); ++i) {
        const Edge& e = es.all[i];
        if (flatTri(e.f[0]) || flatTri(e.f[1]) || e.n > 2) continue;
        const V3 along = place[e.b] - place[e.a];
        const float len = Len(along);
        float most = len * kMost;                           // long thin things bulge by a part of their thickness only
        for (int s = 0; s < 2 && s < e.n; ++s) {
            const uint32_t* t = ix + e.f[s] * 3;
            most = (std::min)(most, Len(Cross(At(v[t[1]].pos) - At(v[t[0]].pos), At(v[t[2]].pos) - At(v[t[0]].pos))) / (std::max)(len, 1e-6f) * kThick);
        }
        V3 move[2];
        for (int k = 0; k < 2; ++k) {
            const uint32_t here = k ? e.b : e.a;
            const V3 to = k ? along * -1 : along;           // from this end to the other
            V3 d = {0, 0, 0};
            if (e.soft) {
                const V3 n = Unit(sum[root(e.f[0] * 3 + (e.e[0] + k) % 3)]);
                d = n * (-Dot(to, n) / 3);
            } else if (sharp[here].size() == 2) {
                const Edge& o = es.all[sharp[here][0] == (int)i ? sharp[here][1] : sharp[here][0]];
                const V3 back = Unit(place[here] - place[o.a == here ? o.b : o.a]), on = Unit(to);
                if (o.n == e.n && Dot(back, on) > kRim) d = Unit(back + on) * (len / 3) - to * (1.0f / 3);
            }
            const float l = Len(d);
            move[k] = l > most ? d * (most / l) : d;
        }
        for (int s = 0; s < 2 && s < e.n; ++s) {            // the second triangle runs along it the other way
            const bool same = id[ix[e.f[s] * 3 + e.e[s]]] == e.a;
            for (int k = 0; k < 2; ++k) memcpy(out[e.f[s]].c[e.e[s] * 2 + k], &move[same ? k : 1 - k], 12);
        }
    }
    return out;
}

void ToFrame(std::vector<ShapeTri>& s, const MeshVertex* v, const uint32_t* ix, float* most) {
    *most = 0;
    for (size_t t = 0; t < s.size(); ++t) {
        const V3 p = At(v[ix[t * 3]].pos), a = At(v[ix[t * 3 + 1]].pos) - p, n0 = Unit(Cross(a, At(v[ix[t * 3 + 2]].pos) - p));
        const float size = Len(a);
        const V3 n = n0 * size, b = size > 1e-6f ? Cross(n, a) * (1 / size) : V3{0, 0, 0};
        const float k = size > 1e-6f ? 1 / (size * size) : 0;
        for (float* c : s[t].c) {
            const V3 d = At(c);
            *most = (std::max)(*most, Len(d));
            c[0] = Dot(d, a) * k; c[1] = Dot(d, b) * k; c[2] = Dot(d, n) * k;
        }
    }
}

template <class V, size_t N, class Same> static std::vector<uint32_t> Soft(const V* v, uint32_t nv, const float* first, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat, Same same) {
    auto thin = [&](const Edge& e, int s) {                 // a string or a blade: bent, it would swell. Seen from one bone
        const float* p[3];
        for (int k = 0; k < 3; ++k) p[k] = (const float*)((const char*)first + ix[e.f[s] * 3 + (e.e[s] + k) % 3] * sizeof(V));
        if (!same.Near(v[ix[e.f[s] * 3]], v[ix[e.f[s] * 3 + 1]]) || !same.Near(v[ix[e.f[s] * 3]], v[ix[e.f[s] * 3 + 2]])) return false;
        const V3 a = At(p[1]) - At(p[0]);
        return Len(Cross(a, At(p[2]) - At(p[0]))) < kThin * Dot(a, a);
    };
    for (uint32_t i = 0; i < ni; ++i) if (ix[i] >= nv) return {};
    const std::vector<uint32_t> id = Weld<N>(nv, first, sizeof(V));
    const Edges es = Find(id, ix, ni);
    std::vector<uint32_t> out(ni / 3, 0);
    bool any = false;
    for (const Edge& e : es.all) {
        if (e.n != 2 || ((size_t)e.f[0] < flat.size() && flat[e.f[0]]) || ((size_t)e.f[1] < flat.size() && flat[e.f[1]])) continue;
        bool ok = !thin(e, 0) && !thin(e, 1);
        for (int k = 0; k < 2; ++k) ok = ok && same(v[ix[e.f[0] * 3 + (e.e[0] + k) % 3]], v[ix[e.f[1] * 3 + (e.e[1] + 1 - k) % 3]]);
        if (!ok) continue;
        out[e.f[0]] |= 1u << e.e[0]; out[e.f[1]] |= 1u << e.e[1];
        any = true;
    }
    return any ? out : std::vector<uint32_t>{};
}
std::vector<uint32_t> SoftEdges(const SkinVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat) {
    struct S {
      bool Near(const SkinVertex& a, const SkinVertex& b) const { return a.node[0] == b.node[0]; }
      bool operator()(const SkinVertex& a, const SkinVertex& b) const {
        // moved by the same bones by as much, and the same direction: then they stay together in every pose
        for (int k = 0; k < 4; ++k) {
            if (a.weight[k] > 0 && !a.localNrm[k][0] && !a.localNrm[k][1] && !a.localNrm[k][2]) return false;   // it has none
            if (fabsf(a.weight[k] - b.weight[k]) > 1e-4f || (a.weight[k] > 0 && a.node[k] != b.node[k])) return false;
            for (int c = 0; c < 3; ++c) if (a.weight[k] > 0 && fabsf(a.localNrm[k][c] - b.localNrm[k][c]) > 0.01f) return false;
        }
        return true;
      }
    };
    return Soft<SkinVertex, 12>(v, nv, v->local[0], ix, ni, flat, S());
}
std::vector<uint32_t> SoftEdges(const MeshVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat) {
    struct S {
      bool Near(const MeshVertex&, const MeshVertex&) const { return true; }
      bool operator()(const MeshVertex& a, const MeshVertex& b) const {
        return fabsf(a.nrm[0] - b.nrm[0]) < 0.01f && fabsf(a.nrm[1] - b.nrm[1]) < 0.01f && fabsf(a.nrm[2] - b.nrm[2]) < 0.01f;
      }
    };
    std::vector<uint32_t> out = Soft<MeshVertex, 3>(v, nv, v->pos, ix, ni, flat, S());
    // Cloth that the game draws once for each side: its edges have four triangles. Each side by itself, told apart by its normals.
    for (uint32_t i = 0; i < ni; ++i) if (ix[i] >= nv) return out;
    const std::vector<uint32_t> id = Weld<3>(nv, v->pos, sizeof(MeshVertex));
    std::map<std::array<uint32_t, 3>, std::vector<uint32_t>> places;
    std::vector<bool> single(ni / 3, true);
    for (uint32_t t = 0; t < ni / 3; ++t) {
        std::array<uint32_t, 3> k = {id[ix[t * 3]], id[ix[t * 3 + 1]], id[ix[t * 3 + 2]]};
        std::sort(k.begin(), k.end());
        places[k].push_back(t);
    }
    bool any = false;
    for (const auto& p : places) if (p.second.size() == 2) { single[p.second[0]] = single[p.second[1]] = false; any = true; }
    if (!any) return out;
    std::set<std::pair<uint32_t, uint32_t>> held;           // where something single joins on
    auto edge = [&](uint32_t t, int e) { return std::minmax({id[ix[t * 3 + e]], id[ix[t * 3 + (e + 1) % 3]]}); };
    for (uint32_t t = 0; t < ni / 3; ++t) if (single[t]) for (int e = 0; e < 3; ++e) held.insert(edge(t, e));
    std::vector<bool> leave = single;
    for (size_t t = 0; t < flat.size() && t < leave.size(); ++t) if (flat[t]) leave[t] = true;
    const std::vector<uint32_t> sides = Soft<MeshVertex, 6>(v, nv, v->pos, ix, ni, leave, S());
    if (sides.empty()) return out;
    out.resize(ni / 3, 0);
    for (uint32_t t = 0; t < ni / 3; ++t) for (int e = 0; e < 3; ++e) if (sides[t] >> e & 1 && !held.count(edge(t, e))) out[t] |= 1u << e;
    return out;
}
// Where a point lies in the space of one of its bones
static const float* In(const SkinVertex& v, uint8_t bone) {
    for (int k = 0; k < 4; ++k) if (v.weight[k] > 0 && v.node[k] == bone) return v.local[k];
    return nullptr;
}
std::vector<SkinTri> RoundSkin(const SkinVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat) {
    for (uint32_t i = 0; i < ni; ++i) if (ix[i] >= nv) return {};
    const std::vector<uint32_t> soft = SoftEdges(v, nv, ix, ni, flat);
    // a point is the same one when it hangs on the same bones in the same way: then all its copies stay together
    std::vector<uint32_t> id(nv);
    {
        std::map<std::vector<int32_t>, uint32_t> seen;
        for (uint32_t i = 0; i < nv; ++i) {
            std::vector<int32_t> k;
            for (int b = 0; b < 4; ++b) if (v[i].weight[b] > 0) {
                k.push_back(v[i].node[b]); k.push_back((int32_t)floorf(v[i].weight[b] * 1000 + 0.5f));
                for (float x : v[i].local[b]) k.push_back((int32_t)floorf(x * 50 + 0.5f));
            }
            id[i] = seen.emplace(std::move(k), (uint32_t)seen.size()).first->second;
        }
    }
    const Edges es = Find(id, ix, ni);
    std::vector<uint32_t> of(nv);                       // one of a point's copies
    for (uint32_t i = 0; i < nv; ++i) of[id[i]] = i;
    auto isFlat = [&](int t) { return t >= 0 && (size_t)t < flat.size() && flat[t]; };
    std::vector<std::vector<int>> hard(nv);
    for (size_t i = 0; i < es.all.size(); ++i) {
        const Edge& e = es.all[i];
        if (e.n <= 2 && !soft.empty() && (soft[e.f[0]] >> e.e[0] & 1)) continue;
        hard[e.a].push_back((int)i); hard[e.b].push_back((int)i);
    }
    std::vector<SkinTri> out(ni / 3);
    memset(out.data(), 0, out.size() * sizeof(SkinTri));
    bool any = !soft.empty();
    for (size_t t = 0; t < soft.size(); ++t) out[t].soft = soft[t];
    for (size_t i = 0; i < es.all.size(); ++i) {
        const Edge& e = es.all[i];
        if (e.n > 2 || isFlat(e.f[0]) || isFlat(e.f[1]) || (!soft.empty() && (soft[e.f[0]] >> e.e[0] & 1))) continue;
        int16_t move[2][4] = {};
        for (int k = 0; k < 2; ++k) {
            const uint32_t here = k ? e.b : e.a, there = k ? e.a : e.b;
            if (hard[here].size() != 2) continue;           // a rim goes on over a point when there are just two
            const Edge& o = es.all[hard[here][0] == (int)i ? hard[here][1] : hard[here][0]];
            if (o.n != e.n) continue;
            const uint32_t before = o.a == here ? o.b : o.a;
            const SkinVertex& p = v[of[here]];
            int bone = -1; float w = 0;                     // the strongest of those that all three hang on
            for (int b = 0; b < 4; ++b) if (p.weight[b] > w && In(v[of[there]], p.node[b]) && In(v[of[before]], p.node[b])) { bone = p.node[b]; w = p.weight[b]; }
            if (bone < 0) continue;
            const V3 at = At(In(p, (uint8_t)bone)), to = At(In(v[of[there]], (uint8_t)bone)) - at, on = Unit(to), back = Unit(at - At(In(v[of[before]], (uint8_t)bone)));
            if (Dot(back, on) <= kRim) continue;
            const float len = Len(to);
            float most = (std::min)(len * kMost, 100.0f);
            for (int s = 0; s < 2 && s < e.n; ++s) {
                const float* c = In(v[ix[e.f[s] * 3 + (e.e[s] + 2) % 3]], (uint8_t)bone);
                if (c) most = (std::min)(most, Len(Cross(to, At(c) - at)) / (std::max)(len, 1e-6f) * kThick);
            }
            V3 d = Unit(back + on) * (len / 3) - to * (1.0f / 3);
            const float l = Len(d);
            if (l > most) d = d * (most / l);
            const float c[3] = {d.x, d.y, d.z};
            for (int x = 0; x < 3; ++x) move[k][x] = (int16_t)floorf(c[x] * 256 + 0.5f);
            move[k][3] = (int16_t)bone;
            any = any || move[k][0] || move[k][1] || move[k][2];
        }
        for (int s = 0; s < 2 && s < e.n; ++s) {
            const bool same = id[ix[e.f[s] * 3 + e.e[s]]] == e.a;
            for (int k = 0; k < 2; ++k) memcpy(out[e.f[s]].c[e.e[s] * 2 + k], move[same ? k : 1 - k], 8);
        }
    }
    return any ? out : std::vector<SkinTri>{};
}
}  // namespace g2r
