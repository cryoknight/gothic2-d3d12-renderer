#include "painted_windows.h"
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <tuple>
#include <vector>

namespace {
struct Pane { const char* texture; uint32_t kind; float u0, v0, u1, v1; };   // in 512ths of the picture
const Pane kPanes[] = {{"NW_CITY_RICH_WINDOW_01", WINDOW_PAINTED_RICH, 185, 112, 320, 305}, {"NW_CITY_WINDOW_03", WINDOW_PAINTED_SHUT, 120, 94, 383, 322}};
constexpr int kGrid = 8;                   // a pane is looked at in 8 x 8 places
constexpr float kBehind = 150;
constexpr float kRoomEnd = 87, kRoomLeast = 70;      // cm: tools/hd/paint.py, room(); a wall nearer than kRoomLeast is not made room for
struct Tri { const WorldVertex* c[3]; };
struct Found { uint64_t seen = 0; float at[3], x[3], y[3], n[3]; uint32_t light; const Pane* pane; };
float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Cross(const float* a, const float* b, float* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
bool Hit(const Tri& t, const float* from, const float* dir, float nearest, float farthest) {
    float e[3], f[3], h[3], s[3], q[3];
    for (int k = 0; k < 3; ++k) { e[k] = t.c[1]->pos[k] - t.c[0]->pos[k]; f[k] = t.c[2]->pos[k] - t.c[0]->pos[k]; s[k] = from[k] - t.c[0]->pos[k]; }
    Cross(dir, f, h);
    const float det = Dot(e, h);
    if (fabsf(det) < 1e-6f) return false;
    const float u = Dot(s, h) / det;
    Cross(s, e, q);
    const float w = Dot(dir, q) / det, d = Dot(f, q) / det;
    return u >= 0 && w >= 0 && u + w <= 1 && d > nearest && d < farthest;
}
}  // namespace

uint32_t PaintedKindOf(const char* texture) {
    for (const Pane& p : kPanes) {
        const size_t l = strlen(p.texture);
        size_t i = 0;
        while (i < l && toupper((unsigned char)texture[i]) == p.texture[i]) ++i;
        if (i == l && (!texture[l] || texture[l] == '.')) return p.kind;
    }
    return 0;
}

uint32_t PaintedFind(const WorldVertex* v, const uint32_t* idx, const PaintedGroup* g, uint32_t ng, WorldWindow* out, uint32_t max) {
    std::map<std::tuple<int, int, int, int, int, int>, Found> all;   // by place and direction: a pane may lie on several triangles
    for (uint32_t k = 0; k < ng; ++k) {
        const Pane* pane = nullptr;
        for (const Pane& p : kPanes) if (g[k].kind == p.kind) pane = &p;
        if (!pane) continue;
        const float r[4] = {pane->u0 / 512, pane->v0 / 512, pane->u1 / 512, pane->v1 / 512};
        for (uint32_t i = g[k].firstIndex; i + 2 < g[k].firstIndex + g[k].indexCount; i += 3) {
            const WorldVertex &a = v[idx[i]], &b = v[idx[i + 1]], &c = v[idx[i + 2]];
            const float bu = b.uv[0] - a.uv[0], bv = b.uv[1] - a.uv[1], cu = c.uv[0] - a.uv[0], cv = c.uv[1] - a.uv[1], det = bu * cv - bv * cu;
            if (fabsf(det) < 1e-9f) continue;
            float U[3], V[3], n[3], out3[3];           // cm for one picture along u and v
            for (int m = 0; m < 3; ++m) {
                const float e = b.pos[m] - a.pos[m], f = c.pos[m] - a.pos[m];
                U[m] = (e * cv - f * bv) / det; V[m] = (f * bu - e * cu) / det;
                out3[m] = a.nrm[m] + b.nrm[m] + c.nrm[m];
            }
            const float lu = sqrtf(Dot(U, U)), lv = sqrtf(Dot(V, V));
            Cross(U, V, n);
            const float ln = sqrtf(Dot(n, n));
            if (lu < 50 || lv < 50 || lu > 2000 || lv > 2000 || ln < 1) continue;
            if (V[1] > -0.97f * lv || fabsf(Dot(U, V)) > 0.08f * lu * lv) continue;   // upright, and not slanting
            const float way = Dot(n, out3) < 0 ? -1 / ln : 1 / ln;
            const float lo[2] = {(std::min)({a.uv[0], b.uv[0], c.uv[0]}), (std::min)({a.uv[1], b.uv[1], c.uv[1]})}, hi[2] = {(std::max)({a.uv[0], b.uv[0], c.uv[0]}), (std::max)({a.uv[1], b.uv[1], c.uv[1]})};
            if (hi[0] - lo[0] > 200 || hi[1] - lo[1] > 200) continue;
            for (int tu = (int)floorf(lo[0]); tu <= (int)floorf(hi[0]); ++tu) for (int tv = (int)floorf(lo[1]); tv <= (int)floorf(hi[1]); ++tv) {
                uint64_t seen = 0;
                for (int q = 0; q < kGrid * kGrid; ++q) {
                    const float x = tu + r[0] + (r[2] - r[0]) * (0.02f + 0.96f * (q % kGrid) / (kGrid - 1)) - a.uv[0], y = tv + r[1] + (r[3] - r[1]) * (0.02f + 0.96f * (q / kGrid) / (kGrid - 1)) - a.uv[1];
                    const float s = (x * cv - y * cu) / det, t = (y * bu - x * bv) / det;
                    if (s >= -1e-4f && t >= -1e-4f && s + t <= 1 + 1e-4f) seen |= 1ull << q;
                }
                if (!seen) continue;
                float at[3];
                const float mu = tu + (r[0] + r[2]) / 2 - a.uv[0], mv = tv + (r[1] + r[3]) / 2 - a.uv[1];
                for (int m = 0; m < 3; ++m) at[m] = a.pos[m] + U[m] * mu + V[m] * mv;
                Found& f = all[{(int)floorf(at[0] / 10 + 0.5f), (int)floorf(at[1] / 10 + 0.5f), (int)floorf(at[2] / 10 + 0.5f), (int)floorf(n[0] * way * 4 + 0.5f), (int)floorf(n[2] * way * 4 + 0.5f), (int)pane->kind}];
                if (!f.seen) {
                    f.pane = pane;
                    f.light = a.color & 255;
                    memcpy(f.at, at, 12);
                    for (int m = 0; m < 3; ++m) { f.x[m] = U[m] * (r[2] - r[0]) / 2; f.y[m] = -V[m] * (r[3] - r[1]) / 2; f.n[m] = n[m] * way; }
                }
                f.seen |= seen;
            }
        }
    }
    uint32_t count = 0;
    std::vector<Found> whole;
    for (auto& k : all) if (k.second.seen == ~0ull) whole.push_back(k.second);
    std::vector<uint8_t> wall(whole.size(), 0);
    std::vector<float> free_(whole.size(), kRoomEnd + 3);     // how far in the small room meets nothing
    // by squares of the ground: a level has hundreds of thousands of triangles
    auto cell = [](float v) { return (int)floorf(v / 1000); };
    std::map<std::pair<int, int>, std::vector<size_t>> near;
    for (size_t j = 0; j < whole.size(); ++j)
        for (int x = cell(whole[j].at[0] - kBehind); x <= cell(whole[j].at[0] + kBehind); ++x) for (int z = cell(whole[j].at[2] - kBehind); z <= cell(whole[j].at[2] + kBehind); ++z) near[{x, z}].push_back(j);
    if (!whole.empty())
        for (uint32_t k = 0; k < ng; ++k) for (uint32_t i = g[k].firstIndex; i + 2 < g[k].firstIndex + g[k].indexCount; i += 3) {
            const Tri t = {{&v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]]}};
            bool sane = true;
            for (const WorldVertex* p : t.c) sane = sane && fabsf(p->pos[0]) < 1e6f && fabsf(p->pos[2]) < 1e6f;
            if (!sane) continue;
            const int x0 = cell((std::min)({t.c[0]->pos[0], t.c[1]->pos[0], t.c[2]->pos[0]})), x1 = cell((std::max)({t.c[0]->pos[0], t.c[1]->pos[0], t.c[2]->pos[0]}));
            const int z0 = cell((std::min)({t.c[0]->pos[2], t.c[1]->pos[2], t.c[2]->pos[2]})), z1 = cell((std::max)({t.c[0]->pos[2], t.c[1]->pos[2], t.c[2]->pos[2]}));
            for (int x = x0; x <= x1; ++x) for (int z = z0; z <= z1; ++z) {
                auto here = near.find({x, z});
                if (here == near.end()) continue;
                for (size_t j : here->second) {
                if (wall[j]) continue;
                const Found& f = whole[j];
                bool near_ = true;
                for (int m = 0; m < 3; ++m) near_ = near_ && (std::min)({t.c[0]->pos[m], t.c[1]->pos[m], t.c[2]->pos[m]}) < f.at[m] + kBehind && (std::max)({t.c[0]->pos[m], t.c[1]->pos[m], t.c[2]->pos[m]}) > f.at[m] - kBehind;
                const float in[3] = {-f.n[0], -f.n[1], -f.n[2]};
                if (!near_) continue;
                if (Hit(t, f.at, in, 3, kBehind)) { wall[j] = 1; continue; }
                const float rx = (G2PaintedHalf(f.pane->kind, 0) + 8) / G2PaintedHalf(f.pane->kind, 0) * 0.98f, ry = (G2PaintedHalf(f.pane->kind, 1) + 8) / G2PaintedHalf(f.pane->kind, 1) * 0.98f;
                for (int q = 0; q < 25; ++q) {
                    float from[3];
                    for (int m = 0; m < 3; ++m) from[m] = f.at[m] + f.x[m] * rx * (q % 5 - 2) / 2 + f.y[m] * ry * (q / 5 - 2) / 2;
                    while (free_[j] > kRoomLeast && Hit(t, from, in, kRoomLeast, free_[j])) free_[j] -= 1;
                }
                }
            }
        }
    for (size_t j = 0; j < whole.size() && count < max; ++j) {
        const Found& f = whole[j];
        const float half[2] = {G2PaintedHalf(f.pane->kind, 0), G2PaintedHalf(f.pane->kind, 1)};
        WorldWindow& w = out[count];
        w = WorldWindow();
        w.kind = f.pane->kind | (wall[j] ? 0u : (uint32_t)WINDOW_ROOM);
        w.id = count++ << 1 | 1;                                  // odd: no object of the game has such an address
        w.light = f.light;
        for (int m = 0; m < 3; ++m) { w.world[m] = f.x[m] / half[0]; w.world[3 + m] = f.y[m] / half[1]; w.world[6 + m] = -f.n[m]; w.world[9 + m] = f.at[m]; }
        if (!wall[j] && free_[j] < kRoomEnd + 3) for (int m = 0; m < 3; ++m) w.world[6 + m] *= (free_[j] - 3) / kRoomEnd;   // flatter by a little: else the inner wall and the room's flicker through each other
    }
    return count;
}
