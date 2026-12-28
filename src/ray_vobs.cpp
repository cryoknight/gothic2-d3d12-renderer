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
#include "model_frame.h"
#include "model_mesh.h"
#include "model_probe.h"
#include "vob_frame.h"
#include "vob_mesh.h"
#include "vob_probe.h"
#include "world_dump.h"

namespace {
enum class Kind : uint8_t { None, Mesh, Flame, Model };
struct Part { uint32_t mesh; uint16_t node; };
struct Item {
    void* vob; const void* visual; Kind kind; bool close, tree;
    bool creature;                // or a person: the game adds and removes them around the player
    bool inReach, shown;          // inReach: may be seen farther than the game draws it; shown: sent in this frame
    float size;                   // radius, cm
    float at[3];                  // where it was when last looked at
    float nearest;                // cm: nearer, it is left to the game
    uint32_t partsOf;             // the level (MeshFeedWorldSeq) for which parts, a jointed object's meshes, were listed; none: it has others than rigid ones
    std::vector<Part> parts;
};
struct World { std::vector<Item> items; std::unordered_map<void*, size_t> at; size_t next = 0; };
std::unordered_map<void*, World> g_worlds;
VisualClassReader g_reader = nullptr;
FarModelReader g_readModel = &ModelReadFar;
float g_creatureReach = 0;                       // with some to spare
constexpr float kCreatureNear = 1000;            // cm: the game draws them as far as half its view, 30 m or, in mist, not 20; whom it leaves out here is in a room it
                                                 // takes for unseen (FarView::rooms), or the player
constexpr float kCreatureSize = 500;
constexpr float kNearer = kRayVobReach + 1000;   // looked at again every few frames: a little more than the reach
float g_treeReach = 0;                           // with some to spare
bool g_looked = false;                           // this frame, by RayVobFar
bool g_rooms = false;                            // FarView::rooms
constexpr float kSeenFor = 200;                  // an object other than a tree is seen for this many times its radius: then it is some 9 pixels tall
constexpr float kGameDraws = 5000;               // nearer than this the game draws what is to be seen, but for the rooms it takes for unseen
                                                 // (FarView::rooms). An object may have a share of its own of the game's distance: Nearest.
                                                 // Creatures are in the world only up to here (its spawn manager takes them out at 50 m)
constexpr float kMoved = 1000;                   // cm: no object other than a creature moves farther between two looks
constexpr size_t kFarShare = 0xD0;               // zCVob::vobFarClipZScale
constexpr size_t kBox = 0x7C;                    // zCVob: its box in the world, min and max
constexpr float kTreeSize = 2500;                // cm: no tree reaches farther from its middle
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
    if (!strcmp(name, ".?AVzCModel@@")) return Kind::Model;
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
// How far away it is seen. Near ones (FarView::rooms) as far as the game would draw them
float Reach(const Item& i, float reach) {
    const float r = reach <= kTreesAsTheGame ? 0 : i.tree ? reach : std::min(reach, i.size * kSeenFor);
    return !g_rooms ? r : r > kTreesAsTheGame ? r : i.tree ? kTreesAsTheGame : i.nearest;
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
        const bool there = Copy(&pos[0], i.vob, g2::Vob_WorldPosX, 4) && Copy(&pos[1], i.vob, g2::Vob_WorldPosY, 4) && Copy(&pos[2], i.vob, g2::Vob_WorldPosZ, 4);
        i.close = there && Within(pos, cam, kNearer);
        const float most = i.creature ? g_creatureReach : g_treeReach;
        i.inReach = there && ((most > 0 && Within(pos, cam, most)) || (g_rooms && !i.creature && Within(pos, cam, kTreesAsTheGame + kMoved)));
        if (!i.close && !i.inReach) continue;
        memcpy(i.at, pos, sizeof(pos));
        const void* visual = nullptr;
        Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual));
        if (visual != i.visual || i.kind == Kind::None) {
            char name[96] = {};
            i.visual = visual; i.kind = KindOf(visual); i.parts.clear(); i.partsOf = 0;
            i.tree = i.kind == Kind::Mesh && ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name)) && IsTreeName(name);
        }
        if (!i.inReach) continue;
        if (i.creature) { i.inReach = i.kind == Kind::Model; continue; }
        if (!i.tree) {
            float b[6];
            i.size = Copy(b, i.vob, kBox, sizeof(b)) ? 0.5f * sqrtf((b[3] - b[0]) * (b[3] - b[0]) + (b[4] - b[1]) * (b[4] - b[1]) + (b[5] - b[2]) * (b[5] - b[2])) : 0;
            if (!(i.size < 1e5f)) i.size = 0;
            float share = 1;
            i.nearest = Copy(&share, i.vob, kFarShare, 4) && share > 0 && share < 1 ? std::min(kGameDraws, kTreesAsTheGame * 0.8f * share) : kGameDraws;
        }
        i.inReach = i.kind == Kind::Mesh || i.kind == Kind::Model;
        const float r = Reach(i, g_treeReach);
        i.inReach = i.inReach && (r > kTreesAsTheGame || g_rooms) && Within(pos, cam, g_rooms ? r + 1000 : std::min(g_treeReach, r + 1000));
    }
}
}  // namespace

void RayVobsSetClassReader(VisualClassReader r) { g_reader = r; }
void RayVobAdded(void* world, void* vob) {
    World& w = g_worlds[world];
    if (!w.at.emplace(vob, w.items.size()).second) return;
    w.items.push_back({vob, nullptr, Kind::None});
    uintptr_t vtable = 0;
    w.items.back().creature = Copy(&vtable, vob, 0, sizeof(vtable)) && vtable == g2::oCNpc_vtable;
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
    if (!g_looked) LookThrough(*w, cam);
    g_looked = false;
    uint32_t n = 0;
    for (const Item& i : w->items) {
        if (!i.close || i.kind != Kind::Mesh || i.shown) continue;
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
namespace {
// How much of a tree or object is gone at the end of its reach: nothing until its last 15 %
float Gone(const float world[16], const float cam[3], float reach) {
    const float x = world[12] - cam[0], y = world[13] - cam[1], z = world[14] - cam[2];
    const float t = (sqrtf(x * x + y * y + z * z) / reach - 0.85f) / 0.15f;
    return t < 0 ? 0 : t > 1 ? 1 : t;
}
// ... and at its near end, for what the game does not draw there either: all at i.nearest, nothing a fifth farther away
float GoneNear(const Item& i, float far_) { return i.tree || g_rooms ? 0 : std::max(0.0f, std::min(1.0f, 6 - 5 * far_ / i.nearest)); }
bool InView(const float p[3], const FarView& v, float size) {
    const float x = p[0] * v.view[0] + p[1] * v.view[4] + p[2] * v.view[8] + v.view[12], z = p[0] * v.view[2] + p[1] * v.view[6] + p[2] * v.view[10] + v.view[14];
    const float wide = v.proj[0] > 0 ? v.proj[0] : 1;
    return z > -size && fabsf(x) * wide < z + size * (1 + wide);
}
// As the game lights an object that stands still (measured: docs/2026-12-26-tree-distance.md)
void Light(const void* vob, const uint32_t* lut, VobInstance* o, bool creature = false) {
    uint32_t stat = 0;
    float dir[3];
    if (!Copy(&stat, vob, 0xE4, 4)) return;
    WorldPoly ground;
    uintptr_t poly = 0;
    // One that walks: what is kept there is from where the game last drew it. It comes to halfway between the ground's light and white (measured)
    const bool walks = creature && Copy(&poly, vob, g2::Vob_GroundPoly, sizeof(poly)) && poly && ReadWorldPoly((const void*)poly, &ground);
    const bool none = !(stat >> 24);         // the game works it out when it first draws the object; in the open it comes to nearly the same everywhere
    if (none) stat = 0xFFA5A5A5;
    const uint32_t day = lut && lut[255] >> 24 ? lut[255] : 0xFFFFFFFFu;
    bool sun = Copy(dir, vob, 0xEC, sizeof(dir)) && dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] > 0.25f;
    if (walks) {
        stat = 0xFF000000;
        for (int k = 0; k < 24; k += 8) {
            uint32_t sum = 0;
            for (int n = 0; n < ground.n; ++n) sum += ground.lightStat[n] >> k & 255;
            stat |= (sum / ground.n + 255) / 2 << k;
        }
    }
    if (none) { dir[0] = 0.67f; dir[1] = -0.33f; dir[2] = -0.67f; sun = true; }
    if (walks && ground.lightmap) sun = false;   // in a room
    for (int k = 0; k < 3; ++k) {
        const float s = (stat >> (16 - 8 * k) & 255) / 255.0f, d = (day >> (16 - 8 * k) & 255) / 255.0f;
        o->ambient |= (uint32_t)(0.3f * s * d * 255 + 0.5f) << (16 - 8 * k);
        if (sun) { o->lights[0].color[k] = 0.885f * s * s * d; o->lights[0].dir[k] = dir[k]; }
    }
    if (sun) { o->lights[0].type = 3; o->lights[0].att[0] = 1; o->numLights = 1; }
}
// With its textures: here no drawing of the game's covers one that is white until they come
bool Sent(const void* mesh) { return MeshFeedRequest(mesh) && MeshFeedTexturesSent(mesh); }
// The meshes of a chest or door, which are rigid, each on a joint of its own. False: it has others, or not all are sent yet
bool Parts(Item& i) {
    if (i.partsOf != MeshFeedWorldSeq()) {
        ModelMeshSet set;
        i.parts.clear();
        const bool all = ModelFeedEnsure(i.visual, MeshFeedWorldSeq(), &set);
        if (set.skinCount || set.morphMesh) { i.partsOf = MeshFeedWorldSeq(); return false; }
        if (!all) return false;
        for (uint32_t k = 0; k < set.rigidCount; ++k) i.parts.push_back({set.rigid[k].meshId, set.rigid[k].node});
        i.partsOf = MeshFeedWorldSeq();
    }
    bool sent = !i.parts.empty();
    for (const Part& p : i.parts) sent = Sent((const void*)(uintptr_t)p.mesh) && sent;
    return sent;
}
bool ModelDrawn(const Item& i) { return i.kind == Kind::Model && ModelFrameDrawn(i.visual); }
// One object as it is seen from afar: o gets its place and how much of it is gone. inView: only if it is
bool Far(Item& i, const FarView& v, float reach, bool inView, VobInstance* o) {
    const float* cam = v.cam;
    const void* visual = nullptr;
    *o = {};
    if (!Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual)) || visual != i.visual || !Place(i.vob, o->world) || !Within(o->world + 12, cam, Reach(i, reach)) ||
        (inView && !InView(o->world + 12, v, i.tree ? kTreeSize : 2 * i.size)) || VobFrameCoveredVob(i.vob, visual) || ModelDrawn(i)) return false;
    if (!i.tree && ((!g_rooms && Within(o->world + 12, cam, i.nearest)) || VobFaded(i.vob))) return false;
    o->key = (uint32_t)(uintptr_t)i.vob;
    o->flags = VOB_FAR;
    o->transparency = Gone(o->world, cam, Reach(i, reach));
    if (i.kind == Kind::Model) return Parts(i);
    if (!Sent(visual)) return false;
    o->meshId = (uint32_t)(uintptr_t)visual;
    o->wind = VobWind(i.vob, visual);
    return true;
}
// Writes it, as many instances as it has parts; 0: no room, or its joints cannot be read
uint32_t Put(const Item& i, const VobInstance& in, VobInstance* slot, uint32_t room) {
    if (i.kind != Kind::Model) { if (room) slot[0] = in; return room ? 1 : 0; }
    static std::vector<float> nodes;
    if (i.parts.size() > room || !ReadModelNodes(i.visual, &nodes)) return 0;
    for (const Part& p : i.parts) if (p.node >= nodes.size() / 12) return 0;
    for (size_t k = 0; k < i.parts.size(); ++k) {
        const float* n = &nodes[12 * (size_t)i.parts[k].node];          // three rows, column vectors
        VobInstance& o = slot[k] = in;
        o.meshId = i.parts[k].mesh;
        o.key = in.key + 1 + (uint32_t)k;                                // inside the object, so no other's
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                o.world[4 * r + c] = n[r] * in.world[c] + n[4 + r] * in.world[4 + c] + n[8 + r] * in.world[8 + c] + (r == 3 ? in.world[12 + c] : 0);
    }
    return (uint32_t)i.parts.size();
}
}  // namespace

uint32_t RayVobFar(VobInstance* slot, uint32_t n, uint32_t have, uint32_t cap, float reach, const FarView& v) {
    World* w = Level();
    if (!w) return 0;
    const bool on = reach > kTreesAsTheGame;
    g_treeReach = on ? reach + 1000 : 0;         // looked at again every few frames
    g_rooms = v.rooms;
    LookThrough(*w, v.cam);
    g_looked = true;
    for (Item& i : w->items) i.shown = false;
    if (!on && !g_rooms) return 0;
    for (uint32_t k = 0; on && k < n; ++k) {     // the game lets them fade long before
        if (slot[k].transparency <= 0) continue;
        const auto it = w->at.find((void*)(uintptr_t)slot[k].key);
        if (it == w->at.end()) continue;
        const Item& i = w->items[it->second];
        if (!i.tree && (!i.inReach || i.creature || VobFaded(i.vob))) continue;
        if (Reach(i, reach) <= kTreesAsTheGame) continue;   // it ends where the game has it end
        const float gone = Gone(slot[k].world, v.cam, Reach(i, reach));
        if (gone < slot[k].transparency) { slot[k].transparency = gone; slot[k].flags |= VOB_FAR; }
    }
    struct Seen { Item* item; float share; size_t in; };
    static std::vector<Seen> seen;
    static std::vector<VobInstance> found;
    seen.clear(); found.clear();
    size_t parts = 0;
    for (Item& i : w->items) {
        VobInstance in;
        if (!i.inReach || i.creature || !InView(i.at, v, (i.tree ? kTreeSize : 2 * i.size) + kMoved) || !Far(i, v, reach, true, &in)) continue;   // most are not: told without a look at the game's memory
        const float x = in.world[12] - v.cam[0], y = in.world[13] - v.cam[1], z = in.world[14] - v.cam[2];
        const float away = sqrtf(x * x + y * y + z * z);
        in.transparency = std::max(in.transparency, GoneNear(i, away));
        seen.push_back({&i, away / Reach(i, reach), found.size()});
        found.push_back(in);
        parts += i.kind == Kind::Model ? i.parts.size() : 1;
    }
    const uint32_t room = cap > have ? cap - have : 0;
    if (parts > room) {                          // those that look largest
        LOG_ONCE("far objects: no room for all that are in view (%zu, room for %u)", parts, room);
        std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.share < b.share; });
    }
    uint32_t added = 0;
    for (Seen& s : seen) {
        Light(s.item->vob, v.lut, &found[s.in]);
        const uint32_t put = Put(*s.item, found[s.in], slot + have + added, room - added);
        s.item->shown = put != 0;
        added += put;
    }
    return added;
}
uint32_t RayVobFarBehind(VobInstance* slot, uint32_t cap, float reach, const FarView& v) {
    World* w = Level();
    if (!w || reach <= kTreesAsTheGame) return 0;
    uint32_t n = 0;
    for (Item& i : w->items) {
        VobInstance in;
        if (!i.inReach || !i.tree || i.shown || !Far(i, v, reach, false, &in) || Within(in.world + 12, v.cam, kRayVobReach)) continue;   // the near ones: RayVobsCommit
        if (n == cap) break;
        in.flags = VOB_RAYS_ONLY;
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
bool RayIsFlame(const void* fx) { return IsFlame(fx); }
void RayVobEach(void (*look)(void*, void*, const void*), void* ctx, bool nearOnly) {
    if (World* w = Level())
        for (const Item& i : w->items) {
            const void* visual = nullptr;
            if ((!nearOnly || i.close) && Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual))) look(ctx, i.vob, visual);
        }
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

uint32_t RayVobCreatures(float reach, const FarView& v) {
    g_creatureReach = reach > 0 ? reach + 1000 : 0;
    World* w = Level();
    if (!w || reach <= 0) return 0;
    struct Seen { const Item* item; float away; };
    static std::vector<Seen> seen;
    seen.clear();
    for (const Item& i : w->items) {
        float world[16];
        const void* visual = nullptr;
        if (!i.creature || !i.inReach || !InView(i.at, v, kCreatureSize + kMoved) || !Place(i.vob, world) || i.vob == v.hero || (!v.rooms && Within(world + 12, v.cam, kCreatureNear)) ||
            !Within(world + 12, v.cam, reach) || !InView(world + 12, v, kCreatureSize) || !Copy(&visual, i.vob, kVobVisualOffset, sizeof(visual)) || visual != i.visual ||
            ModelFrameDrawn(visual) || VobFaded(i.vob)) continue;
        const float x = world[12] - v.cam[0], y = world[13] - v.cam[1], z = world[14] - v.cam[2];
        seen.push_back({&i, sqrtf(x * x + y * y + z * z)});
    }
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.away < b.away; });   // there may be no room for all
    uint32_t n = 0;
    for (const Seen& s : seen) {
        if (n == kG2MaxModels) break;
        ModelFar f = {};
        if (!g_readModel(s.item->visual, &f)) continue;
        VobInstance light = {};
        Light(s.item->vob, v.lut, &light, true);
        f.ambient = light.ambient; f.numLights = light.numLights;
        memcpy(f.lights, light.lights, sizeof(VobLight) * light.numLights);
        f.gone = Gone(f.world, v.cam, reach);
        ModelFrameAddFar(std::move(f));
        ++n;
    }
    return n;
}
void RayVobsSetModelReader(FarModelReader r) { g_readModel = r ? r : &ModelReadFar; }
