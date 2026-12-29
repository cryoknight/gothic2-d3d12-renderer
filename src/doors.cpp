#include "doors.h"
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <vector>
#include "common.h"
#include "model_probe.h"
#include "vob_mesh.h"
#include "world_dump.h"

namespace {
struct Kind { const char* name; float front; int count; float door[4][3]; };   // front: along z, which way they look; door: the middle of each, in the model's space
constexpr Kind kKinds[] = {                // in the order of kG2DoorModels
    {"NW_CITY_CUPBOARD_RICH_01", -1, 4, {{-23.7f, -62, -37}, {23.7f, -62, -37}, {-22.7f, 48, -27}, {22.7f, 48, -27}}},
    {"NW_CITY_CUPBOARD_RICH_02", -1, 2, {{-23.7f, -62, -37}, {23.7f, -62, -37}}},
    {"NW_CITY_CUPBOARD_POOR_01", -1, 4, {{-32.5f, -56.5f, -35}, {32.5f, -56.5f, -35}, {-27.5f, 57.5f, -15}, {27.5f, 57.5f, -15}}},
    {"NW_CITY_CUPBOARD_POOR_02", -1, 2, {{-32.5f, -56.5f, -35}, {32.5f, -56.5f, -35}}},
    {"STOVE_NW_CITY_01", 1, 1, {{-3, 56, 56}}}};
struct Thing { int kind; float world[16]; const void* visual; uint32_t seen; float open[4]; bool want[4]; };
std::vector<Thing> g_things;
uint32_t g_step = 0;
float g_eye[3], g_look[3];
bool g_on = false;
uint32_t g_have = 0;                       // a bit for each of kKinds
struct { float at[3]; int kind = -1, door = 0; double wait = 0; } g_asked;   // of what the game may act on first
constexpr float kReach = 200;              // cm from the player to the door
constexpr double kSwing = 0.9, kGames = 0.5;   // s from shut to open; so long the game has to start its own

float Soft(float t) { return t * t * (3 - 2 * t); }
Thing* At(int kind, const float p[3]) {
    for (Thing& t : g_things) if (t.kind == kind && fabsf(t.world[12] - p[0]) < 4 && fabsf(t.world[13] - p[1]) < 4 && fabsf(t.world[14] - p[2]) < 4) return &t;
    return nullptr;
}
}  // namespace

void DoorsReset() { g_things.clear(); g_asked.kind = -1; }
void DoorsFrame(const float v[16], bool on) {
    g_on = on;
    for (int k = 0; k < 3; ++k) { g_eye[k] = -(v[12] * v[4 * k] + v[13] * v[4 * k + 1] + v[14] * v[4 * k + 2]); g_look[k] = v[4 * k + 2]; }
}
void DoorsHave(uint32_t bits) { g_have = bits; }
int DoorsKind(const char* name) {
    for (int k = 0; name && k < (int)(sizeof(kKinds) / sizeof(kKinds[0])); ++k) {
        const size_t n = strlen(kKinds[k].name);
        if (!_strnicmp(name, kKinds[k].name, n) && (!name[n] || name[n] == '.')) return k;
    }
    return -1;
}
uint32_t DoorsSeen(int kind, const float world[16], const void* visual) {
    if (kind < 0) return 0;
    Thing* t = At(kind, world + 12);
    if (!t) { g_things.push_back({kind}); t = &g_things.back(); }
    memcpy(t->world, world, sizeof(t->world));
    t->visual = visual; t->seen = g_step;
    uint32_t doors = 0;
    for (int d = 0; d < kKinds[kind].count; ++d) doors |= G2Door(d, Soft(t->open[d]));
    return doors;
}
bool DoorsTake(const WindowHand& h, const void* focus) {
    if (!g_on || (h.busy && !focus)) return false;
    Thing* found = nullptr;
    int which = 0;
    float best = h.busy ? -2 : 0.7f;       // the cosine of how far from the middle of the picture
    if (!focus) { const float window = WindowsAim(h, g_eye, g_look); if (window > best) best = window; }
    for (Thing& t : g_things) {
        if (!(g_have >> t.kind & 1) || g_step - t.seen > 2 || (focus && focus != t.visual)) continue;
        const Kind& k = kKinds[t.kind];
        const float* w = t.world;
        for (int d = 0; d < k.count; ++d) {
            float p[3], way[3], to[3], n = 0;
            for (int c = 0; c < 3; ++c) p[c] = w[12 + c] + k.door[d][0] * w[c] + k.door[d][1] * w[4 + c] + k.door[d][2] * w[8 + c];
            for (int c = 0; c < 3; ++c) { way[c] = p[c] - h.at[c]; to[c] = p[c] - g_eye[c]; n += to[c] * to[c]; }
            const float flat = sqrtf(way[0] * way[0] + way[2] * way[2]);
            if (flat > kReach || fabsf(way[1]) > 200) continue;
            if ((way[0] * w[8] + way[2] * w[10]) * k.front > 0) continue;                                 // from behind
            if (flat > 60 && way[0] * h.ahead[0] + way[2] * h.ahead[2] < 0.5f * flat) continue;           // not looked at
            const float cosine = (to[0] * g_look[0] + to[1] * g_look[1] + to[2] * g_look[2]) / sqrtf(n + 1e-6f);
            if (cosine > best) { best = cosine; found = &t; which = d; }
        }
    }
    if (found) Log("doors: door %d of %s taken%s", which + 1, kKinds[found->kind].name, focus && !h.busy ? ", if the game does nothing with it" : "");
    if (!found) return false;
    if (!focus || h.busy) { found->want[which] = !found->want[which]; return true; }
    memcpy(g_asked.at, found->world + 12, sizeof(g_asked.at));
    g_asked.kind = found->kind; g_asked.door = which; g_asked.wait = kGames;
    return true;
}
void DoorsStep(double seconds, bool busy) {
    ++g_step;
    if (g_asked.kind >= 0) {
        if (busy) g_asked.kind = -1;
        else if ((g_asked.wait -= seconds) <= 0) {
            if (Thing* t = At(g_asked.kind, g_asked.at)) t->want[g_asked.door] = !t->want[g_asked.door];
            g_asked.kind = -1;
        }
    }
    const float step = (float)(seconds / kSwing);
    for (Thing& t : g_things)
        for (int d = 0; d < 4; ++d) t.open[d] = t.want[d] ? (t.open[d] + step > 1 ? 1 : t.open[d] + step) : (t.open[d] - step < 0 ? 0 : t.open[d] - step);
}

// ---- which object is one: by its visual's name, looked up once a level
namespace {
std::unordered_map<uint32_t, int> g_kinds;
uint32_t g_kindsSeq = 0;
int KindOf(uint32_t id, bool model) {
    if (MeshFeedWorldSeq() != g_kindsSeq) { g_kinds.clear(); g_kindsSeq = MeshFeedWorldSeq(); }
    if (!id || id & 3) return -1;                              // one of our own
    auto i = g_kinds.find(id);
    if (i != g_kinds.end()) return i->second;
    char name[96] = {};
    if (model) ModelProtoName((const void*)(uintptr_t)id, name, sizeof(name));
    else ReadZString((const uint8_t*)(uintptr_t)id + 0x10, name, sizeof(name));
    return name[0] ? g_kinds[id] = DoorsKind(name) : -1;       // unreadable: asked again
}
}  // namespace
void DoorsDress(VobInstance* in, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) { const int k = KindOf(in[i].meshId, false); if (k >= 0) in[i].doors = DoorsSeen(k, in[i].world, (const void*)(uintptr_t)in[i].meshId); }
}
bool DoorsPartAt(const ModelInstance& in, const float* nodes, float world[16]) {
    if (!in.rigidCount || in.rigid[0][1] >= in.nodeCount) return false;
    const float* n = nodes + 12 * ((size_t)in.firstNode + in.rigid[0][1]);
    const float size = in.scale > 0 ? in.scale : 1;
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k)
        world[4 * r + k] = size * (n[r] * in.world[k] + n[4 + r] * in.world[4 + k] + n[8 + r] * in.world[8 + k]) + (r == 3 ? in.world[12 + k] : 0);
    return true;
}
void DoorsDressModels(ModelInstance* in, uint32_t n, const float* nodes) {
    for (uint32_t i = 0; i < n; ++i) {
        if (!in[i].rigidCount) continue;
        const int k = KindOf(in[i].modelId, true);
        float at[16];
        if (k >= 0 && DoorsPartAt(in[i], nodes, at)) in[i].doors = DoorsSeen(k, at, (const void*)(uintptr_t)in[i].modelId);
    }
}
