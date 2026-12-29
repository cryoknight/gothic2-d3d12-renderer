#include "towers.h"
#include <math.h>
#include <string.h>
#include <algorithm>

namespace g2r {
namespace {
constexpr float kPi = 3.14159265358979f, kFade = 200;   // cm: beyond a ring's `out` the ground and other buildings go along less and less
constexpr float kFlat = 0.4f, kLong = 250, kShort = 40;  // cm: how far an edge may be off its curve; the longest edge near a tower; what is shorter stays whole
constexpr float kFlatOff = 3, kShortOff = 90, kNear = 60;   // the same for what is not the outside wall (the ground, floors), and how near to it counts as the wall
constexpr float kRoomGap = 4, kRimGap = 1, kEase = 0.15f, kThrough = 30;   // cm: how far a room stays behind the outside; how much of an opening's rim on it may stand out; how fast `keep` ends, per step of height; how far past the old wall, or its ledges, is a way through it
constexpr float kEighth = kPi / 4, kCorner = kPi / 8;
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
template <class T> float FromMiddle(const T& t, float dx, float dz, int* corner = nullptr) {   // the angle from the nearest side's middle, -22.5 .. 22.5 degrees; the corner on that half of the side
    const float a = atan2f(dz, dx) - t.turn * (kPi / 180), k = floorf(a / kEighth + 0.5f), f = a - kEighth * k;
    if (corner) *corner = ((int)k + (f < 0 ? 7 : 8) + 8) & 7;
    return f;
}
// The outside at the angle f (0 .. 22.5 degrees) from a side's middle, for a side at 1 from the axis that stays flat for `keep` of the way to its corner:
// from there on a circle that touches both sides. normal: how far it has turned there from the side's
float Outside(float keep, float f, float* normal = nullptr) {
    f = (std::min)(f, kCorner);
    if (normal) *normal = 0;
    if (tanf(f) <= keep * tanf(kCorner)) return 1 / cosf(f);
    const float to = keep / cosf(kCorner), g = kCorner - f, x = to * sinf(g), q = to * cosf(g) + sqrtf((std::max)(0.0f, (1 - keep) * (1 - keep) - x * x));
    if (normal) *normal = kCorner - atan2f(q * sinf(g), q * cosf(g) - to);
    return q;
}
float KeepAt(const Tower& t, int corner, float y) {
    const float at = (std::min)(Tower::kKeeps - 1.0f, (std::max)(0.0f, (y - t.ring[0].y) / Tower::kKeepStep));
    const int k = (std::min)((int)at, Tower::kKeeps - 2);
    return t.keep[corner][k] + (t.keep[corner][k + 1] - t.keep[corner][k]) * (at - k);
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
// The staircases, measured like the towers: both are the same model. 400 cm: as far as the torches on the wall reach back
const Well kWells[] = {
    {30993.6f, -14455.2f, 3.753f, 394.8f, 115.9f, 400, 118, 4245, 6262},    // Khorinis: Xardas' tower
    {-10732.6f, -34511.8f, 37.027f, 394.8f, 115.9f, 400, 118, 1935, 3986},  // Valley of Mines: his old one
};
constexpr float kWellIn = 60, kWellOut = 30, kCoreIn = 40, kWellNear = 6, kWellPatch = 12, kWellReach = 50, kWellLintel = 135, kWellTop = 1670, kWellFlat = 0.3f, kWellShort = 8, kWellFloor = 0.4f, kWellFloorShort = 10;   // cm: over how much beside the walls it fades; what else counts as the wall, and patches of it set back so far; how far out a door frame of it reaches, and a lintel; how high above its foot the top floor is; the rest as above
struct Work {
    const WorldVertex* v; uint32_t nv;
    const std::vector<Tower>& towers;
    const std::vector<Well>& wells;          // for rooms, instead of the towers
    std::vector<WorldVertex>& more;
    bool room = false;
    WorldVertex At(uint32_t i) const { return i < nv ? v[i] : more[i - nv]; }
    void Move(float p[3]) const {
        if (room) for (const Well& w : wells) WellMove(w, p);
        else for (const Tower& t : towers) TowerMove(t, p);
    }
    bool HalveRoom(const float a[3], const float b[3]) const {
        const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        for (const Well& w : wells) {
            if ((std::max)(a[1], b[1]) < w.low || (std::min)(a[1], b[1]) > w.high) continue;
            const float ax = a[0] - w.x, az = a[2] - w.z, bx = b[0] - w.x, bz = b[2] - w.z, l = d[0] * d[0] + d[2] * d[2];
            const float s = l > 0 ? (std::min)(1.0f, (std::max)(0.0f, -(ax * d[0] + az * d[2]) / l)) : 0, x = ax + d[0] * s, z = az + d[2] * s, r = (w.side + kWellOut) / cosf(kCorner);
            if (x * x + z * z >= r * r) continue;
            const float sa = hypotf(ax, az) * cosf(FromMiddle(w, ax, az)), sb = hypotf(bx, bz) * cosf(FromMiddle(w, bx, bz));
            const bool wall = (sa > w.side - kWellNear && sa < w.side + kWellPatch && sb > w.side - kWellNear && sb < w.side + kWellPatch) || (fabsf(sa - w.core) < kWellNear && fabsf(sb - w.core) < kWellNear);
            const float flat = wall ? kWellFlat : kWellFloor, least = wall ? kWellShort : kWellFloorShort;
            if (len < least * least) continue;
            if (len > kLong * kLong) return true;
            float ma[3] = {a[0], a[1], a[2]}, mb[3] = {b[0], b[1], b[2]};
            Move(ma); Move(mb);
            for (int i = 1; i < 8; ++i) {
                const float u = i / 8.0f;
                float p[3] = {a[0] + d[0] * u, a[1] + d[1] * u, a[2] + d[2] * u};
                Move(p);
                const float ex = p[0] - (ma[0] + (mb[0] - ma[0]) * u), ez = p[2] - (ma[2] + (mb[2] - ma[2]) * u);
                if (ex * ex + ez * ez > flat * flat) return true;
            }
        }
        return false;
    }
    // Of a group that is no room: a piece of the staircase all the same (in the Valley of Mines one turn of it and some door frames have no light pictures).
    // Frames reach out through the wall, so one corner at it is enough, but not above the top floor: there the roof and the outside meet it. The roof faces up.
    static bool InWell(const std::vector<Well>& wells, const float* a, const float* b, const float* c) {
        for (const Well& w : wells) {
            bool in = true, far_ = false;
            int at = 0;
            for (const float* p : {a, b, c}) {
                if (!in || p[1] < w.low || p[1] > w.high) { in = false; break; }
                const float side = hypotf(p[0] - w.x, p[2] - w.z) * cosf(FromMiddle(w, p[0] - w.x, p[2] - w.z));
                in = side > w.core - kWellNear && side < w.side + kWellLintel;
                far_ = far_ || side > w.side + kWellReach;
                at += side < w.side + kWellOut;
            }
            if (at < 3 && (!at || (std::max)(a[1], (std::max)(b[1], c[1])) > w.low + kWellTop)) continue;
            if (!in) continue;
            const float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, f[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const float x = e[2] * f[1] - e[1] * f[2], y = e[0] * f[2] - e[2] * f[0], z = e[1] * f[0] - e[0] * f[1];
            const float up = y / (std::max)(1e-6f, sqrtf(x * x + y * y + z * z));
            if (up <= (far_ ? -0.3f : 0.3f)) return true;
        }
        return false;
    }
    // Whether an edge must be halved: by its ends alone, so that both triangles at it do the same
    bool Halve(const float a[3], const float b[3]) const {
        if (room) return HalveRoom(a, b);
        const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (len < kShort * kShort) return false;             // where two sides' shares meet, the ground has a crease that no number of pieces follows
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
        if (!near_ || (!wall && len < kShortOff * kShortOff)) return false;
        const float flat = wall ? kFlat : kFlatOff;
        if (len > kLong * kLong) return true;
        const int steps = 8;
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
    int corner;
    const float f = FromMiddle(t, dx, dz, &corner), c = cosf(f), by = Share(t, r * c, p[1]) * (1 - c * Outside(KeepAt(t, corner, p[1]), fabsf(f))), k = 1 - by;
    if (by <= 1e-6f) return;                     // to the last bit: what is far off is not made anew
    p[0] = t.x + dx * k; p[2] = t.z + dz * k;
}

void WellMove(const Well& w, float p[3]) {
    if (p[1] < w.low || p[1] > w.high) return;
    const float dx = p[0] - w.x, dz = p[2] - w.z, r = sqrtf(dx * dx + dz * dz);
    if (r < 1) return;
    const float c = cosf(FromMiddle(w, dx, dz)), side = r * c;
    auto near_ = [&](float at, float in, float out, float behind) { const float d = side - at; return (std::max)(0.0f, 1 - (std::max)(0.0f, d < 0 ? -d - 2 : d - behind) / (d < 0 ? in : out)); };   // 2: the walls are not exact
    const float wall = near_(w.side, kWellIn, kWellOut - kWellPatch, kWellPatch), core = near_(w.core, w.core * 0.5f, kCoreIn, 2);
    const float by = wall * (w.round * c / w.side - 1) + core * (w.coreRound * c / w.core - 1);
    if (wall <= 0 && core <= 0) return;          // to the last bit
    p[0] = w.x + dx * (1 + by); p[2] = w.z + dz * (1 + by);
}
std::vector<Well> WellsIn(const WorldVertex* v, uint32_t nv) {
    std::vector<Well> found;
    for (const Well& w : kWells) {
        uint32_t corners[2] = {};
        for (uint32_t i = 0; i < nv; ++i) {
            const float dx = v[i].pos[0] - w.x, dz = v[i].pos[2] - w.z;
            if (fabsf(dx) > 450 || fabsf(dz) > 450 || v[i].pos[1] < w.low || v[i].pos[1] > w.high) continue;
            const float f = FromMiddle(w, dx, dz), side = sqrtf(dx * dx + dz * dz) * cosf(f);
            if (fabsf(f) < kCorner - 0.035f) continue;
            corners[0] += fabsf(side - w.side) < 3; corners[1] += fabsf(side - w.core) < 3;
        }
        if (corners[0] >= 16 && corners[1] >= 16) found.push_back(w);
    }
    return found;
}

void KeepForRooms(const WorldVertex* v, const std::vector<uint32_t>& idx, const std::vector<WorldGroup>& groups, const std::vector<uint8_t>& leave, std::vector<Tower>* towers,
                  const std::vector<Well>& wells) {
    for (Tower& t : *towers) {
        float least = 1e9f;
        for (int k = 0; k < t.rings; ++k) least = (std::min)(least, t.ring[k].side);
        const float reach = Reach(t);
        for (size_t g = 0; g < groups.size() && g < leave.size(); ++g) {
            if (leave[g] != 2 && (leave[g] || wells.empty())) continue;
            for (uint32_t i = groups[g].firstIndex; i + 2 < groups[g].firstIndex + groups[g].indexCount; i += 3) {
                float a[3], b[3], c[3];
                for (int k = 0; k < 3; ++k) { a[k] = v[idx[i]].pos[k]; b[k] = v[idx[i + 1]].pos[k]; c[k] = v[idx[i + 2]].pos[k]; }
                if (leave[g] != 2 && !Work::InWell(wells, a, b, c)) continue;
                float far_ = 0, lo[3], hi[3], e = 0, q = 0;
                for (int k = 0; k < 3; ++k) {
                    lo[k] = (std::min)(a[k], (std::min)(b[k], c[k])); hi[k] = (std::max)(a[k], (std::max)(b[k], c[k]));
                    e += (b[k] - a[k]) * (b[k] - a[k]); q += (c[k] - a[k]) * (c[k] - a[k]);
                }
                if (lo[0] > t.x + reach || hi[0] < t.x - reach || lo[2] > t.z + reach || hi[2] < t.z - reach || hi[1] < t.ring[0].y - 60) continue;
                bool through = false;        // on into a bay, the next tower: those have outsides of their own
                for (const float* p : {a, b, c}) {
                    const float r = hypotf(p[0] - t.x, p[2] - t.z);
                    float side, out;
                    RingAt(t, p[1], &side, &out);
                    far_ = (std::max)(far_, r);
                    through = through || r * cosf(FromMiddle(t, p[0] - t.x, p[2] - t.z)) > side + (std::max)(kThrough, (std::min)(out, 60.0f));
                }
                if (through || far_ < least - kRoomGap) continue;
                const int n = (std::min)(400, 1 + (int)(sqrtf((std::max)(e, q)) / 8));   // a point every 8 cm
                for (int x = 0; x <= n; ++x) for (int y = 0; y <= n - x; ++y) {
                    const float s = x / (float)n, u = y / (float)n;
                    float p[3];
                    for (int k = 0; k < 3; ++k) p[k] = a[k] + (b[k] - a[k]) * s + (c[k] - a[k]) * u;
                    for (const Well& w : wells) WellMove(w, p);
                    const float dx = p[0] - t.x, dz = p[2] - t.z, r = sqrtf(dx * dx + dz * dz);
                    if (r < least - kRoomGap || p[1] < t.ring[0].y - 60) continue;
                    float side, out;
                    RingAt(t, p[1], &side, &out);
                    int corner;
                    const float f = fabsf(FromMiddle(t, dx, dz, &corner));
                    if (r * cosf(f) > side + (std::max)(kThrough, (std::min)(out, 60.0f))) continue;
                    const float need = (std::min)((r + kRoomGap) / side, 1 / cosf(f) - kRimGap / side);
                    if (Outside(0, f) >= need) continue;
                    float low = 0, high = 1;
                    for (int k = 0; k < 10; ++k) { const float m = (low + high) / 2; (Outside(m, f) >= need ? high : low) = m; }
                    const int at = (std::min)(Tower::kKeeps - 2, (std::max)(0, (int)((p[1] - t.ring[0].y) / Tower::kKeepStep)));
                    for (int k = at; k < at + 2; ++k) t.keep[corner][k] = (std::max)(t.keep[corner][k], high);
                }
            }
        }
        for (auto& c : t.keep) {
            for (int k = 1; k < Tower::kKeeps; ++k) c[k] = (std::max)(c[k], c[k - 1] - kEase);
            for (int k = Tower::kKeeps - 2; k >= 0; --k) c[k] = (std::max)(c[k], c[k + 1] - kEase);
        }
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
                     std::vector<WorldVertex>* more, std::vector<uint32_t>* idx, std::vector<WorldGroup>* groups, const std::vector<Well>& wells) {
    if (towers.empty() && wells.empty()) return 0;
    const std::vector<uint32_t> old = std::move(*idx);
    idx->clear();
    idx->reserve(old.size() + old.size() / 16);
    Work w = {v, nv, towers, wells, *more};
    struct Tri { WorldVertex c[3]; int deep; };
    std::vector<Tri> todo;
    for (size_t g = 0; g < groups->size(); ++g) {
        WorldGroup& gr = (*groups)[g];
        const uint32_t from = gr.firstIndex, count = gr.indexCount;
        gr.firstIndex = (uint32_t)idx->size();
        const int kind = g < leave.size() ? leave[g] : 0;
        const bool whole = kind == 1 || (kind == 2 && wells.empty());
        for (uint32_t i = from; i + 2 < from + count; i += 3) {
            Tri t = {{w.At(old[i]), w.At(old[i + 1]), w.At(old[i + 2])}, 0};
            w.room = kind == 2 || (kind == 0 && Work::InWell(wells, t.c[0].pos, t.c[1].pos, t.c[2].pos));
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
            const Well* well = nullptr;      // or a staircase's wall or core
            float way = 0, wayOut = 0;       // the direction it faces; the one from the axis to it
            if (l > 1e-3f) {
                for (float& x : n) x /= l;
                const float flat = sqrtf(n[0] * n[0] + n[2] * n[2]), mid[3] = {(t.c[0].pos[0] + t.c[1].pos[0] + t.c[2].pos[0]) / 3, (t.c[0].pos[1] + t.c[1].pos[1] + t.c[2].pos[1]) / 3, (t.c[0].pos[2] + t.c[1].pos[2] + t.c[2].pos[2]) / 3};
                if (w.room && flat > 0.98f) for (const Well& o : wells) {
                    const float side = (mid[0] - o.x) * n[0] + (mid[2] - o.z) * n[2], across = fabsf((mid[0] - o.x) * n[2] - (mid[2] - o.z) * n[0]);
                    if (fabsf(FromMiddle(o, n[0], n[2])) > 0.12f || mid[1] < o.low || mid[1] > o.high || ((side < -o.side - kWellPatch || side > -o.side + kWellNear) && fabsf(side - o.core) > kWellNear) || across > fabsf(side) * 0.45f) continue;
                    well = &o; way = atan2f(n[2], n[0]); wayOut = side > 0 ? way : way + kPi;
                }
                if (!w.room) for (const Tower& o : towers) {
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
                        float at = atan2f(p.pos[2] - wall->z, p.pos[0] - wall->x) - way, turn;
                        at -= 2 * kPi * floorf(at / (2 * kPi) + 0.5f);
                        int corner;
                        FromMiddle(*wall, cosf(way + at * 0.5f), sinf(way + at * 0.5f), &corner);   // of this side, also for what is a little past its corner
                        Outside(KeepAt(*wall, corner, p.pos[1]), fabsf(at), &turn);
                        if (at < 0) turn = -turn;
                        const float co = cosf(turn), si = sinf(turn);
                        p.nrm[0] = n[0] * co - n[2] * si; p.nrm[1] = n[1]; p.nrm[2] = n[0] * si + n[2] * co;
                    }
                    if (well) {
                        float turn = atan2f(p.pos[2] - well->z, p.pos[0] - well->x) - wayOut;
                        turn -= 2 * kPi * floorf(turn / (2 * kPi) + 0.5f);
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
