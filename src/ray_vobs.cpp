#include "ray_vobs.h"
#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unordered_map>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "common.h"
#include "g2_addresses.h"
#include "vob_frame.h"
#include "vob_mesh.h"
#include "vob_probe.h"
#include "world_dump.h"

namespace {
enum class Kind : uint8_t { None, Mesh, Flame };
struct Item { void* vob; const void* visual; Kind kind; bool close; };
struct World { std::vector<Item> items; std::unordered_map<void*, size_t> at; size_t next = 0; };
std::unordered_map<void*, World> g_worlds;
VisualClassReader g_reader = nullptr;
constexpr float kNearer = kRayVobReach + 1000;   // looked at again every few frames: a little more than the reach
const void* g_windowModels[5] = {};              // by WorldWindowKind; 0: sent, or the level has none
constexpr size_t kShown = 1;                     // zCVob's first flag: showVisual

bool Copy(void* to, const void* base, size_t off, size_t n) {
    __try { memcpy(to, (const uint8_t*)base + off, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ClassOf(const void* visual, char* name, size_t cap) {
    if (g_reader) return g_reader(visual, name, cap);
    const void* vtable = nullptr;
    return Copy(&vtable, visual, 0, sizeof(vtable)) && VtableRttiName(vtable, name, cap);
}
bool IsFlame(const void* fx) {
    const void *emitter = nullptr, *texture = nullptr;
    char name[64] = {};
    if (!Copy(&emitter, fx, 0x54, sizeof(emitter)) || !emitter || !Copy(&texture, emitter, 0x318, sizeof(texture)) || !texture ||
        !ReadZString((const uint8_t*)texture + 0x10, name, sizeof(name))) return false;   // zCObject::objectName
    for (char* p = name; *p; ++p) *p = (char)toupper((unsigned char)*p);
    if (strstr(name, "SMOKE") || strstr(name, "SMK")) return false;
    for (const char* f : {"FIRE", "FLAME", "TORCH", "CANDLE", "BURN"}) if (strstr(name, f)) return true;
    return false;
}
// A camp fire, not a torch or candle: its particles start on a wide patch (shpDim_S of the effect's script class, in cm)
bool IsBigFire(const void* fx) {
    const void* emitter = nullptr;
    char dim[32] = {};
    return Copy(&emitter, fx, 0x54, sizeof(emitter)) && emitter &&
           ReadZString((const uint8_t*)emitter + 148, dim, sizeof(dim)) && atof(dim) >= 20;
}
Kind KindOf(const void* visual) {
    char name[64];
    if (!visual || !ClassOf(visual, name, sizeof(name))) return Kind::None;
    if (!strcmp(name, ".?AVzCProgMeshProto@@")) return Kind::Mesh;
    return !strcmp(name, ".?AVzCParticleFX@@") && IsFlame(visual) ? Kind::Flame : Kind::None;
}
bool Place(const void* vob, float world[16]) {   // object -> world, row vectors; false: hidden or gone bad
    float m[16];
    uint32_t flags;
    if (!Copy(m, vob, g2::Vob_TrafoObjToWorld, sizeof(m)) || !Copy(&flags, vob, g2::Vob_Flags, 4) || !(flags & kShown)) return false;
    if (m[12] != 0 || m[13] != 0 || m[14] != 0 || m[15] != 1) return false;
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) world[4 * r + c] = m[4 * c + r];
    return true;
}
bool Within(const float at[3], const float cam[3], float reach) {
    const float x = at[0] - cam[0], y = at[1] - cam[1], z = at[2] - cam[2];
    return x * x + y * y + z * z < reach * reach;
}
World* Level() {   // the item views have small worlds of their own
    World* w = nullptr;
    for (auto& k : g_worlds) if (!w || k.second.items.size() > w->items.size()) w = &k.second;
    return w;
}
void LookThrough(World& w, const float cam[3]) {   // a part of the level each frame: what is near, and what it is
    size_t n = w.items.size() / 16 + 256;
    if (n > w.items.size()) n = w.items.size();
    for (; n; --n) {
        if (w.next >= w.items.size()) w.next = 0;
        Item& i = w.items[w.next++];
        float pos[3];
        i.close = Copy(&pos[0], i.vob, g2::Vob_WorldPosX, 4) && Copy(&pos[1], i.vob, g2::Vob_WorldPosY, 4) && Copy(&pos[2], i.vob, g2::Vob_WorldPosZ, 4) &&
                  Within(pos, cam, kNearer);
        if (!i.close) continue;
        const void* visual = nullptr;
        Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual));
        if (visual != i.visual || i.kind == Kind::None) { i.visual = visual; i.kind = KindOf(visual); }
    }
}
}  // namespace

void RayVobsSetClassReader(VisualClassReader r) { g_reader = r; }
void RayVobAdded(void* world, void* vob) {
    World& w = g_worlds[world];
    if (w.at.emplace(vob, w.items.size()).second) w.items.push_back({vob, nullptr, Kind::None, false});
}
void RayVobRemoved(void* world, void* vob) {
    auto k = g_worlds.find(world);
    if (k == g_worlds.end()) return;
    World& w = k->second;
    auto i = w.at.find(vob);
    if (i == w.at.end()) return;
    const size_t at = i->second;
    w.at.erase(i);
    if (at + 1 < w.items.size()) { w.items[at] = w.items.back(); w.at[w.items[at].vob] = at; }
    w.items.pop_back();
}
void RayVobWorldGone(void* world) {
    if (Level() && g_worlds.count(world) && &g_worlds[world] == Level()) for (const void*& m : g_windowModels) m = nullptr;
    g_worlds.erase(world);
}

uint32_t RayVobsCommit(VobInstance* slot, uint32_t cap, const float cam[3]) {
    World* w = Level();
    if (!w) return 0;
    LookThrough(*w, cam);
    uint32_t n = 0;
    for (const Item& i : w->items) {
        if (!i.close || i.kind != Kind::Mesh) continue;
        if (n == cap) { LOG_ONCE("rays: no room for every object out of view"); break; }
        const void* visual = nullptr;
        VobInstance in = {};
        if (!Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual)) || visual != i.visual || VobFrameCoveredVob(i.vob, visual) || !Place(i.vob, in.world) ||
            !Within(in.world + 12, cam, kRayVobReach) || !MeshFeedRequest(visual)) continue;
        in.meshId = (uint32_t)(uintptr_t)visual;
        in.flags = VOB_RAYS_ONLY;
        in.key = (uint32_t)(uintptr_t)i.vob;
        slot[n++] = in;
    }
    return n;
}
void RayVobWindowModels() {
    for (const void*& m : g_windowModels) if (m && MeshFeedRequest(m)) m = nullptr;
}
uint32_t RayVobWindows(WorldWindow* out, uint32_t max) {
    for (const void*& m : g_windowModels) m = nullptr;
    static const struct { const char* name; uint32_t kind; } kinds[] = {{"NW_CITY_WINDOW_STONE_OUT_01", WINDOW_STONE_OUT}, {"NW_CITY_WINDOW_WOOD_OUT_01", WINDOW_WOOD_OUT},
                                                                        {"NW_CITY_WINDOW_WOOD_IN_01", WINDOW_IN_1}, {"NW_CITY_WINDOW_WOOD_IN_02", WINDOW_IN_2}};
    World* w = Level();
    uint32_t n = 0;
    std::unordered_map<const void*, uint32_t> known;   // many objects share a visual
    if (w) for (const Item& i : w->items) {
        const void* visual = nullptr;
        if (!Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual)) || !visual) continue;
        auto k = known.find(visual);
        if (k == known.end()) {
            char name[64] = {};
            uint32_t kind = 0;
            if (ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name)))   // zCObject::objectName
                for (auto& x : kinds) { const size_t l = strlen(x.name); if (!_strnicmp(name, x.name, l) && (!name[l] || name[l] == '.')) kind = x.kind; }
            k = known.emplace(visual, kind).first;
        }
        float m[16];
        if (!k->second || !Place(i.vob, m)) continue;
        if (n == max) { LOG_ONCE("windows: more than there is room for"); break; }
        WorldWindow& o = out[n++];
        g_windowModels[k->second] = visual;
        o.kind = k->second; o.id = (uint32_t)(uintptr_t)i.vob;
        for (int r = 0; r < 4; ++r) memcpy(o.world + 3 * r, m + 4 * r, 12);
    }
    return n;
}
uint32_t RayFlames(WorldLight* out, uint32_t max, const float cam[3]) {
    World* w = Level();
    static std::vector<std::pair<float, WorldLight>> found;
    found.clear();
    float at[16];
    if (w)
        for (const Item& i : w->items) {
            if (!i.close || i.kind != Kind::Flame || !Place(i.vob, at) || !Within(at + 12, cam, kRayVobReach)) continue;
            const float x = at[12] - cam[0], y = at[13] - cam[1], z = at[14] - cam[2];
            const bool big = IsBigFire(i.visual);
            const float k = big ? 1.3f : 1;
            found.push_back({sqrtf(x * x + y * y + z * z), {{at[12], at[13] + (big ? 35 : 15), at[14]}, big ? 800.0f : 500.0f, {k, 0.62f * k, 0.30f * k}, (uint32_t)(uintptr_t)i.vob | 1}});
        }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first < b.first : a.second.id < b.second.id; });
    // As the lamps (DynLightsCommit): gone by the reach, or by the first one there is no room for
    const float reach = found.size() > max ? found[max].first : kRayVobReach;
    const uint32_t n = (uint32_t)std::min<size_t>(found.size(), max);
    for (uint32_t i = 0; i < n; ++i) {
        out[i] = found[i].second;
        const float t = std::max(0.0f, std::min(1.0f, reach > 0 ? found[i].first * 3 / reach - 2 : 1.0f));
        for (float& c : out[i].color) c *= 1 - t * t * (3 - 2 * t);
    }
    return n;
}
