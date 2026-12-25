#include "openings.h"
#include <math.h>
#include <algorithm>
#include <unordered_map>

namespace g2r {
namespace {
float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Local(const Opening& o, const float* p, float* q) {
    const float d[3] = {p[0] - o.at[0], p[1] - o.at[1], p[2] - o.at[2]};
    q[0] = Dot(d, o.x); q[1] = Dot(d, o.y); q[2] = Dot(d, o.z);
}
bool Near(const Opening& o, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c) {   // could its box touch the triangle?
    const float r = o.halfW + o.halfH + kThickestWall;
    for (int k = 0; k < 3; ++k)
        if ((std::min)({a.pos[k], b.pos[k], c.pos[k]}) > o.at[k] + r || (std::max)({a.pos[k], b.pos[k], c.pos[k]}) < o.at[k] - r) return false;
    return true;
}
bool Facing(const Opening& o, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c) {   // a wall, not a floor or a beam's side
    float e[3], f[3];
    for (int k = 0; k < 3; ++k) { e[k] = b.pos[k] - a.pos[k]; f[k] = c.pos[k] - a.pos[k]; }
    const float n[3] = {e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]}, l = sqrtf(Dot(n, n));
    return l > 1e-3f && fabsf(Dot(n, o.z)) > 0.6f * l;
}
bool Seen(const Opening& o, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c) {   // from its side: the level is drawn with what turns clockwise left out
    float e[3], f[3];
    for (int k = 0; k < 3; ++k) { e[k] = b.pos[k] - a.pos[k]; f[k] = c.pos[k] - a.pos[k]; }
    const float n[3] = {e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]};
    return Dot(n, o.z) > 0;
}
WorldVertex Mix(const WorldVertex& a, const WorldVertex& b, float t) {
    WorldVertex r = a;
    for (int k = 0; k < 3; ++k) { r.pos[k] += (b.pos[k] - a.pos[k]) * t; r.nrm[k] += (b.nrm[k] - a.nrm[k]) * t; }
    for (int k = 0; k < 2; ++k) { r.uv[k] += (b.uv[k] - a.uv[k]) * t; r.lmuv[k] += (b.lmuv[k] - a.lmuv[k]) * t; }
    r.color = 0;
    for (int s = 0; s < 32; s += 8) { const float x = (float)(a.color >> s & 255), y = (float)(b.color >> s & 255); r.color |= (uint32_t)(x + (y - x) * t + 0.5f) << s; }
    return r;
}
using Poly = std::vector<WorldVertex>;
// The parts of p on the two sides of the plane axis = at, in the opening's own directions
void Split(const Opening& o, const Poly& p, int axis, float at, Poly* below, Poly* above) {
    below->clear(); above->clear();
    for (size_t i = 0; i < p.size(); ++i) {
        const WorldVertex &a = p[i], &b = p[(i + 1) % p.size()];
        float qa[3], qb[3];
        Local(o, a.pos, qa); Local(o, b.pos, qb);
        const float da = qa[axis] - at, db = qb[axis] - at;
        if (da <= 0) below->push_back(a);
        if (da >= 0) above->push_back(a);
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) { const WorldVertex m = Mix(a, b, da / (da - db)); below->push_back(m); above->push_back(m); }
    }
    if (below->size() < 3) below->clear();
    if (above->size() < 3) above->clear();
}
float Area(const Poly& p) {
    float s[3] = {};
    for (size_t i = 1; i + 1 < p.size(); ++i) {
        float e[3], f[3];
        for (int k = 0; k < 3; ++k) { e[k] = p[i].pos[k] - p[0].pos[k]; f[k] = p[i + 1].pos[k] - p[0].pos[k]; }
        s[0] += e[1] * f[2] - e[2] * f[1]; s[1] += e[2] * f[0] - e[0] * f[2]; s[2] += e[0] * f[1] - e[1] * f[0];
    }
    return 0.5f * sqrtf(Dot(s, s));
}
// What is left of p outside the opening's box; false: nothing of it lies inside
bool Outside(const Opening& o, const Poly& p, std::vector<Poly>* left, Poly* hole) {
    Poly in = p, below, above;
    std::vector<Poly> rest;
    const float edge[3][2] = {{-o.halfW, o.halfW}, {-o.halfH, o.halfH}, {o.front - 2, o.depth + 2}};
    for (int axis = 0; axis < 3; ++axis) {
        Split(o, in, axis, edge[axis][0], &below, &above);
        if (above.empty()) return false;
        if (!below.empty()) rest.push_back(below);
        in = above;
        Split(o, in, axis, edge[axis][1], &below, &above);
        if (below.empty()) return false;
        if (!above.empty()) rest.push_back(above);
        in = below;
    }
    if (Area(in) < 0.5f) return false;
    for (Poly& r : rest) if (Area(r) > 0.01f) left->push_back(std::move(r));
    *hole = std::move(in);
    return true;
}
// Which openings could touch a triangle: by squares of the ground, as a level has hundreds of thousands of triangles
struct Places {
    static constexpr float kCell = 1000;
    std::unordered_map<uint64_t, std::vector<uint32_t>> at;
    static uint64_t Key(int x, int z) { return (uint64_t)(uint32_t)x << 32 | (uint32_t)z; }
    static int Cell(float v) { return (int)floorf(v / kCell); }
    Places(const Opening* o, uint32_t n, float reach = kThickestWall) {
        for (uint32_t i = 0; i < n; ++i) {
            const float r = o[i].halfW + o[i].halfH + reach;
            for (int x = Cell(o[i].at[0] - r); x <= Cell(o[i].at[0] + r); ++x) for (int z = Cell(o[i].at[2] - r); z <= Cell(o[i].at[2] + r); ++z) at[Key(x, z)].push_back(i);
        }
    }
    void Of(const WorldVertex& a, const WorldVertex& b, const WorldVertex& c, std::vector<uint32_t>* out) const {
        out->clear();
        for (const WorldVertex* p : {&a, &b, &c}) if (!(fabsf(p->pos[0]) < 1e6f && fabsf(p->pos[2]) < 1e6f)) return;
        const int x0 = Cell((std::min)({a.pos[0], b.pos[0], c.pos[0]})), x1 = Cell((std::max)({a.pos[0], b.pos[0], c.pos[0]}));
        const int z0 = Cell((std::min)({a.pos[2], b.pos[2], c.pos[2]})), z1 = Cell((std::max)({a.pos[2], b.pos[2], c.pos[2]}));
        for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
            auto k = at.find(Key(x, z));
            if (k != at.end()) out->insert(out->end(), k->second.begin(), k->second.end());
        }
        if (x0 != x1 || z0 != z1) { std::sort(out->begin(), out->end()); out->erase(std::unique(out->begin(), out->end()), out->end()); }
    }
};
}  // namespace

void MeasureOpenings(const WorldVertex* v, const uint32_t* idx, uint32_t ni, Opening* o, uint32_t n) {
    const Places places(o, n);
    std::vector<std::vector<float>> hits(n);
    std::vector<uint32_t> here;
    for (uint32_t i = 0; i + 2 < ni; i += 3) {
        const WorldVertex &a = v[idx[i]], &b = v[idx[i + 1]], &c = v[idx[i + 2]];
        places.Of(a, b, c, &here);
        for (uint32_t k : here) {
            const Opening& w = o[k];
            if (!Near(w, a, b, c) || !Facing(w, a, b, c)) continue;
            float p[3], q[3], r[3];
            Local(w, a.pos, p); Local(w, b.pos, q); Local(w, c.pos, r);
            const float det = (q[0] - p[0]) * (r[1] - p[1]) - (r[0] - p[0]) * (q[1] - p[1]);
            if (fabsf(det) < 1e-3f) continue;
            for (float x : {-0.97f, 0.0f, 0.97f}) for (float y : {-0.97f, 0.0f, 0.97f}) {
                const float X = x * w.halfW - p[0], Y = y * w.halfH - p[1];
                const float s = (X * (r[1] - p[1]) - (r[0] - p[0]) * Y) / det, t = ((q[0] - p[0]) * Y - X * (q[1] - p[1])) / det;
                if (s < 0 || t < 0 || s + t > 1) continue;
                const float z = p[2] + s * (q[2] - p[2]) + t * (r[2] - p[2]);
                if (z > -20 && z < kThickestWall) hits[k].push_back(z);
            }
        }
    }
    for (uint32_t k = 0; k < n; ++k) {
        Opening& w = o[k];
        std::vector<float>& hit = hits[k];
        w.front = 0; w.depth = -1;
        if (hit.empty()) continue;
        std::sort(hit.begin(), hit.end());
        w.front = hit.front(); w.depth = hit.back();
    }
}

namespace {
constexpr float kSky = 1200;             // a ray that meets nothing for so long has left the house
constexpr int kSkyRays = 15;
struct Eye { float at[3], dir[kSkyRays][3]; uint32_t blocked = 0; };
Eye EyeAt(const Opening& o, float along, float way) {     // looks out of the wall and upwards
    Eye e;
    for (int k = 0; k < 3; ++k) e.at[k] = o.at[k] + o.z[k] * (along + 8 * way);
    int n = 0;
    for (float side : {-0.8f, -0.4f, 0.0f, 0.4f, 0.8f}) for (float up : {0.35f, 0.8f, 1.4f}) {
        float* d = e.dir[n++];
        for (int k = 0; k < 3; ++k) d[k] = o.z[k] * way + o.x[k] * side + (k == 1 ? up : 0);
        const float l = sqrtf(Dot(d, d));
        for (int k = 0; k < 3; ++k) d[k] /= l;
    }
    return e;
}
void Look(Eye* e, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c) {
    if (e->blocked == (1u << kSkyRays) - 1 || (std::max)({a.pos[1], b.pos[1], c.pos[1]}) < e->at[1]) return;
    float s[3], f[3], g[3], q[3];
    for (int k = 0; k < 3; ++k) {
        if ((std::min)({a.pos[k], b.pos[k], c.pos[k]}) > e->at[k] + kSky || (std::max)({a.pos[k], b.pos[k], c.pos[k]}) < e->at[k] - kSky) return;
        s[k] = e->at[k] - a.pos[k]; f[k] = b.pos[k] - a.pos[k]; g[k] = c.pos[k] - a.pos[k];
    }
    q[0] = s[1] * f[2] - s[2] * f[1]; q[1] = s[2] * f[0] - s[0] * f[2]; q[2] = s[0] * f[1] - s[1] * f[0];
    const float far_ = Dot(g, q);
    for (int i = 0; i < kSkyRays; ++i) {
        if (e->blocked >> i & 1) continue;
        const float* d = e->dir[i];
        const float h[3] = {d[1] * g[2] - d[2] * g[1], d[2] * g[0] - d[0] * g[2], d[0] * g[1] - d[1] * g[0]}, det = Dot(f, h);
        if (fabsf(det) < 1e-6f) continue;
        const float u = Dot(s, h) / det, w = Dot(d, q) / det, t = far_ / det;
        if (u >= 0 && w >= 0 && u + w <= 1 && t > 3 && t < kSky) e->blocked |= 1u << i;
    }
}
bool Room(const Eye& e) { int n = 0; for (int i = 0; i < kSkyRays; ++i) n += e.blocked >> i & 1; return n >= kSkyRays - 1; }
}  // namespace

std::vector<OpeningEnds> EndsOf(const WorldVertex* v, const uint32_t* idx, uint32_t ni, const Opening* o, uint32_t n) {
    std::vector<OpeningEnds> r(n, OpeningEnds{});
    struct Layer { float z; uint32_t light; int sample; };
    std::vector<std::vector<Layer>> hits(n);
    std::vector<uint32_t> here;
    const Places places(o, n);
    for (uint32_t i = 0; i + 2 < ni; i += 3) {
        const WorldVertex &a = v[idx[i]], &b = v[idx[i + 1]], &c = v[idx[i + 2]];
        places.Of(a, b, c, &here);
        for (uint32_t k : here) {
            if (!Near(o[k], a, b, c) || !Facing(o[k], a, b, c)) continue;
            float p[3], q[3], s[3];
            Local(o[k], a.pos, p); Local(o[k], b.pos, q); Local(o[k], c.pos, s);
            const float det = (q[0] - p[0]) * (s[1] - p[1]) - (s[0] - p[0]) * (q[1] - p[1]);
            if (fabsf(det) < 1e-3f) continue;
            for (int m = 0; m < 9; ++m) {
                const float X = (m % 3 - 1) * 0.97f * o[k].halfW - p[0], Y = (m / 3 - 1) * 0.97f * o[k].halfH - p[1];
                const float e = (X * (s[1] - p[1]) - (s[0] - p[0]) * Y) / det, f = ((q[0] - p[0]) * Y - X * (q[1] - p[1])) / det;
                if (e < -1e-5f || f < -1e-5f || e + f > 1 + 1e-5f) continue;
                const float z = p[2] + e * (q[2] - p[2]) + f * (s[2] - p[2]);
                if (z > -20 && z < kThickestWall) hits[k].push_back({z, a.color & 255, m});
            }
        }
    }
    std::vector<Eye> eyes(2 * (size_t)n);
    for (uint32_t k = 0; k < n; ++k) {
        std::vector<Layer>& h = hits[k];
        std::sort(h.begin(), h.end(), [](const Layer& a, const Layer& b) { return a.z > b.z; });
        const float front = h.empty() ? 0 : h.back().z;
        for (const Layer& l : h) {                        // the last layer that lies behind nearly all of the pane
            if (l.z - front < 8) break;
            uint32_t seen = 0;
            for (const Layer& x : h) if (fabsf(x.z - l.z) < 8) seen |= 1u << x.sample;
            int count = 0;
            for (int m = 0; m < 9; ++m) count += seen >> m & 1;
            if (count >= 7) { r[k].bare = true; r[k].end = l.z; r[k].light = l.light; break; }
        }
        for (uint32_t j = 0; j < n && r[k].bare; ++j) {
            if (j == k || Dot(o[k].z, o[j].z) > -0.9f) continue;
            float q[3];
            Local(o[k], o[j].at, q);
            if (q[2] > -5 && q[2] < kThickestWall + 20 && q[0] * q[0] + q[1] * q[1] < 70 * 70) r[k].bare = false;
        }
        eyes[2 * (size_t)k] = EyeAt(o[k], 0, -1);
        eyes[2 * (size_t)k + 1] = EyeAt(o[k], r[k].end, 1);
    }
    const Places far_(o, n, kSky);
    for (uint32_t i = 0; i + 2 < ni; i += 3) {
        const WorldVertex &a = v[idx[i]], &b = v[idx[i + 1]], &c = v[idx[i + 2]];
        far_.Of(a, b, c, &here);
        for (uint32_t k : here) { Look(&eyes[2 * (size_t)k], a, b, c); if (r[k].bare) Look(&eyes[2 * (size_t)k + 1], a, b, c); }
    }
    for (uint32_t k = 0; k < n; ++k) { r[k].roomHere = Room(eyes[2 * (size_t)k]); r[k].roomThere = r[k].bare && Room(eyes[2 * (size_t)k + 1]); }
    return r;
}

void PairOpenings(Opening* o, uint32_t n) {
    std::vector<uint8_t> done(n, 0);
    for (uint32_t a = 0; a < n; ++a) for (uint32_t b = a + 1; b < n && !done[a]; ++b) {
        if (done[b] || o[a].depth < o[a].front || o[b].depth < o[b].front || Dot(o[a].z, o[b].z) > -0.9f) continue;
        float q[3];
        Local(o[a], o[b].at, q);
        if (q[2] < 0 || q[2] > kThickestWall + 20 || fabsf(q[0]) > 60 || fabsf(q[1]) > 60) continue;
        o[a].depth = (std::max)(o[a].front, q[2] / 2);
        o[b].depth = (std::max)(o[b].front, q[2] / 2);
        done[a] = done[b] = 1;
    }
}

void CutOpenings(const WorldVertex* v, uint32_t nv, const uint32_t* idx, uint32_t ni, const WorldGroup* g, uint32_t ng, const Opening* o, uint32_t n, CutLevel* out, bool ownSide, const uint8_t* leave) {
    *out = CutLevel();
    out->idx.reserve(ni + 4096);
    std::vector<uint8_t> lined(n, 0);
    for (uint32_t j = 0; j < n; ++j) lined[j] = o[j].depth - o[j].front < 0.5f;   // one layer: nothing to line
    const Places places(o, n);
    std::vector<uint32_t> here;
    auto put = [&](const Poly& p) {
        const uint32_t at = nv + (uint32_t)out->vtx.size();
        out->vtx.insert(out->vtx.end(), p.begin(), p.end());
        for (uint32_t i = 1; i + 1 < p.size(); ++i) { out->idx.push_back(at); out->idx.push_back(at + i); out->idx.push_back(at + i + 1); }
    };
    for (uint32_t k = 0; k < ng; ++k) {
        WorldGroup w = g[k];
        w.firstIndex = (uint32_t)out->idx.size();
        for (uint32_t i = g[k].firstIndex; i + 2 < g[k].firstIndex + g[k].indexCount && i + 2 < ni; i += 3) {
            const WorldVertex &a = v[idx[i]], &b = v[idx[i + 1]], &c = v[idx[i + 2]];
            std::vector<Poly> parts;
            bool whole = true;
            places.Of(a, b, c, &here);
            for (uint32_t j : here) {
                if (o[j].depth < o[j].front || a.tree || !Near(o[j], a, b, c) || !Facing(o[j], a, b, c) || (ownSide && !Seen(o[j], a, b, c))) continue;
                if (leave && leave[k]) {
                    std::vector<Poly> rest;
                    Poly hole;
                    if (!Outside(o[j], {a, b, c}, &rest, &hole)) continue;
                    ++out->spared;
                    break;
                }
                if (whole) { parts.push_back({a, b, c}); }
                std::vector<Poly> left;
                bool any = false;
                for (const Poly& p : parts) {
                    Poly hole;
                    if (!Outside(o[j], p, &left, &hole)) { left.push_back(p); continue; }
                    any = true;
                    if (lined[j]) continue;
                    // the opening's four sides, in this wall's material: its picture goes on around the corner
                    float q[3][3], gu[2] = {}, gv[2] = {};
                    Local(o[j], a.pos, q[0]); Local(o[j], b.pos, q[1]); Local(o[j], c.pos, q[2]);
                    const float det = (q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[2][0] - q[0][0]) * (q[1][1] - q[0][1]);
                    if (fabsf(det) < 1e-3f) continue;
                    lined[j] = 1;
                    ++out->lined;
                    for (int m = 0; m < 2; ++m) {
                        const float e = b.uv[m] - a.uv[m], f = c.uv[m] - a.uv[m];
                        gu[m] = (e * (q[2][1] - q[0][1]) - f * (q[1][1] - q[0][1])) / det;
                        gv[m] = (f * (q[1][0] - q[0][0]) - e * (q[2][0] - q[0][0])) / det;
                    }
                    const float W = o[j].halfW, H = o[j].halfH, z[2] = {o[j].front, o[j].depth};
                    const float corner[5][2] = {{-W, -H}, {W, -H}, {W, H}, {-W, H}, {-W, -H}};
                    for (int s = 0; s < 4; ++s) {
                        Poly side;
                        const float in[2] = {s == 1 ? -1.0f : s == 3 ? 1.0f : 0.0f, s == 0 ? 1.0f : s == 2 ? -1.0f : 0.0f};   // to the middle
                        for (int e = 0; e < 4; ++e) {
                            const float* at = corner[s + (e == 1 || e == 2)];
                            const float deep = z[e >= 2];
                            WorldVertex x = hole[0];
                            const float along = deep - z[0], u = at[0] - in[0] * along, t = at[1] - in[1] * along;   // as if it were folded out into the wall
                            for (int m = 0; m < 3; ++m) {
                                x.pos[m] = o[j].at[m] + o[j].x[m] * at[0] + o[j].y[m] * at[1] + o[j].z[m] * deep;
                                x.nrm[m] = o[j].x[m] * in[0] + o[j].y[m] * in[1];
                            }
                            for (int m = 0; m < 2; ++m) x.uv[m] = a.uv[m] + gu[m] * (u - q[0][0]) + gv[m] * (t - q[0][1]);
                            side.push_back(x);
                        }
                        put(side);
                        std::reverse(side.begin(), side.end());   // seen from either side of the pane
                        put(side);
                    }
                }
                if (any) { parts.swap(left); whole = false; }
                else if (whole) parts.clear();
            }
            if (whole) { out->idx.insert(out->idx.end(), idx + i, idx + i + 3); continue; }
            ++out->cut;
            for (const Poly& p : parts) put(p);
        }
        w.indexCount = (uint32_t)out->idx.size() - w.firstIndex;
        out->groups.push_back(w);
    }
}
}  // namespace g2r
