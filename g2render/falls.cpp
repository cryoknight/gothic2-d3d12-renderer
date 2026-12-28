#include "falls.h"
#include <math.h>
#include <stddef.h>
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
V3 At(const float* p) { return {p[0], p[1], p[2]}; }
uint64_t Key(V3 p) {
    auto k = [](float f) { return (uint64_t)((int64_t)floorf(f + 0.5f) & 0x1FFFFF); };
    return k(p.x) << 42 | k(p.y) << 21 | k(p.z);
}
float Hash01(uint32_t h) {
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return ((h ^ (h >> 15)) & 0xFFFFFF) / 16777215.0f;
}
// The nearest place of a triangle, as shares of its corners (Ericson)
V3 Nearest(V3 p, V3 a, V3 b, V3 c) {
    const V3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = Dot(ab, ap), d2 = Dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const V3 bp = p - b;
    const float d3 = Dot(ab, bp), d4 = Dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const V3 cp = p - c;
    const float d5 = Dot(ab, cp), d6 = Dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float k = 1 / (va + vb + vc);
    return a + ab * (vb * k) + ac * (vc * k);
}
float ToSegment(V3 p, V3 a, V3 b) {
    const V3 e = b - a;
    const float l = Dot(e, e), t = l > 0 ? std::clamp(Dot(p - a, e) / l, 0.0f, 1.0f) : 0;
    return Len(p - (a + e * t));
}
struct Tri { V3 p[3], n; float st[3][2]; uint32_t color[3], body, root; bool splash, placed; V3 lo, hi; };
struct Edge { V3 a, b, n; };
uint32_t Find(std::vector<uint32_t>& p, uint32_t x) { while (p[x] != x) x = p[x] = p[p[x]]; return x; }

// Metres across and down from the texture, which hangs straight; where it says nothing, from the shape
void Place(Tri* t, const WaterVertex* const* w, float perU, float perV) {
    for (int k = 0; k < 3; ++k) { t->st[k][0] = w[k]->uv[0] * perU; t->st[k][1] = w[k]->uv[1] * perV; }
    if (perU > 0 && perV > 0) return;
    V3 side = Cross({0, 1, 0}, t->n);
    side = Len(side) > 1e-3f ? side * (1 / Len(side)) : V3{1, 0, 0};
    const V3 down = Cross(t->n, side);
    for (int k = 0; k < 3; ++k) { t->st[k][0] = Dot(t->p[k], side) / 100; t->st[k][1] = -fabsf(down.y) / (down.y ? down.y : 1) * Dot(t->p[k], down) / 100; }
}
struct Cutter {   // halves the longest side until none is too long: both triangles at a side cut it alike
    FallMesh* out;
    float cut;
    std::unordered_map<uint64_t, uint32_t> half;
    void Cut(uint32_t a, uint32_t b, uint32_t c, int depth) {
        const uint32_t i[3] = {a, b, c};
        int best = -1; float most = cut;
        for (int k = 0; k < 3; ++k) {
            const float l = Len(At(out->v[i[k]].pos) - At(out->v[i[(k + 1) % 3]].pos));
            if (l > most) { most = l; best = k; }
        }
        if (best < 0 || depth > 24) { out->idx.insert(out->idx.end(), {a, b, c}); return; }
        const uint32_t p = i[best], q = i[(best + 1) % 3], r = i[(best + 2) % 3];
        const auto e = half.emplace((uint64_t)std::min(p, q) << 32 | std::max(p, q), (uint32_t)out->v.size());
        if (e.second) {
            const FallVertex x = out->v[p], y = out->v[q];
            FallVertex m = x;
            const float *fx = (const float*)&x, *fy = (const float*)&y;
            for (size_t k = 0; k < offsetof(FallVertex, color) / 4; ++k) ((float*)&m)[k] = 0.5f * (fx[k] + fy[k]);
            for (int s = 0; s < 32; s += 8) m.color = (m.color & ~(255u << s)) | (((x.color >> s & 255) + (y.color >> s & 255)) / 2) << s;
            out->v.push_back(m);
        }
        const uint32_t m = e.first->second;
        Cut(p, m, r, depth + 1);
        Cut(m, q, r, depth + 1);
    }
};
void Bounds(const FallMesh& m, FallPart* p) {
    for (int k = 0; k < 3; ++k) { p->lo[k] = 3e38f; p->hi[k] = -3e38f; }
    for (uint32_t i = p->firstIndex; i < p->firstIndex + p->indexCount; ++i)
        for (int k = 0; k < 3; ++k) { const float q = m.v[m.idx[i]].pos[k]; p->lo[k] = std::min(p->lo[k], q); p->hi[k] = std::max(p->hi[k], q); }
}
bool Meets(const Tri& a, const Tri& b, float by) {
    return a.lo.x - by <= b.hi.x && b.lo.x - by <= a.hi.x && a.lo.y - by <= b.hi.y && b.lo.y - by <= a.hi.y && a.lo.z - by <= b.hi.z && b.lo.z - by <= a.hi.z;
}
Tri Make(const WaterVertex* const* w) {
    Tri t = {};
    for (int k = 0; k < 3; ++k) { t.p[k] = At(w[k]->pos); t.color[k] = w[k]->color; }
    t.n = Cross(t.p[2] - t.p[0], t.p[1] - t.p[0]);   // the level is wound the other way round
    const float l = Len(t.n);
    t.n = l > 1e-3f ? t.n * (1 / l) : V3{0, 0, 0};
    t.lo = {std::min({t.p[0].x, t.p[1].x, t.p[2].x}), std::min({t.p[0].y, t.p[1].y, t.p[2].y}), std::min({t.p[0].z, t.p[1].z, t.p[2].z})};
    t.hi = {std::max({t.p[0].x, t.p[1].x, t.p[2].x}), std::max({t.p[0].y, t.p[1].y, t.p[2].y}), std::max({t.p[0].z, t.p[1].z, t.p[2].z})};
    return t;
}
}  // namespace

void BuildFalls(const WaterVertex* wv, const uint32_t* wi, const WaterBody* bodies, uint32_t bodyCount, FallMesh* out) {
    *out = FallMesh();
    std::vector<Tri> t, pool;
    for (uint32_t b = 0; b < bodyCount; ++b) {
        const WaterBody& w = bodies[b];
        std::vector<float> per[2];                       // metres that one repeat of the texture covers
        float falls = 0, sheer = 0;                      // how much of the texture's own way down is down
        const uint32_t first = (uint32_t)t.size();
        for (uint32_t i = w.firstIndex; i + 2 < w.firstIndex + w.indexCount; i += 3) {
            const WaterVertex* c[3] = {&wv[wi[i]], &wv[wi[i + 1]], &wv[wi[i + 2]]};
            Tri n = Make(c);
            if (Len(n.n) < 0.5f || !(Len(n.hi - n.lo) < 1e6f)) continue;
            if (!IsFall(w)) { pool.push_back(n); continue; }
            n.body = b; n.splash = w.kind == WATER_SPLASH;
            const V3 e = n.p[1] - n.p[0], f = n.p[2] - n.p[0];
            for (int k = 0; k < 2; ++k) {                // the gradient of u and of v on the triangle
                const float a = c[1]->uv[k] - c[0]->uv[k], d = c[2]->uv[k] - c[0]->uv[k], ee = Dot(e, e), ef = Dot(e, f), ff = Dot(f, f), det = ee * ff - ef * ef;
                if (det < 1) continue;
                const V3 way = e * ((a * ff - d * ef) / det) + f * ((d * ee - a * ef) / det);
                const float g = Len(way) * 100;
                if (k == 1 && g > 0.005f && fabsf(n.n.y) < 0.8f) { falls -= way.y * 100 / g; ++sheer; }
                if (g > 0.005f && g < 5) per[k].push_back(1 / g);
            }
            t.push_back(n);
        }
        float scale[2] = {};
        for (int k = 0; k < 2; ++k) if (per[k].size() * 2 > t.size() - first) { std::nth_element(per[k].begin(), per[k].begin() + per[k].size() / 2, per[k].end()); scale[k] = per[k][per[k].size() / 2]; }
        if (falls < 0.5f * sheer) scale[0] = scale[1] = 0;   // it hangs askew or upside down: by the shape
        if (IsFall(w)) for (uint32_t i = w.firstIndex, n = first; i + 2 < w.firstIndex + w.indexCount && n < t.size(); i += 3) {
            const WaterVertex* c[3] = {&wv[wi[i]], &wv[wi[i + 1]], &wv[wi[i + 2]]};
            if (memcmp(c[0]->pos, &t[n].p[0], 12) || memcmp(c[1]->pos, &t[n].p[1], 12) || memcmp(c[2]->pos, &t[n].p[2], 12)) continue;   // left out above
            Place(&t[n++], c, scale[0], scale[1]);
        }
    }
    if (t.empty()) return;

    // ---- what hangs together
    std::vector<uint32_t> parent(t.size());
    std::unordered_map<uint64_t, std::vector<uint32_t>> at;
    for (uint32_t i = 0; i < t.size(); ++i) { parent[i] = i; for (const V3& p : t[i].p) at[Key(p)].push_back(i); }
    for (const auto& c : at) for (uint32_t i : c.second) parent[Find(parent, i)] = Find(parent, c.second[0]);
    std::map<uint32_t, std::vector<uint32_t>> whole;
    for (uint32_t i = 0; i < t.size(); ++i) whole[t[i].root = Find(parent, i)].push_back(i);

    // ---- the texture's jumps away: each triangle continues one that is placed already
    auto carryOn = [&](uint32_t from) {                  // over the sides two triangles share
        std::vector<uint32_t> next = {from};
        t[from].placed = true;
        for (size_t k = 0; k < next.size(); ++k) {
            const uint32_t a = next[k];
            for (int c = 0; c < 3; ++c) {
                const uint64_t ends[2] = {Key(t[a].p[c]), Key(t[a].p[(c + 1) % 3])};
                for (uint32_t b : at[ends[0]]) {
                    if (t[b].placed || t[b].splash != t[a].splash || Dot(t[a].n, t[b].n) < -0.3f) continue;
                    int m[2] = {-1, -1};
                    for (int q = 0; q < 3; ++q) for (int e = 0; e < 2; ++e) if (Key(t[b].p[q]) == ends[e]) m[e] = q;
                    if (m[0] < 0 || m[1] < 0 || m[0] == m[1]) continue;
                    for (int x = 0; x < 2; ++x) {
                        const float by = 0.5f * (t[a].st[c][x] + t[a].st[(c + 1) % 3][x] - t[b].st[m[0]][x] - t[b].st[m[1]][x]);
                        for (int q = 0; q < 3; ++q) t[b].st[q][x] += by;
                    }
                    t[b].placed = true;
                    next.push_back(b);
                }
            }
        }
    };
    auto touches = [&](Tri* b, const std::vector<uint32_t>& in) {   // or where a corner of one lies on a side of the other
        for (int q = 0; q < 6; ++q) {
            const V3 p = q < 3 ? b->p[q] : (b->p[q - 3] + b->p[(q - 2) % 3]) * 0.5f;
            for (uint32_t i : in) {
                const Tri& a = t[i];
                if (!a.placed || a.splash != b->splash || p.x < a.lo.x - 2 || p.x > a.hi.x + 2 || p.y < a.lo.y - 2 || p.y > a.hi.y + 2 || p.z < a.lo.z - 2 || p.z > a.hi.z + 2) continue;
                if (Dot(a.n, b->n) < -0.3f || Len(p - Nearest(p, a.p[0], a.p[1], a.p[2])) > 2) continue;
                const float all = Dot(Cross(a.p[1] - a.p[0], a.p[2] - a.p[0]), a.n), v = Dot(Cross(p - a.p[0], a.p[2] - a.p[0]), a.n) / all, w = Dot(Cross(a.p[1] - a.p[0], p - a.p[0]), a.n) / all;
                for (int x = 0; x < 2; ++x) {
                    const float own = q < 3 ? b->st[q][x] : (b->st[q - 3][x] + b->st[(q - 2) % 3][x]) * 0.5f;
                    const float by = a.st[0][x] * (1 - v - w) + a.st[1][x] * v + a.st[2][x] * w - own;
                    for (int c = 0; c < 3; ++c) b->st[c][x] += by;
                }
                return true;
            }
        }
        return false;
    };
    for (const auto& one : whole)
        for (;;) {
            uint32_t from = ~0u;
            for (uint32_t i : one.second) if (!t[i].placed) { if (from == ~0u) from = i; if (touches(&t[i], one.second)) { from = i; break; } }
            if (from == ~0u) break;
            carryOn(from);
        }

    for (const auto& one : whole) {
        const std::vector<uint32_t>& in = one.second;
        float top = -3e38f;
        for (uint32_t i : in) if (!t[i].splash) top = std::max(top, t[i].hi.y);
        std::vector<Edge> open;
        for (uint32_t i : in)
            for (int c = 0; !t[i].splash && c < 3; ++c) {
                const V3 a = t[i].p[c], b = t[i].p[(c + 1) % 3], e = b - a;
                const float l = Len(e);
                if (l < 1 || fabsf(e.y) < 0.5f * l) continue;      // a lip or a foot, not a side
                V3 away = Cross(e, t[i].n) * (1 / l);
                if (Dot(away, t[i].p[(c + 2) % 3] - a) > 0) away = away * -1;
                int covered = 0;
                for (float s : {0.2f, 0.5f, 0.8f}) {
                    const V3 q = a + e * s + away * 5;
                    for (uint32_t k : in) {
                        if (k == i || t[k].splash || Dot(t[k].n, t[i].n) < -0.3f) continue;
                        if (q.x < t[k].lo.x - 5 || q.x > t[k].hi.x + 5 || q.y < t[k].lo.y - 5 || q.y > t[k].hi.y + 5 || q.z < t[k].lo.z - 5 || q.z > t[k].hi.z + 5) continue;
                        if (Len(q - Nearest(q, t[k].p[0], t[k].p[1], t[k].p[2])) < 4.5f) { ++covered; break; }
                    }
                }
                if (covered < 2) open.push_back({a, b, t[i].n});
            }
        {
            FallPart part = {FALL_SHEET, (uint32_t)out->idx.size()};
            const uint32_t firstV = (uint32_t)out->v.size();
            Cutter cut = {out, kFallCut};
            for (uint32_t i : in) {
                if (t[i].splash) continue;                // painted foam: mist stands there instead
                uint32_t v[3];
                for (int k = 0; k < 3; ++k) {
                    V3 n = {0, 0, 0};                    // smooth with what looks the same way
                    for (uint32_t o : at[Key(t[i].p[k])]) if (!t[o].splash && Dot(t[o].n, t[i].n) > 0.1f) n = n + t[o].n * Len(Cross(t[o].p[1] - t[o].p[0], t[o].p[2] - t[o].p[0]));
                    n = n * (1 / std::max(Len(n), 1e-3f));
                    FallVertex f = {{t[i].p[k].x, t[i].p[k].y, t[i].p[k].z}, {n.x, n.y, n.z}, {t[i].st[k][0], t[i].st[k][1]}, 0, 0, t[i].color[k]};
                    v[k] = (uint32_t)out->v.size();
                    out->v.push_back(f);
                }
                cut.Cut(v[0], v[1], v[2], 0);
            }
            part.indexCount = (uint32_t)out->idx.size() - part.firstIndex;
            if (!part.indexCount) continue;
            for (uint32_t i = firstV; i < out->v.size(); ++i) {
                FallVertex& f = out->v[i];
                const V3 p = At(f.pos), n = At(f.nrm);
                f.rim = kFallRim;
                for (const Edge& e : open) if (Dot(e.n, n) > -0.3f) f.rim = std::min(f.rim, ToSegment(p, e.a, e.b));
                f.drop = top - p.y;
            }
            Bounds(*out, &part);
            out->parts.push_back(part);
        }
    }

    // ---- where they meet the water below, or stand on a ledge
    auto lipOver = [&](const V3& p) {                    // the highest sheet over a place, its own or one beside it
        float y = p.y;
        for (const Tri& a : t) if (!a.splash && a.lo.x - 120 < p.x && a.hi.x + 120 > p.x && a.lo.z - 120 < p.z && a.hi.z + 120 > p.z) y = std::max(y, a.hi.y);
        return y;
    };
    auto addBase = [&](const V3& p, float x, float z, uint32_t color) {
        if (std::any_of(out->bases.begin(), out->bases.end(), [&](const FallBase& o) { return Len(At(o.pos) - p) < kFallStep * 0.9f; })) return;
        const float l = std::max(sqrtf(x * x + z * z), 1e-3f);
        out->bases.push_back({{p.x, p.y, p.z}, {x / l, z / l}, Hash01((uint32_t)out->bases.size() * 2654435761u + 77), std::min(1.0f, std::max(0.15f, (lipOver(p) - p.y) / kFallFull)), color});
    };
    for (uint32_t i = 0; i < t.size(); ++i) {
        if (fabsf(t[i].n.y) > 0.8f) continue;
        V3 mid = {0, 0, 0};                              // of its waterfall: the foam's sheets are seen from both sides, and the drops fly outwards
        for (uint32_t k : whole[t[i].root]) mid = mid + (t[k].lo + t[k].hi) * (0.5f / whole[t[i].root].size());
        for (const Tri& w : pool) {
            if (fabsf(w.n.y) < 0.8f || !Meets(t[i], w, 10)) continue;
            V3 cut[2]; int n = 0;
            for (int c = 0; c < 3 && n < 2; ++c) {
                const V3 a = t[i].p[c], b = t[i].p[(c + 1) % 3];
                const float up = w.n.y < 0 ? -6.0f : 6.0f;   // many only just touch it
                const float da = Dot(a - w.p[0], w.n) - up, db = Dot(b - w.p[0], w.n) - up;
                if ((da < 0) != (db < 0)) cut[n++] = a + (b - a) * (da / (da - db));
            }
            if (n < 2) continue;
            const float l = Len(cut[1] - cut[0]);
            const int points = std::max(1, (int)(l / (kFallStep * 0.5f)));
            for (int k = 0; k < points; ++k) {
                const V3 p = cut[0] + (cut[1] - cut[0]) * ((k + 0.5f) / points) - w.n * (w.n.y < 0 ? -6.0f : 6.0f);
                if (Len(p - Nearest(p, w.p[0], w.p[1], w.p[2])) > 2) continue;
                const float out1 = t[i].splash && t[i].n.x * (p.x - mid.x) + t[i].n.z * (p.z - mid.z) < 0 ? -1.0f : 1.0f;
                addBase(p, out1 * t[i].n.x, out1 * t[i].n.z, t[i].color[0]);
            }
        }
    }
    const size_t wet = out->bases.size();
    for (uint32_t i = 0; i < t.size(); ++i) {            // painted foam with no pool at its foot
        if (!t[i].splash || fabsf(t[i].n.y) > 0.8f) continue;
        for (int c = 0; c < 3; ++c) {
            const V3 a = t[i].p[c], b = t[i].p[(c + 1) % 3], e = b - a, over = t[i].p[(c + 2) % 3];
            const float l = Len(e);
            if (l < 10 || fabsf(e.y) > 0.5f * l || over.y < std::max(a.y, b.y) + 5) continue;   // its lower side
            const int points = std::max(1, (int)(l / (kFallStep * 0.5f)));
            for (int k = 0; k < points; ++k) {
                const V3 p = a + e * ((k + 0.5f) / points);
                bool near1 = false;                      // a pool's own is there, or its water stands over this
                for (size_t o = 0; o < wet && !near1; ++o) near1 = hypotf(out->bases[o].pos[0] - p.x, out->bases[o].pos[2] - p.z) < 150 && fabsf(out->bases[o].pos[1] - p.y) < 150;
                for (const Tri& w : pool) near1 = near1 || (w.n.y > 0.8f && w.lo.y > p.y && w.lo.y < p.y + 150 && w.lo.x < p.x && w.hi.x > p.x && w.lo.z < p.z && w.hi.z > p.z);
                if (near1) continue;
                V3 mid = {0, 0, 0};
                for (uint32_t q : whole[t[i].root]) mid = mid + (t[q].lo + t[q].hi) * (0.5f / whole[t[i].root].size());
                const float out1 = t[i].n.x * (p.x - mid.x) + t[i].n.z * (p.z - mid.z) < 0 ? -1.0f : 1.0f;
                addBase(p, out1 * t[i].n.x, out1 * t[i].n.z, t[i].color[c]);
            }
        }
    }
    if (out->bases.empty()) return;
    FallPart part = {FALL_FROTH, (uint32_t)out->idx.size()};
    for (const Tri& w : pool) {
        if (w.n.y < 0.8f) continue;                      // seen from above
        // big pools: halve only what lies near a fall
        struct Piece { V3 p[3]; };
        std::vector<Piece> todo = {{w.p[0], w.p[1], w.p[2]}};
        while (!todo.empty()) {
            const Piece q = todo.back();
            todo.pop_back();
            const V3 mid = (q.p[0] + q.p[1] + q.p[2]) * (1 / 3.0f);
            float size = 0, longest = 0; int best = 0;
            for (int k = 0; k < 3; ++k) { size = std::max(size, Len(q.p[k] - mid)); const float l = Len(q.p[(k + 1) % 3] - q.p[k]); if (l > longest) { longest = l; best = k; } }
            float away = 1e9f;
            for (const FallBase& b : out->bases) away = std::min(away, Len(At(b.pos) - mid));
            if (away - size > kFrothReach) continue;
            if (longest > 90) {
                const V3 a = q.p[best], b = q.p[(best + 1) % 3], c = q.p[(best + 2) % 3], m = (a + b) * 0.5f;
                todo.push_back({{a, m, c}}); todo.push_back({{m, b, c}});
                continue;
            }
            for (const V3& p : q.p) {
                FallVertex f = {{p.x, p.y + 5, p.z}, {}, {p.x / 100, p.z / 100}, 1e9f, 0, w.color[0]};
                V3 dir = {0, 0, 0};
                for (const FallBase& b : out->bases) {
                    const V3 d = p - At(b.pos);
                    const float l = Len(d), near1 = std::max(0.0f, 1 - l / kFrothReach);
                    const float back = std::max(0.0f, -(d.x * b.dir[0] + d.z * b.dir[1]));   // behind the sheet there is little of it
                    f.rim = std::min({f.rim, l + back * 3, kFrothReach + 100});
                    dir = dir + (d * (1 / std::max(l, 1.0f)) + V3{b.dir[0], 0, b.dir[1]} * 0.5f) * (near1 * near1);
                }
                dir.y = 0;
                dir = dir * (1 / std::max(Len(dir), 1e-3f));
                f.nrm[0] = dir.x; f.nrm[2] = dir.z;
                out->idx.push_back((uint32_t)out->v.size());
                out->v.push_back(f);
            }
        }
    }
    part.indexCount = (uint32_t)out->idx.size() - part.firstIndex;
    if (!part.indexCount) return;
    Bounds(*out, &part);
    out->parts.push_back(part);
}
}  // namespace g2r
