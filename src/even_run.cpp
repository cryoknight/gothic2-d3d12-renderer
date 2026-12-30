#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <float.h>
#include <string.h>
#include <vector>
#include "even_run.h"
#include "common.h"
#include "g2_addresses.h"
#include "world_dump.h"

namespace {
struct V { float x, y, z; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Len(V a) { return sqrtf(Dot(a, a)); }
struct Q { float x, y, z, w; };
Q operator*(Q a, Q b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Q Inv(Q a) { return {-a.x, -a.y, -a.z, a.w}; }
V Turn(Q q, V v) { const V u = {q.x, q.y, q.z}, t = Cross(u, v) * 2; return v + t * q.w + Cross(u, t); }
Q Arc(V a, V b) {   // the shortest turn from a to b
    const V c = Cross(a, b);
    const float w = Len(a) * Len(b) + Dot(a, b), l = sqrtf(Dot(c, c) + w * w);
    return l > 1e-6f ? Q{c.x / l, c.y / l, c.z / l, w / l} : Q{0, 0, 0, 1};
}
// The game stores x, y, z of the inverse turn in 16 bits each (range +-1.05); w is what is missing to 1.
const float kRot = 2.1f / 65535;
Q GetRot(const AniSample& s) {
    const float x = (s.rot[0] - 32767) * kRot, y = (s.rot[1] - 32767) * kRot, z = (s.rot[2] - 32767) * kRot;
    return {-x, -y, -z, sqrtf(fmaxf(0, 1 - x * x - y * y - z * z))};
}
void SetRot(AniSample* s, Q q) {
    const float k = (q.w < 0 ? 1 : -1) / sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w), v[3] = {q.x * k, q.y * k, q.z * k};
    for (int i = 0; i < 3; ++i) s->rot[i] = (uint16_t)(int)(v[i] / kRot + 32767.5f);
}
struct Leg { V hip, knee, foot; Q body, thigh, calf, sole; };   // turns in the world
const float kReach = 0.999f;
}  // namespace

float EvenRun(const RunLoop& a) {
    const int F = a.frames, N = a.nodes;
    if (!a.samples || F < 8 || F > 200 || N < 5 || N > 500 || !(a.posScale > 0)) return 0;
    for (const auto& c : a.chain) for (int n : c) if (n < 0 || n >= N) return 0;
    const int root = a.chain[0][0];
    if (a.chain[1][0] != root) return 0;
    const auto pos = [&](int f, int n) {
        const AniSample& s = a.samples[f * N + n];
        return V{s.pos[0] * a.posScale + a.posMin, s.pos[1] * a.posScale + a.posMin, s.pos[2] * a.posScale + a.posMin};
    };
    std::vector<float> off(F);   // how reach he is ahead of an even run
    const float all = pos(F - 1, root).z - pos(0, root).z, wrap = (pos(1, root).z - pos(0, root).z + pos(F - 1, root).z - pos(F - 2, root).z) / 2;
    const float step = (all + wrap) / F;
    if (!(step > 5)) return 0;   // he hardly moves
    float mean = 0, lo = 1e9f, hi = -1e9f;
    for (int f = 0; f < F; ++f) { off[f] = pos(f, root).z - step * f; mean += off[f] / F; lo = fminf(lo, off[f]); hi = fmaxf(hi, off[f]); }
    if (hi - lo < 1 || hi - lo > 40) return 0;
    std::vector<Leg> legs(2 * F);
    for (int f = 0; f < F; ++f) for (int l = 0; l < 2; ++l) {
        const int* c = a.chain[l];
        const auto rot = [&](int k) { return GetRot(a.samples[f * N + c[k]]); };
        Leg& g = legs[2 * f + l];
        const Q r = rot(0);
        const V hips = pos(f, c[0]) + Turn(r, pos(f, c[1]));
        g.body = r * rot(1);
        g.hip = hips + Turn(g.body, pos(f, c[2])); g.thigh = g.body * rot(2);
        g.knee = g.hip + Turn(g.thigh, pos(f, c[3])); g.calf = g.thigh * rot(3);
        g.foot = g.knee + Turn(g.calf, pos(f, c[4])); g.sole = g.calf * rot(4);
        if (Len(g.knee - g.hip) < 5 || Len(g.foot - g.knee) < 5) return 0;
    }
    // where the body goes against the feet, so that no leg must be longer than it is: the nearest to where it was
    const auto over = [&](float c) {
        float sum = 0;
        for (int i = 0; i < 2 * F; ++i) {
            const Leg& g = legs[i];
            const V hip = g.hip - V{0, 0, off[i / 2] - mean + c};
            sum += fmaxf(0, Len(g.foot - hip) - fmaxf(kReach * (Len(g.knee - g.hip) + Len(g.foot - g.knee)), Len(g.foot - g.hip)));
        }
        return sum;
    };
    float best = 0, least = over(0);
    for (float c = 0.5f; c <= 6 && least > 0.01f; c += 0.5f)
        for (float s : {c, -c}) { const float o = over(s); if (o < least) { least = o; best = s; } }
    for (int f = 0; f < F; ++f) {   // all of it must be storable before anything is written
        const float z = (pos(f, root).z - (off[f] - mean + best) - a.posMin) / a.posScale;
        if (!(z >= 0 && z <= 65535)) return 0;
    }
    for (int f = 0; f < F; ++f) {
        const float back = off[f] - mean + best;
        a.samples[f * N + root].pos[2] = (uint16_t)(int)((pos(f, root).z - back - a.posMin) / a.posScale + 0.5f);
        for (int l = 0; l < 2; ++l) {
            const Leg& g = legs[2 * f + l];
            const V hip = g.hip - V{0, 0, back}, thigh = g.knee - g.hip, calf = g.foot - g.knee, to = g.foot - hip;
            const float l1 = Len(thigh), l2 = Len(calf), reach = Len(to), d = fminf(reach, fmaxf(kReach * (l1 + l2), Len(g.foot - g.hip)));
            const V u = to * (1 / reach);
            const Q lean = Arc(g.foot - g.hip, to);            // the whole leg towards the foot, then the knee
            const V k = Turn(lean, thigh), side = k - u * Dot(k, u);
            const float s = Len(side), along = (l1 * l1 - l2 * l2 + d * d) / (2 * d), out = sqrtf(fmaxf(0, l1 * l1 - along * along));
            if (!(s > 1e-3f)) continue;                        // quite straight: no telling which way the knee goes
            const V knee = u * along + side * (out / s);
            const Q t = Arc(k, knee) * lean * g.thigh, c = Arc(Turn(lean, calf), u * d - knee) * lean * g.calf;
            AniSample* row = a.samples + f * N;
            SetRot(row + a.chain[l][2], Inv(g.body) * t);
            SetRot(row + a.chain[l][3], Inv(t) * c);
            SetRot(row + a.chain[l][4], Inv(c) * g.sole);      // the sole as it was
        }
    }
    return hi - lo;
}
// Only names that end in RUNL: the loops of running straight on, one for each weapon and torch.
static bool ReadRun(const uint8_t* ani, RunLoop* r, char* name, size_t cap) {
    __try {
        if (!ReadZString(ani + g2::Ani_Name, name, cap)) return false;
        const size_t len = strlen(name);
        if (name[0] != 'S' || len < 4 || strcmp(name + len - 4, "RUNL")) return false;
        r->samples = *(AniSample* const*)(ani + g2::Ani_Samples);
        r->frames = *(const uint16_t*)(ani + g2::Ani_NumFrames);
        r->nodes = *(const uint16_t*)(ani + g2::Ani_NumNodes);
        r->posMin = *(const float*)(ani + g2::Ani_PosMin);
        r->posScale = *(const float*)(ani + g2::Ani_PosScale);
        const uint8_t* const* list = *(const uint8_t* const* const*)(ani + g2::Ani_NodeList);
        if (!list || *(const int*)(ani + g2::Ani_NumColumns) != r->nodes || r->nodes > 500) return false;
        static const char* const kNames[2][5] = {{"BIP01", "BIP01 PELVIS", "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT"},
                                                 {"BIP01", "BIP01 PELVIS", "BIP01 R THIGH", "BIP01 R CALF", "BIP01 R FOOT"}};
        for (auto& c : r->chain) for (int& n : c) n = -1;
        for (int i = 0; i < r->nodes; ++i) {
            char node[40];
            if (!list[i] || !ReadZString(list[i] + g2::Node_Name, node, sizeof(node))) continue;
            for (int l = 0; l < 2; ++l) for (int k = 0; k < 5; ++k) if (!_stricmp(node, kNames[l][k])) r->chain[l][k] = i;
        }
        return r->chain[0][0] >= 0 && r->chain[0][0] == *(const int*)(ani + g2::Ani_RootColumn);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static float EvenGuarded(const RunLoop& r) {
    __try { return EvenRun(r); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// Whether these bones are a person's: an animal's front legs would slide.
static bool WalksUpright(const uint8_t* model) {
    __try {
        const uint8_t* const* nodes = *(const uint8_t* const* const*)(model + g2::Model_NodeList);
        const int n = *(const int*)(model + g2::Model_NodeList + 8);
        for (int i = 0; nodes && i < n && i < 500; ++i) {
            const uint8_t* node = nodes[i] ? *(const uint8_t* const*)(nodes[i] + 4) : nullptr;   // zCModelNodeInst: its zCModelNode
            char name[40];
            if (node && ReadZString(node + g2::Node_Name, name, sizeof(name)) && !_stricmp(name, "ZS_RIGHTHAND")) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
void EvenRunFrame(const void* heroModel) {
    const uint8_t* m = (const uint8_t*)heroModel;
    if (!m) return;
    static const void* s_seen[64];      // looked at already; a new level may load others at the same place, evened ones stay as they are
    static int s_next;
    const uint8_t* look[12];
    int n = 0;
    __try {
        const int active = *(const int*)(m + g2::Model_NumActiveAnis);
        for (int i = 0; i < active && i < 6; ++i) {
            const uint8_t* const* channel = *(const uint8_t* const* const*)(m + g2::Model_AniChannels + 4 * i);
            const uint8_t* ani = channel ? *channel : nullptr;
            if (!ani) continue;
            look[n++] = ani;
            if (const uint8_t* next = *(const uint8_t* const*)(ani + g2::Ani_Next)) look[n++] = next;   // before it starts: then nothing jumps
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    for (int i = 0; i < n; ++i) {
        const void* samples = nullptr;
        __try { samples = *(const void* const*)(look[i] + g2::Ani_Samples); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        bool seen = !samples;
        for (const void* s : s_seen) seen = seen || s == samples;
        if (seen) continue;
        s_seen[s_next++ % 64] = samples;
        RunLoop r = {};
        char name[40];
        if (!ReadRun(look[i], &r, name, sizeof(name)) || !WalksUpright(m)) continue;
        const float was = EvenGuarded(r);
        Log("run: %s, %d frames, went to and fro by %.1f cm%s", name, r.frames, was, was > 0 ? " - even now" : " - left as it is");
    }
}
