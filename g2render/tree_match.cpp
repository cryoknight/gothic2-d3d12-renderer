#include "tree_match.h"
#include <algorithm>
#include <map>
#include <math.h>
#include <string.h>
#include <unordered_map>

namespace g2r {
namespace {
struct V3 { float x, y, z; };
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Len(V3 a) { return sqrtf(Dot(a, a)); }
V3 At(const float* p) { return {p[0], p[1], p[2]}; }

struct Place { V3 x, y, z, o; };         // rows: a model's axes in the world, and its origin
V3 Go(const Place& m, V3 p) { return m.x * p.x + m.y * p.y + m.z * p.z + m.o; }

// The corners in the order of their texture coordinates, and those without whole turns, to 1/256.
bool Key(const float uv[3][2], uint64_t* key, int order[3]) {
    int32_t q[3][2];
    for (int c = 0; c < 2; ++c) {
        const float base = floorf((std::min)({uv[0][c], uv[1][c], uv[2][c]}) + 1e-3f);
        for (int k = 0; k < 3; ++k) q[k][c] = (int32_t)lroundf((uv[k][c] - base) * 256);
    }
    for (int k = 0; k < 3; ++k) order[k] = k;
    auto less = [&](int a, int b) { return q[a][0] != q[b][0] ? q[a][0] < q[b][0] : q[a][1] < q[b][1]; };
    std::sort(order, order + 3, less);
    if (!less(order[0], order[1]) || !less(order[1], order[2])) return false;   // two corners alike: no telling them apart
    uint64_t h = 1469598103934665603ull;
    for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) h = (h ^ (uint32_t)q[order[k]][c]) * 1099511628211ull;
    *key = h;
    return true;
}
struct Frame { V3 x, y, z; float len, area; bool ok; };
Frame FrameOf(V3 a, V3 b, V3 c) {
    const V3 u = b - a, n = Cross(u, c - a);
    Frame f = {{}, {}, {}, Len(u), Len(n), false};
    if (f.len < 0.5f || f.area < 1) return f;
    f.x = u * (1 / f.len); f.z = n * (1 / f.area); f.y = Cross(f.z, f.x);
    f.ok = true;
    return f;
}

struct Grid {                            // points, to find the nearest of
    static constexpr float kCell = 100;
    std::unordered_map<uint64_t, uint32_t> head;
    std::vector<uint32_t> next;
    const std::vector<V3>& p;
    static uint64_t Cell(int x, int y, int z) { return (uint64_t)(x + (1 << 20)) << 42 | (uint64_t)(y + (1 << 20)) << 21 | (uint64_t)(z + (1 << 20)); }
    static int I(float v) { return (int)floorf(v / kCell); }
    explicit Grid(const std::vector<V3>& points) : p(points) {
        head.reserve(p.size());
        next.resize(p.size());
        for (uint32_t i = 0; i < p.size(); ++i) {
            auto r = head.emplace(Cell(I(p[i].x), I(p[i].y), I(p[i].z)), i);
            next[i] = r.second ? ~0u : r.first->second;
            r.first->second = i;
        }
    }
    int Nearest(V3 q, float reach) const {   // reach <= kCell; -1: none
        int best = -1;
        float d2 = reach * reach;
        for (int x = I(q.x - reach); x <= I(q.x + reach); ++x)
            for (int y = I(q.y - reach); y <= I(q.y + reach); ++y)
                for (int z = I(q.z - reach); z <= I(q.z + reach); ++z) {
                    auto it = head.find(Cell(x, y, z));
                    if (it == head.end()) continue;
                    for (uint32_t i = it->second; i != ~0u; i = next[i]) {
                        const V3 e = p[i] - q;
                        const float k = Dot(e, e);
                        if (k < d2) { d2 = k; best = (int)i; }
                    }
                }
        return best;
    }
};

// Least squares: the place that brings the points `from` to `to`.
bool Fit(const std::vector<V3>& from, const std::vector<V3>& to, Place* out) {
    double a[4][7] = {};
    for (size_t i = 0; i < from.size(); ++i) {
        const double f[4] = {from[i].x, from[i].y, from[i].z, 1}, t[3] = {to[i].x, to[i].y, to[i].z};
        for (int r = 0; r < 4; ++r) { for (int c = 0; c < 4; ++c) a[r][c] += f[r] * f[c]; for (int c = 0; c < 3; ++c) a[r][4 + c] += f[r] * t[c]; }
    }
    for (int k = 0; k < 4; ++k) {        // Gauss with pivots
        int s = k;
        for (int r = k + 1; r < 4; ++r) if (fabs(a[r][k]) > fabs(a[s][k])) s = r;
        if (fabs(a[s][k]) < 1e-6) return false;
        if (s != k) for (int c = 0; c < 7; ++c) std::swap(a[s][c], a[k][c]);
        for (int r = 0; r < 4; ++r) {
            if (r == k) continue;
            const double m = a[r][k] / a[k][k];
            for (int c = k; c < 7; ++c) a[r][c] -= m * a[k][c];
        }
    }
    V3* row[4] = {&out->x, &out->y, &out->z, &out->o};
    for (int k = 0; k < 4; ++k) *row[k] = {(float)(a[k][4] / a[k][k]), (float)(a[k][5] / a[k][k]), (float)(a[k][6] / a[k][k])};
    return true;
}
struct Known { int model; uint32_t tri; int order[3]; };
struct Shape { std::vector<V3> mid; V3 lo, hi; float reach = 1; };   // the middles of its triangles, its box, how far it gets from its trunk
void Grow(V3* lo, V3* hi, V3 p) {
    lo->x = (std::min)(lo->x, p.x); lo->y = (std::min)(lo->y, p.y); lo->z = (std::min)(lo->z, p.z);
    hi->x = (std::max)(hi->x, p.x); hi->y = (std::max)(hi->y, p.y); hi->z = (std::max)(hi->z, p.z);
}
struct Light {
    uint64_t c[3] = {}, n = 0;
    void Add(uint32_t d) { c[0] += d >> 16 & 255; c[1] += d >> 8 & 255; c[2] += d & 255; ++n; }
    uint32_t Mean() const { return n ? 0xFF000000u | (uint32_t)(c[0] / n) << 16 | (uint32_t)(c[1] / n) << 8 | (uint32_t)(c[2] / n) : 0xFFFFFFFFu; }
};
float Most(std::vector<float>& d) {     // what nearly all reach: a stray branch does not count
    if (d.empty()) return 1;
    const size_t k = d.size() * 9 / 10;
    std::nth_element(d.begin(), d.begin() + k, d.end());
    return (std::max)(d[k], 1.0f);
}
void Put(const Place& p, float out[16]) {
    const float m[16] = {p.x.x, p.x.y, p.x.z, 0, p.y.x, p.y.y, p.y.z, 0, p.z.x, p.z.y, p.z.z, 0, p.o.x, p.o.y, p.o.z, 1};
    memcpy(out, m, sizeof(m));
}
constexpr float kNear = 16;              // cm: as good as the same triangle
}  // namespace

static bool MatchKind(const uint32_t kind, const std::vector<TreeTri>& tris, const std::vector<const HdModel*>& models, const std::atomic<bool>& stop, TreeMatch* res) {
    TreeMatch& out = *res;
    auto ours = [&](const HdModel* m) { return m->foliage == kind; };
    if (std::none_of(models.begin(), models.end(), ours)) return true;
    if (std::none_of(tris.begin(), tris.end(), [&](const TreeTri& t) { return t.part == kind; })) return true;
    const size_t before = out.trees.size();

    std::unordered_map<uint64_t, std::vector<Known>> known;
    std::vector<Shape> shapes(models.size());
    for (int m = 0; m < (int)models.size(); ++m) {
        if (!ours(models[m])) continue;
        const std::vector<float>& o = models[m]->orig;
        Shape& s = shapes[m];
        std::vector<float> reach;
        s.lo = {1e9f, 1e9f, 1e9f}; s.hi = {-1e9f, -1e9f, -1e9f};
        for (uint32_t t = 0; t < o.size() / 15; ++t) {
            const float* v = &o[(size_t)t * 15];
            const float uv[3][2] = {{v[3], v[4]}, {v[8], v[9]}, {v[13], v[14]}};
            for (int k = 0; k < 3; ++k) Grow(&s.lo, &s.hi, At(v + 5 * k));
            s.mid.push_back((At(v) + At(v + 5) + At(v + 10)) * (1 / 3.0f));
            Known n = {m, t};
            uint64_t key;
            if (Key(uv, &key, n.order)) known[key].push_back(n);
            float far_ = 0;
            for (int k = 0; k < 3; ++k) far_ = (std::max)(far_, hypotf(v[5 * k], v[5 * k + 2]));
            if (t < models[m]->foliageTris && far_ > 60) reach.push_back(far_);
        }
        s.reach = Most(reach);
    }
    std::vector<V3> mid(tris.size());
    std::vector<V3> fir;                 // the middles of its foliage and of bark
    std::vector<uint32_t> firAt;         // -> tris
    std::map<uint32_t, std::vector<uint32_t>> byTree;
    for (uint32_t i = 0; i < tris.size(); ++i) {
        const TreeTri& t = tris[i];
        mid[i] = (At(t.pos[0]) + At(t.pos[1]) + At(t.pos[2])) * (1 / 3.0f);
        byTree[t.tree].push_back(i);
        if ((t.part != kind && t.part != WORLD_BARK) || out.gone[i]) continue;
        fir.push_back(mid[i]);
        firAt.push_back(i);
    }
    const Grid grid(fir);

    // 1. the same triangle in a model says where the whole model stands
    struct Try { float score; int model; Place at; };
    for (auto& kv : byTree) {
        int misses = 0;
        for (uint32_t i : kv.second) {
            if (stop) return false;
            if (out.gone[i] || tris[i].part != kind) continue;
            if (misses >= 24) break;     // of no model we know
            uint64_t key;
            int order[3];
            if (!Key(tris[i].uv, &key, order)) continue;
            auto it = known.find(key);
            if (it == known.end() || it->second.size() > 120) continue;
            const V3 w[3] = {At(tris[i].pos[order[0]]), At(tris[i].pos[order[1]]), At(tris[i].pos[order[2]])};
            const Frame fw = FrameOf(w[0], w[1], w[2]);
            if (!fw.ok) continue;
            ++misses;
            std::vector<Try> tries;
            for (const Known& n : it->second) {
                const float* v = &models[n.model]->orig[(size_t)n.tri * 15];
                const V3 a = At(v + 5 * n.order[0]);
                const Frame fm = FrameOf(a, At(v + 5 * n.order[1]), At(v + 5 * n.order[2]));
                if (!fm.ok) continue;
                const float size = fw.len / fm.len;
                if (size < 0.2f || size > 5 || fabsf(sqrtf(fw.area / fm.area) / size - 1) > 0.08f) continue;
                Place p;                 // rows: the model's axes turned by (its frame -> the level's), and the size
                p.x = (fw.x * fm.x.x + fw.y * fm.y.x + fw.z * fm.z.x) * size;
                p.y = (fw.x * fm.x.y + fw.y * fm.y.y + fw.z * fm.z.y) * size;
                p.z = (fw.x * fm.x.z + fw.y * fm.y.z + fw.z * fm.z.z) * size;
                p.o = {};
                p.o = w[0] - Go(p, a);
                if (p.y.y < 0.7f * size) continue;   // trees stand
                const std::vector<V3>& ms = shapes[n.model].mid;
                const size_t step = ms.size() > 48 ? ms.size() / 48 : 1;
                int hit = 0, of = 0;
                for (size_t k = 0; k < ms.size(); k += step, ++of) hit += grid.Nearest(Go(p, ms[k]), 50) >= 0;
                const float f = (float)hit / of;
                if (f > 0.4f) tries.push_back({f * powf((float)ms.size(), 0.15f), n.model, p});
            }
            std::sort(tries.begin(), tries.end(), [](const Try& a, const Try& b) { return a.score > b.score; });
            Try best = {};
            std::vector<uint32_t> bestHit;
            for (size_t t = 0; t < tries.size() && t < 5; ++t) {
                Try& c = tries[t];
                const std::vector<V3>& ms = shapes[c.model].mid;
                std::vector<V3> from, to;
                bool ok = true;
                for (float reach : {90.0f, 50.0f, 25.0f}) {
                    from.clear(); to.clear();
                    for (const V3& p : ms) { const int j = grid.Nearest(Go(c.at, p), reach); if (j >= 0) { from.push_back(p); to.push_back(fir[j]); } }
                    if (from.size() < 8 || !Fit(from, to, &c.at)) { ok = false; break; }
                }
                if (!ok) continue;
                const float ax = Len(c.at.x), ay = Len(c.at.y), az = Len(c.at.z);
                if ((std::max)({ax, ay, az}) > 1.4f * (std::min)({ax, ay, az})) continue;
                std::vector<uint32_t> hit;
                for (const V3& p : ms) { const int j = grid.Nearest(Go(c.at, p), kNear); if (j >= 0) hit.push_back(firAt[j]); }
                const float f = (float)hit.size() / ms.size(), score = f * powf((float)ms.size(), 0.15f);
                if (f > 0.7f && score > best.score) { best = c; best.score = score; bestHit.swap(hit); }
            }
            if (bestHit.empty()) continue;
            std::sort(bestHit.begin(), bestHit.end());
            bestHit.erase(std::unique(bestHit.begin(), bestHit.end()), bestHit.end());
            Light light;
            size_t fresh = 0;
            for (uint32_t h : bestHit) if (!out.gone[h]) { ++fresh; light.Add(tris[h].color); }
            if (fresh * 2 < bestHit.size()) continue;   // that one stands already
            for (uint32_t h : bestHit) out.gone[h] = 1;
            FoundTree ft = {best.model};
            Put(best.at, ft.world);
            ft.tree = kv.first; ft.color = light.Mean(); ft.exact = true;
            ft.minY = shapes[best.model].lo.y; ft.maxY = shapes[best.model].hi.y;
            out.trees.push_back(ft);
            misses = 0;
        }
    }

    // 2. what is left of a tree: remains of those found go too; else a fir as high and wide as it stands there
    std::map<uint32_t, std::vector<size_t>> found;
    for (size_t i = before; i < out.trees.size(); ++i) found[out.trees[i].tree].push_back(i);
    for (auto& kv : byTree) {
        if (stop) return false;
        const auto here = found.find(kv.first);
        auto inside = [&](V3 p) {        // the box of a tree found here, a tenth larger
            if (here == found.end()) return false;
            for (size_t i : here->second) {
                const FoundTree& t = out.trees[i];
                const Shape& s = shapes[t.model];
                const float w = 0.55f * (std::max)(s.hi.x - s.lo.x, s.hi.z - s.lo.z) * Len(At(t.world)), h = (s.hi.y - s.lo.y) * Len(At(t.world + 4));
                const float dx = p.x - t.world[12], dy = p.y - t.world[13], dz = p.z - t.world[14];
                if (dx * dx + dz * dz < w * w && dy > -0.1f * h && dy < 1.1f * h) return true;
            }
            return false;
        };
        std::vector<uint32_t> needles, bark;
        bool mixed = false;
        for (uint32_t i : kv.second) {
            if (out.gone[i]) continue;
            if (tris[i].part != kind && tris[i].part != WORLD_BARK) mixed = true;
            if (tris[i].part == kind) needles.push_back(i);
            if (tris[i].part == WORLD_BARK) bark.push_back(i);
        }
        std::vector<uint32_t> rest;
        for (uint32_t i : needles) { if (inside(mid[i])) out.gone[i] = 1; else rest.push_back(i); }
        const bool had = here != found.end();
        if (needles.empty() && !had) continue;               // none of this kind
        if (rest.size() < 12) {
            if (had) for (uint32_t i : rest) out.gone[i] = 1;
            if (had && !mixed) for (uint32_t i : bark) out.gone[i] = 1;
            continue;
        }
        V3 lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
        Light light;
        for (uint32_t i : rest) { for (int k = 0; k < 3; ++k) Grow(&lo, &hi, At(tris[i].pos[k])); light.Add(tris[i].color); }
        V3 foot = {(lo.x + hi.x) / 2, lo.y, (lo.z + hi.z) / 2};
        if (!mixed && !had && !bark.empty()) {               // the trunk's foot
            float low = 1e9f, x = 0, z = 0;
            int n = 0;
            for (uint32_t i : bark) for (int k = 0; k < 3; ++k) low = (std::min)(low, tris[i].pos[k][1]);
            for (uint32_t i : bark) for (int k = 0; k < 3; ++k) if (tris[i].pos[k][1] < low + 30) { x += tris[i].pos[k][0]; z += tris[i].pos[k][2]; ++n; }
            x /= n; z /= n;
            if (x > lo.x && x < hi.x && z > lo.z && z < hi.z) foot = {x, low, z};
        }
        const float high = hi.y - foot.y;
        std::vector<float> reach;        // from the trunk: a box would change with the turn
        for (uint32_t i : rest) {
            float far_ = 0;
            for (int k = 0; k < 3; ++k) far_ = (std::max)(far_, hypotf(tris[i].pos[k][0] - foot.x, tris[i].pos[k][2] - foot.z));
            reach.push_back(far_);
        }
        const float wide = Most(reach);
        int pick = -1;
        float off = 1e9f, mh = 1, mw = 1;
        for (int m = 0; m < (int)models.size(); ++m) {
            if (!ours(models[m])) continue;
            const Shape& s = shapes[m];
            const float h = s.hi.y - s.lo.y, w = s.reach;
            if (models[m]->trees != 1 || h < 1 || w < 1) continue;
            const float d = fabsf(logf(high / wide) - logf(h / w));
            if (d < off) { off = d; pick = m; mh = h; mw = w; }
        }
        if (pick < 0 || high < 50 || wide < 20) continue;
        const float a = foot.x * 0.013f + foot.z * 0.017f, sy = high / mh, sx = (std::min)((std::max)(wide / mw, 0.7f * sy), 1.4f * sy);   // each turned its own way
        const Shape& s = shapes[pick];
        Place p = {{cosf(a) * sx, 0, -sinf(a) * sx}, {0, sy, 0}, {sinf(a) * sx, 0, cosf(a) * sx}, {}};
        p.o = foot - p.y * s.lo.y;
        FoundTree ft = {pick};
        Put(p, ft.world);
        ft.tree = kv.first; ft.color = light.Mean(); ft.exact = false; ft.minY = s.lo.y; ft.maxY = s.hi.y;
        out.trees.push_back(ft);
        for (uint32_t i : rest) out.gone[i] = 1;
        if (!mixed) for (uint32_t i : bark) out.gone[i] = 1;
    }
    return true;
}
TreeMatch MatchTrees(const std::vector<TreeTri>& tris, const std::vector<const HdModel*>& models, const std::atomic<bool>& stop) {
    TreeMatch out;
    out.gone.assign(tris.size(), 0);
    if (models.empty() || tris.empty() || stop) return out;
    for (uint32_t kind : {WORLD_NEEDLES, WORLD_CROWN, WORLD_CROWN_SUNNY})
        if (!MatchKind(kind, tris, models, stop, &out)) return TreeMatch{};
    return out;
}
}  // namespace g2r
