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
struct Shape { std::vector<V3> mid; V3 lo, hi; float reach = 1, leaves = 0, wood = 0, starts = 0; };   // the middles of its triangles, its box, how far it gets from its trunk, areas, Starts()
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
// Where nearly all of the leaves are above, 0 foot .. 1 top: a fir with branches down to the ground is no pine of the same size.
float Starts(std::vector<float>& y, float foot, float high) {
    if (y.empty() || high < 1) return 0;
    const size_t k = y.size() / 10;
    std::nth_element(y.begin(), y.begin() + k, y.end());
    return (std::min)((std::max)((y[k] - foot) / high, 0.0f), 1.0f);
}
void Put(const Place& p, float out[16]) {
    const float m[16] = {p.x.x, p.x.y, p.x.z, 0, p.y.x, p.y.y, p.y.z, 0, p.z.x, p.z.y, p.z.z, 0, p.o.x, p.o.y, p.o.z, 1};
    memcpy(out, m, sizeof(m));
}
constexpr bool kTogether = true;
constexpr float kNear = 16;              // cm: as good as the same triangle

struct Trunk {
    V3 foot = {};
    std::vector<uint32_t> wood, own;         // -> tris: its bark, and the leaves of the kind looked for
    size_t others = 0, above = 0;            // other leaves; of those, higher than a bush at its foot
    bool bare = false, stands = false;       // nothing on it; a tree already found
};
float ToEdge(V3 p, V3 a, V3 b) {
    const V3 u = b - a;
    const float l = Dot(u, u), t = l > 0 ? (std::min)((std::max)(Dot(p - a, u) / l, 0.0f), 1.0f) : 0;
    return Len(p - (a + u * t));
}
// Bark in one piece, and pieces that start on another one or beside its foot, make a trunk with its branches.
std::vector<Trunk> Trunks(const std::vector<TreeTri>& tris, const std::vector<uint32_t>& bark) {
    std::vector<uint32_t> up(bark.size());
    for (uint32_t i = 0; i < up.size(); ++i) up[i] = i;
    auto root = [&](uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; };
    std::unordered_map<uint64_t, uint32_t> at;
    for (uint32_t i = 0; i < bark.size(); ++i)
        for (int k = 0; k < 3; ++k) {
            const float* p = tris[bark[i]].pos[k];
            const uint64_t c = Grid::Cell((int)lroundf(p[0]), (int)lroundf(p[1]), (int)lroundf(p[2]));
            auto r = at.emplace(c, i);
            if (!r.second) up[root(i)] = root(r.first->second);
        }
    std::map<uint32_t, std::vector<uint32_t>> pieces;
    for (uint32_t i = 0; i < bark.size(); ++i) pieces[root(i)].push_back(bark[i]);
    struct Piece { V3 foot; float top; std::vector<uint32_t>* t; };
    std::vector<Piece> ps;
    for (auto& kv : pieces) {
        float low = 1e9f, top = -1e9f, x = 0, z = 0;
        int n = 0;
        for (uint32_t i : kv.second) for (int k = 0; k < 3; ++k) { low = (std::min)(low, tris[i].pos[k][1]); top = (std::max)(top, tris[i].pos[k][1]); }
        for (uint32_t i : kv.second) for (int k = 0; k < 3; ++k) if (tris[i].pos[k][1] < low + 30) { x += tris[i].pos[k][0]; z += tris[i].pos[k][2]; ++n; }
        ps.push_back({{x / n, low, z / n}, top, &kv.second});
    }
    std::sort(ps.begin(), ps.end(), [](const Piece& a, const Piece& b) { return a.foot.y != b.foot.y ? a.foot.y < b.foot.y : a.foot.x < b.foot.x; });
    std::vector<Trunk> out;
    std::vector<float> top;
    for (const Piece& p : ps) {
        int to = -1;
        float best = 60;                     // cm
        for (size_t t = 0; t < out.size(); ++t) {
            float d = hypotf(p.foot.x - out[t].foot.x, p.foot.z - out[t].foot.z);
            for (uint32_t i : out[t].wood)
                for (int k = 0; k < 3 && d >= best; ++k) d = (std::min)(d, ToEdge(p.foot, At(tris[i].pos[k]), At(tris[i].pos[(k + 1) % 3])));
            if (d < best) { best = d; to = (int)t; }
        }
        if (to < 0) { to = (int)out.size(); out.emplace_back(); out.back().foot = p.foot; top.push_back(p.top); }
        out[to].wood.insert(out[to].wood.end(), p.t->begin(), p.t->end());
        top[to] = (std::max)(top[to], p.top);
    }
    for (size_t t = 0; t < out.size(); ++t) out[t].bare = top[t] - out[t].foot.y < 80;   // a stump, a root
    return out;
}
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
        std::vector<float> reach, leafY;
        s.lo = {1e9f, 1e9f, 1e9f}; s.hi = {-1e9f, -1e9f, -1e9f};
        for (uint32_t t = 0; t < o.size() / 15; ++t) {
            const float* v = &o[(size_t)t * 15];
            const float uv[3][2] = {{v[3], v[4]}, {v[8], v[9]}, {v[13], v[14]}};
            for (int k = 0; k < 3; ++k) Grow(&s.lo, &s.hi, At(v + 5 * k));
            s.mid.push_back((At(v) + At(v + 5) + At(v + 10)) * (1 / 3.0f));
            Known n = {m, t};
            uint64_t key;
            if (Key(uv, &key, n.order)) known[key].push_back(n);
            if (t < models[m]->foliageTris) leafY.push_back(s.mid.back().y);
            float far_ = 0;
            for (int k = 0; k < 3; ++k) far_ = (std::max)(far_, hypotf(v[5 * k], v[5 * k + 2]));
            if (t < models[m]->foliageTris && far_ > 60) reach.push_back(far_);
            (t < models[m]->foliageTris ? s.leaves : s.wood) += Len(Cross(At(v + 5) - At(v), At(v + 10) - At(v))) / 2;
        }
        s.reach = Most(reach);
        s.starts = Starts(leafY, s.lo.y, s.hi.y - s.lo.y);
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

    // Firs that touch: the level counts branches of one as the other's. If many stand nearer to a neighbour's trunk, the two are looked at together.
    if (kind == WORLD_NEEDLES && kTogether) {
        struct Stem { uint32_t tree; V3 foot; };
        std::vector<Stem> stems;
        std::map<uint32_t, std::vector<uint32_t>> leaves;
        std::map<uint32_t, uint32_t> into;   // tree -> the one it goes to
        for (auto& kv : byTree) {
            std::vector<uint32_t> bark, own;
            for (uint32_t i : kv.second) {
                if (out.gone[i]) { bark.clear(); own.clear(); break; }   // of one that was found
                if (tris[i].part == WORLD_BARK) bark.push_back(i); else if (tris[i].part == kind) own.push_back(i);
            }
            if (own.empty() || bark.empty()) continue;
            for (const Trunk& t : Trunks(tris, bark)) if (!t.bare) stems.push_back({kv.first, t.foot});
            leaves[kv.first].swap(own);
        }
        auto root = [&](uint32_t t) { while (into.count(t)) t = into[t]; return t; };
        for (auto& kv : leaves) {
            if (stop) return false;
            std::vector<const Stem*> near_;
            for (const Stem& s : stems) if (hypotf(s.foot.x - mid[kv.second[0]].x, s.foot.z - mid[kv.second[0]].z) < 4000) near_.push_back(&s);
            std::map<uint32_t, size_t> to;
            for (uint32_t i : kv.second) {
                const Stem* best = nullptr;
                float d = 1e9f;
                for (const Stem* s : near_) { const float e = hypotf(s->foot.x - mid[i].x, s->foot.z - mid[i].z); if (e < d) { d = e; best = s; } }
                if (best && best->tree != kv.first) ++to[best->tree];
            }
            for (auto& t : to) {
                const uint32_t a = root(kv.first), b = root(t.first);
                if (t.second * 5 >= kv.second.size() && a != b) into[(std::max)(a, b)] = (std::min)(a, b);
            }
        }
        for (auto& t : into) {
            std::vector<uint32_t>& a = byTree[root(t.first)];
            a.insert(a.end(), byTree[t.first].begin(), byTree[t.first].end());
        }
        for (auto& t : into) byTree.erase(t.first);
    }

    // 2. what is left: each trunk with the leaves nearest to it. A trunk with enough leaves of this kind gets a tree as high
    // and wide as that one; remains of those found go too
    std::map<uint32_t, std::vector<size_t>> found;
    for (size_t i = before; i < out.trees.size(); ++i) found[out.trees[i].tree].push_back(i);
    auto inside = [&](V3 p, const FoundTree& t) {   // its box, a tenth larger
        const Shape& s = shapes[t.model];
        const float w = 0.55f * (std::max)(s.hi.x - s.lo.x, s.hi.z - s.lo.z) * Len(At(t.world)), h = (s.hi.y - s.lo.y) * Len(At(t.world + 4));
        const float dx = p.x - t.world[12], dy = p.y - t.world[13], dz = p.z - t.world[14];
        return dx * dx + dz * dz < w * w && dy > -0.1f * h && dy < 1.1f * h;
    };
    std::vector<uint32_t> strays;            // leaves without a trunk of their own
    for (auto& kv : byTree) {
        if (stop) return false;
        const auto here = found.find(kv.first);
        const size_t strayed = strays.size();
        const bool had = here != found.end();
        std::vector<uint32_t> own, others, bark;
        for (uint32_t i : kv.second) {
            if (out.gone[i]) continue;
            if (tris[i].part == WORLD_BARK) { bark.push_back(i); continue; }
            if (tris[i].part != kind) { others.push_back(i); continue; }
            bool in = false;
            if (had) for (size_t k : here->second) in = in || inside(mid[i], out.trees[k]);
            if (in) out.gone[i] = 1; else own.push_back(i);
        }
        if (own.empty() && !had) continue;                   // none of this kind
        std::vector<Trunk> trunks = Trunks(tris, bark);
        const size_t wood = trunks.size();
        if (had) for (size_t k : here->second) { Trunk t; t.foot = At(out.trees[k].world + 12); t.stands = true; trunks.push_back(t); }
        for (bool again = true; again;) {                    // a trunk with next to nothing on it is a part of another tree
            again = false;
            for (Trunk& t : trunks) { t.own.clear(); t.others = t.above = 0; }
            auto give = [&](uint32_t i, bool mine) {
                Trunk* best = nullptr;
                float d2 = 1e18f;
                for (Trunk& t : trunks) {
                    const float dx = mid[i].x - t.foot.x, dz = mid[i].z - t.foot.z;
                    if (!t.bare && dx * dx + dz * dz < d2) { d2 = dx * dx + dz * dz; best = &t; }
                }
                if (best) { if (mine) best->own.push_back(i); else { ++best->others; best->above += mid[i].y > best->foot.y + 300; } } else if (mine) strays.push_back(i);
            };
            for (uint32_t i : own) give(i, true);
            for (uint32_t i : others) give(i, false);
            for (Trunk& t : trunks) if (!t.bare && !t.stands && t.own.size() + t.others < 12) { t.bare = true; again = true; break; }
            if (again) strays.resize(strayed);
        }
        if (!wood && !had && kind == WORLD_NEEDLES && others.empty()) {   // needles down to the ground: that is where it stands
            Trunk t;
            V3 lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
            for (uint32_t i : own) for (int k = 0; k < 3; ++k) Grow(&lo, &hi, At(tris[i].pos[k]));
            t.foot = {(lo.x + hi.x) / 2, lo.y, (lo.z + hi.z) / 2};
            t.own = own;
            trunks.push_back(t);
            strays.resize(strayed);
        }
        for (Trunk& t : trunks) {
            if (t.stands) {
                if (t.own.size() < 12) for (uint32_t i : t.own) out.gone[i] = 1;
                else strays.insert(strays.end(), t.own.begin(), t.own.end());
                continue;
            }
            if (t.bare) {                                    // of one that was found
                bool in = false;
                if (had) for (size_t k : here->second) in = in || inside(t.foot, out.trees[k]);
                if (in) for (uint32_t i : t.wood) out.gone[i] = 1;
                continue;
            }
            if (t.own.size() < 12 || t.above > t.own.size()) continue;   // another kind's
            V3 lo = {1e9f, 1e9f, 1e9f}, hi = {-1e9f, -1e9f, -1e9f};
            Light light;
            for (uint32_t i : t.own) { for (int k = 0; k < 3; ++k) Grow(&lo, &hi, At(tris[i].pos[k])); light.Add(tris[i].color); }
            const float high = hi.y - t.foot.y;
            std::vector<float> reach;    // from the trunk: a box would change with the turn
            for (uint32_t i : t.own) {
                float far_ = 0;
                for (int k = 0; k < 3; ++k) far_ = (std::max)(far_, hypotf(tris[i].pos[k][0] - t.foot.x, tris[i].pos[k][2] - t.foot.z));
                reach.push_back(far_);
            }
            std::vector<float> leafY;
            for (uint32_t i : t.own) leafY.push_back(mid[i].y);
            const float wide = Most(reach), starts = Starts(leafY, t.foot.y, high);
            float leaves = 0, bark_ = 0;
            auto area = [&](uint32_t i) { return Len(Cross(At(tris[i].pos[1]) - At(tris[i].pos[0]), At(tris[i].pos[2]) - At(tris[i].pos[0]))) / 2; };
            for (uint32_t i : t.own) leaves += area(i);
            for (uint32_t i : t.wood) bark_ += area(i);
            int pick = -1;
            float off = 1e9f, mh = 1, mw = 1;
            for (int m = 0; m < (int)models.size(); ++m) {
                if (!ours(models[m])) continue;
                const Shape& s = shapes[m];
                const float h = s.hi.y - s.lo.y, w = s.reach;
                if (models[m]->trees != 1 || h < 1 || w < 1) continue;
                if (kind != WORLD_NEEDLES) {                 // these leaves hang on other trees too: enough of them, on about as much wood
                    // (areas: the level's compiler has cut many of the triangles)
                    const float as = high / h * wide / w, l = leaves / (as * (std::max)(s.leaves, 1.0f)), b = bark_ / (as * (std::max)(s.wood, 1.0f));
                    // Khorinis: the big maples have 0.55 to 1.7 times the bark and 1.2 to 4.1 times the leaves (double, or with a
                    // neighbour's), other kinds 2.4 to 4.1 times the bark, lone pieces of crowns less than 0.3
                    if (l < 0.5f || l > 4.5f || b < 0.5f || b > 2) continue;
                }
                const float d = fabsf(logf(high / wide) - logf(h / w)) + 2.5f * fabsf(starts - s.starts);
                if (d < off) { off = d; pick = m; mh = h; mw = w; }
            }
            if (pick < 0 || high < 50 || wide < 20) continue;
            const float a = t.foot.x * 0.013f + t.foot.z * 0.017f, sy = high / mh, sx = (std::min)((std::max)(wide / mw, 0.7f * sy), 1.4f * sy);   // each turned its own way
            const Shape& s = shapes[pick];
            Place p = {{cosf(a) * sx, 0, -sinf(a) * sx}, {0, sy, 0}, {sinf(a) * sx, 0, cosf(a) * sx}, {}};
            p.o = t.foot - p.y * s.lo.y;
            FoundTree ft = {pick};
            Put(p, ft.world);
            ft.tree = t.wood.empty() ? kv.first : tris[t.wood[0]].tree; ft.color = light.Mean(); ft.exact = false; ft.minY = s.lo.y; ft.maxY = s.hi.y;
            out.trees.push_back(ft);
            for (uint32_t i : t.own) out.gone[i] = 1;
            for (uint32_t i : t.wood) out.gone[i] = 1;
        }
    }
    for (uint32_t i : strays) {              // twigs of a neighbour that has been replaced
        if (stop) return false;
        for (size_t k = before; k < out.trees.size() && !out.gone[i]; ++k) if (inside(mid[i], out.trees[k])) out.gone[i] = 1;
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
