#include "towers.h"
#include <math.h>
#include <string.h>
#include <algorithm>

namespace g2r {
namespace {
constexpr float kPi = 3.14159265358979f, kFade = 200;   // cm: beyond a ring's `out` the ground and other buildings go along less and less
constexpr float kFlat = 0.4f, kLong = 250, kShort = 40;  // cm: how far an edge may be off its curve; the longest edge near a tower; what is shorter stays whole
constexpr float kFlatOff = 3, kShortOff = 90, kNear = 60;   // the same for what is not the outside wall (the ground, floors), and how near to it counts as the wall
constexpr float kFlatRoom = 1.5f, kShortRoom = 12, kBehind = 15, kRim = 40, kPast = 60;  // rooms: how far off; what stays whole; how far behind the round wall they end at the old corners (the walls are up to 13 cm off the profile above); over how far beyond the old wall that fades
constexpr int kDeep = 12;                               // halvings of a triangle, at most
// Measured in the level files. All are regular: eight sides, opposite ones equally far from the axis within a few cm.
const Tower kTowers[] = {
    // Khorinis: Xardas' tower, its stair tower; the tower by the big farm, its stair tower
    {29890.3f, -15577.4f, 44.508f, 150, 13, {{4250, 917, 20}, {5350, 804, 20}, {6150, 718, 20}, {6600, 667, 100}, {7090, 616, 220}, {7150, 683, 220}, {7250, 746, 220}, {7350, 785, 220}, {7580, 785, 220},
        {7620, 600, 220}, {8300, 565, 220}, {8680, 497, 220}, {8960, 592, 220}}},
    {30922.5f, -14553.4f, 2.912f, 60, 12, {{4300, 680, 20}, {5000, 605, 20}, {6000, 480, 60}, {6150, 498, 60}, {6250, 467, 60}, {6290, 370, 60}, {6900, 314, 60}, {7050, 367, 60}, {7170, 369, 60}, {7230, 250, 60},
        {7450, 196, 60}, {7700, 140, 60}}},
    {67698.4f, -21801.5f, 13.524f, 60, 1, {{4000, 476, 20}}},
    {68049.9f, -21230.0f, 35.894f, 36, 1, {{4000, 256.5f, 20}}},
    // Valley of Mines: Xardas' old tower and its stair tower
    {-12275.3f, -34206.2f, 32.870f, 150, 16, {{2000, 940, 20}, {2950, 815, 20}, {3500, 752, 20}, {4000, 700, 20}, {4700, 623, 220}, {4800, 623, 220}, {4850, 689, 220}, {4950, 752, 220}, {5050, 785, 220}, {5290, 785, 220},
        {5340, 582, 220}, {6000, 565, 220}, {6350, 501, 220}, {6600, 590, 220}, {6700, 425, 220}, {7250, 304, 220}}},
    {-10856.1f, -34506.3f, 36.497f, 60, 13, {{2400, 635, 20}, {3445, 510, 20}, {3640, 470, 60}, {3700, 480, 60}, {3800, 495, 60}, {3930, 489, 60}, {3970, 362, 60}, {4630, 311, 60}, {4700, 349, 60}, {4800, 370, 60},
        {4860, 258, 60}, {5100, 206, 60}, {5300, 39, 60}}},
    // Jharkendar: the bandits' tower, its stair tower and the one beside it
    {-32809.7f, 7944.4f, 44.447f, 46, 1, {{-150, 438.5f, 20}}},
    {-33243.2f, 8387.3f, 21.805f, 30, 1, {{-150, 236.5f, 20}}},
    {-32533.8f, 9141.5f, 41.469f, 46, 1, {{-300, 429, 20}}},
};

void RingAt(const Tower& t, float y, float* side, float* out) {
    int k = 0;
    while (k + 1 < t.rings && t.ring[k + 1].y <= y) ++k;
    const TowerRing &a = t.ring[k], &b = t.ring[(std::min)(k + 1, t.rings - 1)];
    const float s = b.y > a.y ? (std::min)(1.0f, (std::max)(0.0f, (y - a.y) / (b.y - a.y))) : 0;
    *side = a.side + (b.side - a.side) * s;
    *out = a.out + (b.out - a.out) * s;
}
float FromMiddle(const Tower& t, float dx, float dz) {   // the angle from the nearest side's middle, -22.5 .. 22.5 degrees
    const float a = atan2f(dz, dx) - t.turn * (kPi / 180);
    return a - (kPi / 4) * floorf(a / (kPi / 4) + 0.5f);
}
// How much of the way to the circle: all of it at the outside, none where the rooms begin and none far out
float Share(const Tower& t, float side, float y) {
    float a, out;
    RingAt(t, y, &a, &out);
    const float in = a - t.wall * 0.2f;
    if (side < in) return (std::max)(0.0f, 1 - (in - side) / (t.wall * 0.8f));
    return side <= a + out ? 1.0f : (std::max)(0.0f, 1 - (side - a - out) / kFade);
}
float Reach(const Tower& t) {
    float r = 0;
    for (int k = 0; k < t.rings; ++k) r = (std::max)(r, t.ring[k].side + t.ring[k].out);
    return (r + kFade) * 1.09f;
}
struct Work {
    const WorldVertex* v; uint32_t nv;
    const std::vector<Tower>& towers;
    std::vector<WorldVertex>& more;
    bool room = false;                                       // the group at hand is one
    WorldVertex At(uint32_t i) const { return i < nv ? v[i] : more[i - nv]; }
    void Move(float p[3]) const {
        if (room) RoomMove(towers, p);
        else for (const Tower& t : towers) TowerMove(t, p);
    }
    // Whether an edge must be halved: by its ends alone, so that both triangles at it do the same
    bool Halve(const float a[3], const float b[3]) const {
        const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (len < (room ? kShortRoom * kShortRoom : kShort * kShort)) return false;             // where two sides' shares meet, the ground has a crease that no number of pieces follows
        bool near_ = false, wall = false;
        for (const Tower& t : towers) {
            const float ax = a[0] - t.x, az = a[2] - t.z, bx = b[0] - t.x, bz = b[2] - t.z, r = Reach(t);
            const float dx = bx - ax, dz = bz - az, l = dx * dx + dz * dz, s = l > 0 ? (std::min)(1.0f, (std::max)(0.0f, -(ax * dx + az * dz) / l)) : 0;
            const float x = ax + dx * s, z = az + dz * s;
            if (x * x + z * z >= r * r) continue;
            near_ = true;
            float sa, sb, out;
            RingAt(t, a[1], &sa, &out); RingAt(t, b[1], &sb, &out);
            wall = wall || (fabsf(sqrtf(ax * ax + az * az) * cosf(FromMiddle(t, ax, az)) - sa) < kNear && fabsf(sqrtf(bx * bx + bz * bz) * cosf(FromMiddle(t, bx, bz)) - sb) < kNear);
        }
        if (!near_ || (!wall && !room && len < kShortOff * kShortOff)) return false;
        const float flat = room ? kFlatRoom : wall ? kFlat : kFlatOff;
        if (!room && len > kLong * kLong) return true;       // what is not drawn in of a room stays as it is
        const int steps = room ? 32 : 8;
        float ma[3] = {a[0], a[1], a[2]}, mb[3] = {b[0], b[1], b[2]};
        Move(ma); Move(mb);
        for (int i = 1; i < steps; ++i) {
            const float s = i / (float)steps;
            float p[3] = {a[0] + d[0] * s, a[1] + d[1] * s, a[2] + d[2] * s};
            Move(p);
            const float x = p[0] - (ma[0] + (mb[0] - ma[0]) * s), z = p[2] - (ma[2] + (mb[2] - ma[2]) * s);
            if (x * x + z * z > flat * flat) return true;
        }
        return false;
    }
};
bool Before(const float a[3], const float b[3]) { for (int k = 0; k < 3; ++k) if (a[k] != b[k]) return a[k] < b[k]; return false; }
WorldVertex Middle(const WorldVertex& a, const WorldVertex& b) {
    WorldVertex m = a;
    for (int k = 0; k < 3; ++k) { m.pos[k] = (a.pos[k] + b.pos[k]) * 0.5f; m.nrm[k] = (a.nrm[k] + b.nrm[k]) * 0.5f; }
    for (int k = 0; k < 2; ++k) { m.uv[k] = (a.uv[k] + b.uv[k]) * 0.5f; m.lmuv[k] = (a.lmuv[k] + b.lmuv[k]) * 0.5f; }
    m.color = 0;
    for (int s = 0; s < 32; s += 8) m.color |= ((((a.color >> s) & 255) + ((b.color >> s) & 255) + 1) >> 1) << s;
    return m;
}
}  // namespace

void TowerMove(const Tower& t, float p[3]) {
    const float dx = p[0] - t.x, dz = p[2] - t.z, r = sqrtf(dx * dx + dz * dz);
    if (r < 1) return;
    const float c = cosf(FromMiddle(t, dx, dz)), by = Share(t, r * c, p[1]) * (1 - c), k = 1 - by;
    if (by <= 0) return;                     // to the last bit: what is far off is not made anew
    p[0] = t.x + dx * k; p[2] = t.z + dz * k;
}

void RoomMove(const std::vector<Tower>& towers, float p[3]) {
    for (const Tower& t : towers) {
        const float dx = p[0] - t.x, dz = p[2] - t.z, r = sqrtf(dx * dx + dz * dz);
        float a, out;
        RingAt(t, p[1], &a, &out);
        if (r <= a - kRim || r > a * 1.09f + kPast || p[1] < t.ring[0].y - kPast) continue;
        const float c = cosf(FromMiddle(t, dx, dz)), side = r * c;
        float end = a - (std::min)(kBehind, (a / c - a) * 0.5f);   // the middle of a side, where doors and windows are, stays
        if (side <= a) end += (side - end) * (std::min)(1.0f, (std::max)(0.0f, (side - a + kRim) / (kRim - kBehind)));   // on the old wall itself, at an opening's rim: where that goes
        if (r <= end) continue;
        // Not what lies outside the old wall as well (a passage to the next tower), nor what the next tower hides
        float share = (std::min)(1.0f, (std::max)(0.0f, 1 - (r * c - a) / kPast));
        for (const Tower& o : towers) {
            if (&o == &t) continue;
            float b, more;
            RingAt(o, p[1], &b, &more);
            const float x = p[0] - o.x, z = p[2] - o.z;
            share *= (std::min)(1.0f, (std::max)(0.0f, 1 - (b - sqrtf(x * x + z * z)) / kPast));
        }
        if (share <= 0) continue;
        const float k = 1 - share * (r - end) / r;
        p[0] = t.x + dx * k; p[2] = t.z + dz * k;
    }
}

std::vector<Tower> TowersIn(const WorldVertex* v, uint32_t nv) {
    std::vector<Tower> found;
    for (const Tower& t : kTowers) {
        uint32_t corners = 0;
        const float r = Reach(t);
        for (uint32_t i = 0; i < nv; ++i) {
            const float dx = v[i].pos[0] - t.x, dz = v[i].pos[2] - t.z;
            if (fabsf(dx) > r || fabsf(dz) > r || v[i].pos[1] < t.ring[0].y - 100) continue;
            const float f = FromMiddle(t, dx, dz);
            if (fabsf(f) < kPi / 8 - 0.035f) continue;
            float side, out;
            RingAt(t, v[i].pos[1], &side, &out);
            corners += fabsf(sqrtf(dx * dx + dz * dz) * cosf(f) - side) < 15;
        }
        if (corners >= 10) found.push_back(t);
    }
    return found;
}

uint32_t RoundTowers(const WorldVertex* v, uint32_t nv, const std::vector<Tower>& towers, const std::vector<uint8_t>& leave,
                     std::vector<WorldVertex>* more, std::vector<uint32_t>* idx, std::vector<WorldGroup>* groups) {
    if (towers.empty()) return 0;
    const std::vector<uint32_t> old = std::move(*idx);
    idx->clear();
    idx->reserve(old.size() + old.size() / 16);
    Work w = {v, nv, towers, *more};
    struct Tri { WorldVertex c[3]; int deep; };
    std::vector<Tri> todo;
    for (size_t g = 0; g < groups->size(); ++g) {
        WorldGroup& gr = (*groups)[g];
        const uint32_t from = gr.firstIndex, count = gr.indexCount;
        gr.firstIndex = (uint32_t)idx->size();
        const bool whole = g < leave.size() && leave[g] == 1;
        w.room = g < leave.size() && leave[g] == 2;
        for (uint32_t i = from; i + 2 < from + count; i += 3) {
            Tri t = {{w.At(old[i]), w.At(old[i + 1]), w.At(old[i + 2])}, 0};
            bool touched = false;
            for (int k = 0; k < 3 && !whole && !touched; ++k) {
                float p[3] = {t.c[k].pos[0], t.c[k].pos[1], t.c[k].pos[2]};
                w.Move(p);
                touched = memcmp(p, t.c[k].pos, 12) != 0 || (Before(t.c[k].pos, t.c[(k + 1) % 3].pos) ? w.Halve(t.c[k].pos, t.c[(k + 1) % 3].pos) : w.Halve(t.c[(k + 1) % 3].pos, t.c[k].pos));
            }
            if (!touched) { idx->insert(idx->end(), old.begin() + i, old.begin() + i + 3); continue; }
            // An outside wall: its direction, turned along the circle at every corner. It is seen from where its corners go round backwards.
            float e[3], f[3];
            for (int k = 0; k < 3; ++k) { e[k] = t.c[1].pos[k] - t.c[0].pos[k]; f[k] = t.c[2].pos[k] - t.c[0].pos[k]; }
            float n[3] = {e[2] * f[1] - e[1] * f[2], e[0] * f[2] - e[2] * f[0], e[1] * f[0] - e[0] * f[1]};
            const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            const Tower* wall = nullptr;
            float way = 0;
            if (l > 1e-3f && !w.room) {
                for (float& x : n) x /= l;
                const float flat = sqrtf(n[0] * n[0] + n[2] * n[2]), mid[3] = {(t.c[0].pos[0] + t.c[1].pos[0] + t.c[2].pos[0]) / 3, (t.c[0].pos[1] + t.c[1].pos[1] + t.c[2].pos[1]) / 3, (t.c[0].pos[2] + t.c[1].pos[2] + t.c[2].pos[2]) / 3};
                for (const Tower& o : towers) {
                    if (flat < 0.35f || fabsf(FromMiddle(o, n[0], n[2])) > 0.2f) continue;
                    const float dx = mid[0] - o.x, dz = mid[2] - o.z, side = (dx * n[0] + dz * n[2]) / flat, across = fabsf(dx * n[2] - dz * n[0]) / flat;
                    float a, out;
                    RingAt(o, mid[1], &a, &out);
                    if (side > a - o.wall * 0.5f && side < a + out + 20 && across < side * 0.5f) { wall = &o; way = atan2f(n[2], n[0]); }
                }
            }
            todo.assign(1, t);
            while (!todo.empty()) {
                Tri c = todo.back();
                todo.pop_back();
                int cut = -1;
                float longest = 0;
                for (int k = 0; k < 3 && c.deep < kDeep * 2; ++k) {
                    const float *a = c.c[k].pos, *b = c.c[(k + 1) % 3].pos;
                    const float len = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
                    if (len > longest && (Before(a, b) ? w.Halve(a, b) : w.Halve(b, a))) { longest = len; cut = k; }
                }
                if (cut >= 0) {
                    const WorldVertex m = Middle(c.c[cut], c.c[(cut + 1) % 3]);
                    Tri a = c, b = c;
                    a.deep = b.deep = c.deep + 1;
                    a.c[(cut + 1) % 3] = m; b.c[cut] = m;
                    todo.push_back(b); todo.push_back(a);
                    continue;
                }
                for (WorldVertex& p : c.c) {
                    if (wall) {
                        float turn = atan2f(p.pos[2] - wall->z, p.pos[0] - wall->x) - way;
                        turn -= 2 * kPi * floorf(turn / (2 * kPi) + 0.5f);
                        turn = (std::min)(kPi / 7, (std::max)(-kPi / 7, turn));
                        const float co = cosf(turn), si = sinf(turn);
                        p.nrm[0] = n[0] * co - n[2] * si; p.nrm[1] = n[1]; p.nrm[2] = n[0] * si + n[2] * co;
                    }
                    w.Move(p.pos);
                    idx->push_back(nv + (uint32_t)more->size());
                    more->push_back(p);
                }
            }
        }
        gr.indexCount = (uint32_t)idx->size() - gr.firstIndex;
    }
    return (uint32_t)((idx->size() - old.size()) / 3);
}
}  // namespace g2r
