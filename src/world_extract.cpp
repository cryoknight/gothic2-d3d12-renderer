#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <math.h>
#include <unordered_map>
#include <algorithm>
#include <string>
#include <vector>
#include "world_extract.h"
#include "ray_vobs.h"
#include "window_state.h"
#include "painted_windows.h"
#include "world_light.h"
#include "world_dump.h"
#include "world_trees.h"
#include "texture_feed.h"
#include "vob_mesh.h"
#include "render_link.h"
#include "common.h"
#include "water_probe.h"

namespace {
constexpr size_t Tree_PolyArray = 0x10, Tree_NumPolys = 0x24;
constexpr size_t Obj_Name = 0x10, Mat_Texture = 0x34, Mat_Color = 0x38, Mat_Flags = 0x70, Mat_AlphaFunc = 0x74;
constexpr size_t Tex_Flags = 0x88, Tex_NextFrame = 0x58;
constexpr uint32_t TexFlag_HasAlpha = 0x1;

uint32_t g_seq = 0;
bool g_trees = false;
float g_treeScale = 1.0f;
std::vector<std::string> g_clutter;   // upper case

std::string Upper(const char* s) {
    std::string u;
    for (; s && *s; ++s) u += (char)toupper((unsigned char)*s);
    return u;
}
struct TreeKey {
    const void* tree = nullptr;
    uintptr_t list = 0;
    int n = -1;
    bool operator==(const TreeKey& o) const { return tree == o.tree && list == o.list && n == o.n; }
};
TreeKey g_tried;       // the last tree extraction was attempted for (not retried every frame when it failed)
TreeKey g_again;       // the published level, to be sent to a new g2render from the region it still lies in
TreeKey g_published;   // the tree whose world ControlBlock::worldSeq names

template <class T> T At(const void* base, size_t off) { T v; memcpy(&v, (const uint8_t*)base + off, sizeof(T)); return v; }

bool ReadTree(const void* tree, uintptr_t* list, int* n) {
    __try {
        *list = At<uintptr_t>(tree, Tree_PolyArray);
        *n = At<int>(tree, Tree_NumPolys);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadPtr(uintptr_t list, int i, uintptr_t* out) {
    __try { *out = ((const uintptr_t*)list)[i]; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

constexpr size_t Mat_Group = 0x40;
constexpr size_t Mat_IgnoreSun = 0x78;   // bit 0 (the game leaves the others as they were in memory): drawn with a constant light at any hour (stained-glass windows)
constexpr uint32_t kSunlessLight = 0x00C8C8C8;   // that light (measured at night, 1H); alpha 0: g2render uses it as it is
constexpr uint32_t MatGroup_Water = 5;   // zTMat_Group WATER (Phase 1F probe: every water material, all blended)
enum SkipWhy : uint8_t { Keep, NoMaterial, Unreadable, Blended, Portal, Occluder };
struct MatInfo { bool skip, water, sunless; uint32_t painted; WorldMaterial m; SkipWhy why; uint32_t alphaFunc; char name[32]; TreePart part; uint32_t fall; };   // fall: 0, or its WaterBody kind
WorldSkips g_lastSkips = {};
struct Doorway { float plane[4], low[3], high[3]; };
std::vector<Doorway> g_doorways;           // of the last level read
void AddDoorway(const WorldPoly& p, std::vector<Doorway>* to) {
    Doorway d = {};
    for (int k = 0; k < 3; ++k) d.low[k] = d.high[k] = p.pos[0][k];
    for (int i = 0; i < p.n; ++i) {               // Newell: any flat polygon
        const float *a = p.pos[i], *b = p.pos[(i + 1) % p.n];
        for (int k = 0; k < 3; ++k) {
            d.plane[k] += (a[(k + 1) % 3] - b[(k + 1) % 3]) * (a[(k + 2) % 3] + b[(k + 2) % 3] - 2 * p.pos[0][(k + 2) % 3]);
            d.low[k] = (std::min)(d.low[k], a[k]); d.high[k] = (std::max)(d.high[k], a[k]);
        }
    }
    const float l = sqrtf(d.plane[0] * d.plane[0] + d.plane[1] * d.plane[1] + d.plane[2] * d.plane[2]);
    if (!(l > 1)) return;
    for (int k = 0; k < 3; ++k) { d.plane[k] /= l; d.plane[3] += d.plane[k] * p.pos[0][k]; }
    to->push_back(d);
}
// The game's waterfalls; what stands around them (…_WATERFALL_SURROUNDING, …MOSS) is rock.
uint32_t FallKindOf(const char* tex) {
    if (_strnicmp(tex, "OWODWFALL", 9) && _strnicmp(tex, "WATERFALL_A", 11)) return 0;
    return strstr(tex, "HITSURFACE") ? WATER_SPLASH : WATER_FALL;
}
bool ReadMatInfo(uintptr_t mat, MatInfo* out) {
    memset(out, 0, sizeof(*out));
    if (!mat) { out->skip = true; out->why = NoMaterial; return true; }
    uint32_t alphaFunc = 0, texFlags = 0, group = 0;
    __try {
        group = At<uint32_t>((void*)mat, Mat_Group);
        out->m.texId = At<uint32_t>((void*)mat, Mat_Texture);
        out->m.color = At<uint32_t>((void*)mat, Mat_Color);
        out->m.flags = At<uint32_t>((void*)mat, Mat_Flags);
        alphaFunc = At<uint8_t>((void*)mat, Mat_AlphaFunc);   // one byte: the next bytes are other fields
        out->sunless = At<uint8_t>((void*)mat, Mat_IgnoreSun) & 1;
        if (out->m.texId) texFlags = At<uint32_t>((void*)(uintptr_t)out->m.texId, Tex_Flags);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    char* name = out->name;
    ReadZString((const uint8_t*)mat + Obj_Name, name, sizeof(out->name));
    out->alphaFunc = alphaFunc;
    char texName[64] = {};
    if (out->m.texId) ReadZString((const uint8_t*)(uintptr_t)out->m.texId + Obj_Name, texName, sizeof(texName));
    out->painted = PaintedKindOf(texName);
    out->part = TreePartOf(texName);
    if (out->part == TREEPART_NONE) out->part = TreePartOf(name);
    out->m.treePart = LevelTreePart(out->part, texName);
    out->m.clutter = out->part == TREEPART_NONE && !(texFlags & TexFlag_HasAlpha) &&
                     (IsClutterGround(texName) || IsClutterGround(name)) ? 1 : 0;
    if (!out->m.clutter && out->part == TREEPART_NONE && !(texFlags & TexFlag_HasAlpha) && IsForestGround(texName)) out->m.clutter = 2;
    out->m.land = out->part == TREEPART_NONE && !(texFlags & TexFlag_HasAlpha) && IsNaturalGround(texName) ? 1 : IsNature(texName) ? 2 : 0;
    out->m.rock = out->m.land == 1 && IsRock(texName);
    // zTRnd_AlphaBlendFunc: 0 material default, 1 none; 2.. blend/add/sub/mul stay on the stream. "P:" portals and
    // GHOSTOCCLUDER polygons (invisible occluders, session DM-3) are never drawn by the game.
    out->skip = alphaFunc > 1 || (name[0] == 'P' && name[1] == ':') || _stricmp(name, "GHOSTOCCLUDER") == 0;
    out->fall = FallKindOf(texName);
    out->water = out->skip && alphaFunc > 1 && (group == MatGroup_Water || out->fall);   // drawn by g2render's water pass
    out->m.fall = out->fall && !out->skip;
    out->why = !out->skip ? Keep : (name[0] == 'P' && name[1] == ':') ? Portal : alphaFunc > 1 ? Blended : Occluder;
    out->m.alphaMode = (texFlags & TexFlag_HasAlpha) ? WORLD_ALPHA_TEST : WORLD_OPAQUE;
    return true;
}

size_t Align16(size_t x) { return (x + 15) & ~(size_t)15; }

// Water polygons, gathered in pass 1 and grouped into bodies: polygons of one material that share a vertex position.
struct WaterPoly { uintptr_t mat; uint32_t fall; uint8_t n; WaterVertex v[kMaxPolyVerts]; };
struct WaterBuild {
    std::vector<WaterPoly> polys;
    std::vector<uint32_t> order;            // polygon indices, body by body
    std::vector<WaterBody> bodies;
    uint32_t vtx = 0, idx = 0;
};
uint32_t Find(std::vector<uint32_t>& p, uint32_t x) { while (p[x] != x) x = p[x] = p[p[x]]; return x; }
uint64_t PosKey(uintptr_t mat, const float* q) {
    const int64_t x = (int64_t)floorf(q[0] + 0.5f), y = (int64_t)floorf(q[1] + 0.5f), z = (int64_t)floorf(q[2] + 0.5f);
    return ((uint64_t)mat * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)(x & 0x1FFFFF) << 42) ^ ((uint64_t)(y & 0x1FFFFF) << 21) ^ (uint64_t)(z & 0x1FFFFF);
}
void BuildWaterBodies(WaterBuild* w) {
    const uint32_t n = (uint32_t)w->polys.size();
    std::vector<uint32_t> parent(n);
    for (uint32_t i = 0; i < n; ++i) parent[i] = i;
    std::unordered_map<uint64_t, uint32_t> at;
    for (uint32_t i = 0; i < n; ++i)
        for (int k = 0; k < w->polys[i].n; ++k) {
            auto r = at.emplace(PosKey(w->polys[i].mat, w->polys[i].v[k].pos), i);
            if (!r.second) { uint32_t a = Find(parent, i), b = Find(parent, r.first->second); if (a != b) parent[a] = b; }
        }
    std::unordered_map<uint32_t, uint32_t> bodyOf;   // root -> body
    std::vector<std::vector<uint32_t>> members;
    for (uint32_t i = 0; i < n; ++i) {
        auto r = bodyOf.emplace(Find(parent, i), (uint32_t)members.size());
        if (r.second) members.emplace_back();
        members[r.first->second].push_back(i);
    }
    for (auto& m : members) {
        WaterBody b = {};
        MaterialWaterInfo mi = {};
        ReadMaterialWaterInfo((const void*)w->polys[m[0]].mat, &mi);
        WorldMaterial wm; bool skip;
        b.texId = ReadWorldMaterial(w->polys[m[0]].mat, &wm, &skip) ? wm.texId : 0;
        b.firstIndex = w->idx;
        b.flow[0] = mi.flow[0]; b.flow[1] = mi.flow[1];
        b.waveSpeed = mi.waveSpeed; b.waveAmp = mi.waveMode ? mi.waveMaxAmp : 0; b.waveGrid = mi.waveGrid;
        for (int k = 0; k < 3; ++k) { b.boundsMin[k] = 3e38f; b.boundsMax[k] = -3e38f; }
        double ySum = 0; uint32_t yN = 0;
        for (uint32_t i : m) {
            const WaterPoly& p = w->polys[i];
            for (int v = 0; v < p.n; ++v) {
                for (int k = 0; k < 3; ++k) {
                    if (p.v[v].pos[k] < b.boundsMin[k]) b.boundsMin[k] = p.v[v].pos[k];
                    if (p.v[v].pos[k] > b.boundsMax[k]) b.boundsMax[k] = p.v[v].pos[k];
                }
                ySum += p.v[v].pos[1]; ++yN;
            }
            w->order.push_back(i);
            w->vtx += p.n;
            w->idx += 3u * (p.n - 2u);
        }
        b.indexCount = w->idx - b.firstIndex;
        b.level = yN ? (float)(ySum / yN) : 0.0f;
        const float extent = fmaxf(b.boundsMax[0] - b.boundsMin[0], b.boundsMax[2] - b.boundsMin[2]);
        // Phase 1F rulings (b) and kind: flowing -> river; engine waves or wider than 100 m -> sea; under 20 m -> pond
        b.kind = (b.flow[0] != 0 || b.flow[1] != 0) ? WATER_RIVER
               : (mi.waveMode != 0 || extent > 10000.0f) ? WATER_SEA
               : extent < 2000.0f ? WATER_POND : WATER_LAKE;
        if (const uint32_t fall = w->polys[m[0]].fall) b.kind = fall;
        w->bodies.push_back(b);
    }
}
}  // namespace

bool ReadWorldMaterial(uintptr_t mat, WorldMaterial* m, bool* skip) {
    MatInfo mi;
    if (!ReadMatInfo(mat, &mi)) return false;
    *m = mi.m;
    *skip = mi.skip;
    return true;
}

float MaterialShine(uintptr_t mat) {
    __try {
        if (!mat || !(At<uint32_t>((void*)mat, Mat_Flags) & 0x40)) return 0;   // zCMaterial: environment mapping on
        const float s = At<float>((void*)mat, 0x6C);
        return s > 0 && s <= 1 ? s : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool ReadBlendMaterial(uintptr_t mat, WorldMaterial* m) {
    MatInfo mi;
    if (!mat || !ReadMatInfo(mat, &mi)) return false;
    const bool blendFunc = mi.why == Blended && mi.alphaFunc == 2;                         // zRND_ALPHA_FUNC_BLEND
    const bool seeThrough = !mi.skip && (mi.m.color >> 24) < 255;                          // the engine blends these too
    if (!blendFunc && !seeThrough) return false;
    *m = mi.m;
    m->alphaMode = WORLD_BLEND;
    return true;
}

WorldSkips WorldExtractLastSkips() { return g_lastSkips; }

bool WorldExtract(void* tree, uint8_t* blob, size_t cap, WorldHeader* out) {
    uintptr_t list = 0;
    int n = 0;
    if (!ReadTree(tree, &list, &n) || !list || n <= 0) { Log("world: no polygons (tree %p)", tree); return false; }

    // pass 1: which polygons, their group, and the counts
    std::unordered_map<uintptr_t, int> matSlot;          // material ptr -> index in mats, -1 = skipped
    std::vector<WorldMaterial> mats;
    std::unordered_map<uint64_t, uint32_t> groupOf;      // (matIndex, lmTex) -> group
    struct G { uint32_t mat, lm, vtx, idx; };
    std::vector<G> groups;
    struct P { uintptr_t ptr; uint32_t group; uint32_t n; uint32_t treePoly; };   // treePoly: index + 1 in treePolys
    std::vector<TreePoly> treePolys;
    std::vector<TreePart> matPart;                       // per mats entry
    std::vector<bool> matSunless;                        // per mats entry
    std::vector<uint32_t> matPainted;                    // windows on its picture: PaintedKindOf
    std::unordered_map<uintptr_t, uint32_t> falls;       // material -> WATER_FALL or WATER_SPLASH
    std::vector<P> polys;
    polys.reserve((size_t)n);
    uint32_t bad = 0, skipped = 0;
    WorldSkips why = {};
    struct SkipMat { uint32_t polys; uint32_t alphaFunc; SkipWhy why; std::string name; };
    std::unordered_map<uintptr_t, SkipMat> skipMats;   // the log names the materials that skip the most polygons
    WaterBuild water;
    struct Blend { uint32_t polys = 0; float bmin[3] = {3e38f, 3e38f, 3e38f}, bmax[3] = {-3e38f, -3e38f, -3e38f}; };
    std::unordered_map<uintptr_t, Blend> blended;   // [Debug] WaterProbe: skipped blended materials
    WorldPoly wp;
    std::vector<Doorway> doorways;
    for (int i = 0; i < n; ++i) {
        uintptr_t pp = 0;
        if (!ReadPtr(list, i, &pp) || !pp || !ReadWorldPoly((const void*)pp, &wp)) { ++bad; continue; }
        if (wp.n < 3) { ++skipped; ++why.tooFew; continue; }
        auto it = matSlot.find(wp.material);
        int slot;
        if (it != matSlot.end()) slot = it->second;
        else {
            MatInfo mi;
            if (!ReadMatInfo(wp.material, &mi)) { memset(&mi, 0, sizeof(mi)); mi.skip = true; mi.why = Unreadable; }
            if (mi.skip && !mi.water) skipMats[wp.material] = {0, mi.alphaFunc, mi.why, mi.name};
            slot = mi.water ? -2 : mi.skip ? -1 : (int)mats.size();
            if (!mi.skip) { mats.push_back(mi.m); matPart.push_back(mi.part); matSunless.push_back(mi.sunless); matPainted.push_back(mi.painted); }
            matSlot[wp.material] = slot;
            if (mi.fall) falls[wp.material] = mi.fall;
        }
        const auto fall = falls.empty() ? falls.end() : falls.find(wp.material);
        if (slot == -2 || (slot >= 0 && fall != falls.end())) {   // a solid fall is also the level's: for the original water
            WaterPoly p = {};
            p.mat = wp.material;
            p.fall = fall != falls.end() ? fall->second : 0;
            p.n = wp.n;
            for (int v = 0; v < wp.n; ++v) {
                memcpy(p.v[v].pos, wp.pos[v], 12);
                p.v[v].uv[0] = wp.uv[v][0]; p.v[v].uv[1] = wp.uv[v][1];
                p.v[v].color = wp.lightStat[v];
            }
            water.polys.push_back(p);
            if (slot == -2) continue;
        }
        if (slot < 0) {
            ++skipped;
            SkipMat& sm = skipMats[wp.material];
            ++sm.polys;
            switch (sm.why) {
                case NoMaterial: ++why.noMaterial; break;
                case Unreadable: ++why.unreadable; break;
                case Blended: ++why.blended; break;
                case Portal: ++why.portal; AddDoorway(wp, &doorways); break;
                default: ++why.occluder; break;
            }
            if (WaterProbeEnabled()) {
                Blend& b = blended[wp.material];
                ++b.polys;
                for (int v = 0; v < wp.n; ++v)
                    for (int k = 0; k < 3; ++k) {
                        if (wp.pos[v][k] < b.bmin[k]) b.bmin[k] = wp.pos[v][k];
                        if (wp.pos[v][k] > b.bmax[k]) b.bmax[k] = wp.pos[v][k];
                    }
            }
            continue;
        }
        const uint32_t lm = (uint32_t)wp.lmTexture;
        const uint64_t key = ((uint64_t)(uint32_t)slot << 32) | lm;
        auto gi = groupOf.find(key);
        uint32_t g;
        if (gi != groupOf.end()) g = gi->second;
        else { g = (uint32_t)groups.size(); groupOf[key] = g; groups.push_back({(uint32_t)slot, lm, 0, 0}); }
        groups[g].vtx += wp.n;
        groups[g].idx += 3u * (wp.n - 2u);
        uint32_t tp = 0;
        if (g_trees && matPart[slot] != TREEPART_NONE && !lm) {
            TreePoly t;
            t.part = matPart[slot]; t.n = wp.n;
            memcpy(t.pos, wp.pos, (size_t)wp.n * 12);
            treePolys.push_back(t);
            tp = (uint32_t)treePolys.size();
        }
        polys.push_back({pp, g, wp.n, tp});
    }
    for (auto& kv : blended) WaterProbeNoteMaterial((const void*)kv.first, kv.second.polys, kv.second.bmin, kv.second.bmax);
    uint64_t vtxCount = 0, idxCount = 0;
    for (auto& g : groups) { vtxCount += g.vtx; idxCount += g.idx; }

    std::vector<uint32_t> treeOf;
    std::vector<WorldTree> trees;
    const DWORD treeT0 = GetTickCount();
    GroupTrees(treePolys, g_treeScale, &treeOf, &trees);
    if (!treePolys.empty())
        Log("world: %u swaying trees in the level mesh (%u polygons, %lu ms)", (unsigned)trees.size() - 1,
            (unsigned)treePolys.size(), GetTickCount() - treeT0);

    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC;
    h.vtxCount = (uint32_t)vtxCount;
    h.idxCount = (uint32_t)idxCount;
    h.matCount = (uint32_t)mats.size();
    h.groupCount = (uint32_t)groups.size();
    size_t at = Align16(sizeof(WorldHeader));
    h.vtxOffset = at; at = Align16(at + (size_t)vtxCount * sizeof(WorldVertex));
    h.idxOffset = at; at = Align16(at + (size_t)idxCount * 4);
    h.matOffset = at; at = Align16(at + mats.size() * sizeof(WorldMaterial));
    h.groupOffset = at; at = Align16(at + groups.size() * sizeof(WorldGroup));
    BuildWaterBodies(&water);
    h.waterVtxCount = water.vtx;
    h.waterIdxCount = water.idx;
    h.waterBodyCount = (uint32_t)water.bodies.size();
    h.waterVtxOffset = at; at = Align16(at + (size_t)water.vtx * sizeof(WaterVertex));
    h.waterIdxOffset = at; at = Align16(at + (size_t)water.idx * 4);
    h.waterBodyOffset = at; at = Align16(at + water.bodies.size() * sizeof(WaterBody));
    h.treeCount = (uint32_t)trees.size();
    h.treeOffset = at; at += trees.size() * sizeof(WorldTree);
    static std::vector<WorldWindow> windows;
    windows.resize(kG2MaxWindows);
    windows.resize(RayVobWindows(windows.data(), kG2MaxWindows));
    const uint32_t mostWindows = std::any_of(matPainted.begin(), matPainted.end(), [](uint32_t k) { return k != 0; }) ? kG2MaxWindows : (uint32_t)windows.size();
    at = (size_t)G2WindowsOffset(h) + sizeof(WorldWindowTable) + mostWindows * sizeof(WorldWindow);   // the painted ones are looked for when the level is written
    if (vtxCount > 0xFFFFFFF0ull || at > cap) {
        Log("world: blob too small (%llu MB needed, %llu MB available) - the world stays on the stream",
            (unsigned long long)(at >> 20) + 1, (unsigned long long)(cap >> 20));
        return false;
    }

    // pass 2: write
    ((WorldHeader*)blob)->worldSeq = 0;
    MemoryBarrier();
    std::vector<uint32_t> vtxAt(groups.size()), idxAt(groups.size());
    WorldGroup* outGroups = (WorldGroup*)(blob + h.groupOffset);
    for (uint32_t g = 0, v = 0, ix = 0; g < groups.size(); ++g) {
        vtxAt[g] = v; idxAt[g] = ix;
        outGroups[g] = {groups[g].mat, groups[g].lm, ix, groups[g].idx};
        v += groups[g].vtx; ix += groups[g].idx;
    }
    memcpy(blob + h.matOffset, mats.data(), mats.size() * sizeof(WorldMaterial));
    memcpy(blob + h.treeOffset, trees.data(), trees.size() * sizeof(WorldTree));
    WorldVertex* vout = (WorldVertex*)(blob + h.vtxOffset);
    uint32_t* iout = (uint32_t*)(blob + h.idxOffset);
    float bmin[3] = {3e38f, 3e38f, 3e38f}, bmax[3] = {-3e38f, -3e38f, -3e38f};
    uint32_t lost = 0;
    LightReset();   // the light learner matches stream vertices against this world's positions
    for (auto& pg : polys) {
        const uint32_t g = pg.group;
        // the counts were fixed in pass 1; a polygon that changed since is written degenerate (all zero)
        const uint32_t nv = pg.n;
        bool ok = ReadWorldPoly((const void*)pg.ptr, &wp) && wp.n == nv;
        if (!ok) ++lost;
        const uint32_t base = vtxAt[g];
        const bool sunless = matSunless[groups[g].mat] && !groups[g].lm;
        for (uint32_t i = 0; i < nv; ++i) {
            WorldVertex& o = vout[base + i];
            memset(&o, 0, sizeof(o));
            if (!ok) continue;
            memcpy(o.pos, wp.pos[i], 12);
            memcpy(o.nrm, wp.nrm[i], 12);
            o.uv[0] = wp.uv[i][0]; o.uv[1] = wp.uv[i][1];
            o.color = sunless ? kSunlessLight : wp.lightStat[i] | 0xFF000000u;
            o.tree = pg.treePoly ? treeOf[pg.treePoly - 1] : 0;
            if (wp.lightmap) {
                const float q[3] = {wp.pos[i][0] - wp.lmOrigin[0], wp.pos[i][1] - wp.lmOrigin[1], wp.pos[i][2] - wp.lmOrigin[2]};
                o.lmuv[0] = q[0] * wp.lmRight[0] + q[1] * wp.lmRight[1] + q[2] * wp.lmRight[2];
                o.lmuv[1] = q[0] * wp.lmUp[0] + q[1] * wp.lmUp[1] + q[2] * wp.lmUp[2];
            }
            if (sunless) LightExcludePosition(o.pos);
            else LightAddWorldVertex(o.pos, o.color, wp.lightmap != 0, o.uv, o.lmuv, (const void*)wp.feature[i]);
            for (int a = 0; a < 3; ++a) {
                if (o.pos[a] < bmin[a]) bmin[a] = o.pos[a];
                if (o.pos[a] > bmax[a]) bmax[a] = o.pos[a];
            }
        }
        for (uint32_t t = 1; t + 1 < nv; ++t) {
            iout[idxAt[g]++] = base;
            iout[idxAt[g]++] = base + t;
            iout[idxAt[g]++] = base + t + 1;
        }
        vtxAt[g] += nv;
    }
    {
        std::vector<PaintedGroup> pg(groups.size());
        for (size_t g = 0; g < groups.size(); ++g) pg[g] = {matPainted[groups[g].mat], outGroups[g].firstIndex, outGroups[g].indexCount};
        const uint32_t had = (uint32_t)windows.size();
        const DWORD t0 = GetTickCount();
        windows.resize(mostWindows);
        windows.resize(had + PaintedFind(vout, iout, pg.data(), (uint32_t)pg.size(), windows.data() + had, mostWindows - had));
        Log("world: %u windows and %u painted ones, %lu ms", had, (uint32_t)windows.size() - had, GetTickCount() - t0);
    }
    WindowsSet(windows.data(), (uint32_t)windows.size());
    WorldWindowTable wt = {G2WINDOWS_MAGIC, (uint32_t)windows.size(), {}};
    for (size_t m = 0; m < mats.size(); ++m) if (matPainted[m]) wt.picture[matPainted[m] - WINDOW_PAINTED_RICH] = mats[m].texId;
    memcpy(blob + G2WindowsOffset(h), &wt, sizeof(wt));
    memcpy(blob + G2WindowsOffset(h) + sizeof(wt), windows.data(), windows.size() * sizeof(WorldWindow));
    {   // water: body by body, fanned like the world (already read in pass 1)
        WaterVertex* wv = (WaterVertex*)(blob + h.waterVtxOffset);
        uint32_t* wi = (uint32_t*)(blob + h.waterIdxOffset);
        uint32_t v = 0, ix = 0;
        for (uint32_t i : water.order) {
            const WaterPoly& p = water.polys[i];
            memcpy(wv + v, p.v, p.n * sizeof(WaterVertex));
            for (uint32_t t = 1; t + 1 < p.n; ++t) { wi[ix++] = v; wi[ix++] = v + t; wi[ix++] = v + t + 1; }
            v += p.n;
        }
        memcpy(blob + h.waterBodyOffset, water.bodies.data(), water.bodies.size() * sizeof(WaterBody));
    }
    memcpy(h.boundsMin, bmin, sizeof(bmin));
    memcpy(h.boundsMax, bmax, sizeof(bmax));
    h.worldSeq = ++g_seq;
    WorldHeader tmp = h;
    tmp.worldSeq = 0;
    memcpy(blob, &tmp, sizeof(tmp));
    MemoryBarrier();
    ((WorldHeader*)blob)->worldSeq = h.worldSeq;
    *out = h;
    Log("world: extracted %u polygons (%u unreadable, %u skipped, %u changed): %u vertices, %u indices, %u materials, %u groups, %llu MB",
        (unsigned)polys.size(), bad, skipped, lost, h.vtxCount, h.idxCount, h.matCount, h.groupCount, (unsigned long long)(at >> 20));
    g_lastSkips = why;
    g_doorways.swap(doorways);
    Log("world: skipped polygons: %u under 3 vertices, %u without material, %u unreadable material, %u blended, %u portals, %u occluders",
        why.tooFew, why.noMaterial, why.unreadable, why.blended, why.portal, why.occluder);
    {
        std::vector<const SkipMat*> top;
        for (auto& kv : skipMats) if (kv.second.polys) top.push_back(&kv.second);
        std::sort(top.begin(), top.end(), [](const SkipMat* a, const SkipMat* b) { return a->polys > b->polys; });
        for (size_t k = 0; k < top.size() && k < 8; ++k)
            Log("  %6u polygons: %s (alphaFunc %u, %s)", top[k]->polys, top[k]->name.c_str(), top[k]->alphaFunc,
                top[k]->why == Blended ? "blended" : top[k]->why == Portal ? "portal" : top[k]->why == Occluder ? "occluder" :
                top[k]->why == Unreadable ? "unreadable" : "no material");
    }
    return true;
}

static std::vector<uint32_t> g_fallTex;    // those of waterfalls among them
static std::vector<uint32_t> g_waterTex;   // the published world's water textures (the first frame of an animated one)
static uint32_t NextAniFrame(uint32_t tex, bool first) {   // 0: not animated (only the first frame says), no more, unreadable
    __try {
        const uint8_t* t = (const uint8_t*)(uintptr_t)tex;
        return !first || (*(const uint32_t*)(t + Tex_Flags) & 2) ? *(const uint32_t*)(t + Tex_NextFrame) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool WorldPublish(void* tree, uint8_t* world, size_t cap, ControlBlock* c, int minPolys) {
    TreeKey k;
    k.tree = tree;
    if (!c || !ReadTree(tree, &k.list, &k.n) || k.n < minPolys) return false;   // menus and small trees: not the world
    if (k == g_published) return true;
    if (k == g_tried) return false;            // this tree failed to extract: the stream draws it
    const bool again = k == g_again;
    g_again = TreeKey();
    // a new level: withdraw the old world first, so g2render's copy of it can never be composited under this camera
    c->worldSeq = 0;
    MemoryBarrier();
    TextureFeedReset();   // also when this level cannot be extracted: the old one's textures may be freed
    g_published = TreeKey();
    g_tried = k;
    WorldHeader h;
    const DWORD t0 = GetTickCount();
    if (again) {
        ((WorldHeader*)world)->worldSeq = ++g_seq;
        memcpy(&h, world, sizeof(h));
    } else if (!WorldExtract(tree, world, cap, &h)) return false;
    MeshFeedReset(h.worldSeq);   // vob meshes are sent again for this world (g2render drops the old ones)
    const WorldMaterial* mats = (const WorldMaterial*)(world + h.matOffset);
    const WorldGroup* groups = (const WorldGroup*)(world + h.groupOffset);
    for (uint32_t i = 0; i < h.matCount; ++i) if (mats[i].texId) TextureFeedTrack(mats[i].texId);
    for (uint32_t i = 0; i < h.groupCount; ++i) if (groups[i].lmTexId) TextureFeedTrack(groups[i].lmTexId);
    const WaterBody* bodies = (const WaterBody*)(world + h.waterBodyOffset);
    g_waterTex.clear();
    g_fallTex.clear();
    for (uint32_t i = 0; i < h.waterBodyCount; ++i) {
        if (!bodies[i].texId) continue;
        if (bodies[i].kind >= WATER_FALL && std::find(g_fallTex.begin(), g_fallTex.end(), bodies[i].texId) == g_fallTex.end()) g_fallTex.push_back(bodies[i].texId);
        TextureFeedTrack(bodies[i].texId);
        if (std::find(g_waterTex.begin(), g_waterTex.end(), bodies[i].texId) == g_waterTex.end()) g_waterTex.push_back(bodies[i].texId);
    }
    MemoryBarrier();
    c->worldSeq = h.worldSeq;
    g_published = k;
    Log("world: published world %u in %lu ms", h.worldSeq, GetTickCount() - t0);
    return true;
}

bool WorldIsWaterSurface(void* surface, bool falls) {
    if (!surface || !g_published.tree) return false;
    // the game draws an animated texture with one of its frames, linked one to the next when it is loaded
    for (uint32_t id : falls ? g_fallTex : g_waterTex) {
        uint32_t frame = id;
        for (int n = 0; frame && n < 256; ++n) {
            if (TextureSurface(frame) == surface) return true;
            frame = NextAniFrame(frame, n == 0);
            if (frame == id) break;
        }
    }
    return false;
}

bool WorldOnBspRender(void* tree) {
    if (!LinkAlive()) return false;
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    const size_t ring = (size_t)G2WorldRegionOffset(size);
    if (!blob || ring >= size) return false;
    return WorldPublish(tree, blob + ring, size - ring, LinkControl(), 1000);
}

void WorldTreesEnable(bool on, float scale) { g_trees = on; g_treeScale = scale >= 0 && scale <= 10 ? scale : 1.0f; }
void WorldClutterMaterials(const char* list) {
    g_clutter.clear();
    std::string part;
    for (const char* p = list ? list : ""; ; ++p) {
        if (*p && *p != ',') { if (*p != ' ' || !part.empty()) part += *p; continue; }
        while (!part.empty() && part.back() == ' ') part.pop_back();
        if (!part.empty()) g_clutter.push_back(Upper(part.c_str()));
        part.clear();
        if (!*p) break;
    }
}
bool IsClutterGround(const char* name) {
    const std::string u = Upper(name);
    for (const char* no : {"DECAL", "SPITZEN", "TRANS"}) if (u.find(no) != std::string::npos) return false;
    for (const std::string& c : g_clutter) if (u.find(c) != std::string::npos) return true;
    return false;
}
bool IsForestGround(const char* texture) {
    const std::string u = Upper(texture);
    return (u.find("DARKWOOD_BODEN") != std::string::npos || u.find("NATURE_WBODEN") != std::string::npos) && u.find("TRANS") == std::string::npos && u.find("DECAL") == std::string::npos;
}
bool IsNaturalGround(const char* texture) {
    std::string u = Upper(texture);
    for (size_t at; (at = u.find("DARKWOOD")) != std::string::npos;) u.erase(at + 4, 4);   // the name of a forest, not wood
    for (const char* no : {"TREE", "BARK", "BRANCH", "NEEDLE", "LEAV", "PLANT", "FARN", "BUSH", "DECAL", "CACTUS", "CRYSTAL", "PALM", "PINE", "MOSS", "LIANA", "BERRY", "FISH", "SKATE", "PILZ",
                           "STAIRS", "SIGN", "SWAMP_A", "SWAMPWATER", "NATURE_WATER", "HITSURFACE", "STREAM_01", "CITY", "HAFENKAI", "MONASTERY", "DIELEN", "TEMPLE", "WOODBEAM", "WOODFENCE",
                           "WOODWALL", "HOUSEWALL", "HARBOUR", "NATURE_ROOT", "FLOWER", "BRETT", "HUT", "ROOF", "DOOR", "MAYA"})
        if (u.find(no) != std::string::npos) return false;
    for (const char* yes : {"NATURE", "GROUND", "ROCK", "MOUNTAIN", "CAVEWALL", "CANYONWALL", "OW_SURFACE", "DRAGON_SNOW", "DRAGON_VOLCANO", "DRAGON_ICECAVE", "DRAGON_PATH", "DRAGON_TRANS"}) if (u.find(yes) != std::string::npos) return true;
    if (u.find("ODFL") != std::string::npos || u.find("ODWA") != std::string::npos || u.find("ODPA") != std::string::npos)   // Gothic 1's outdoor floors, walls and paths: of anything
        for (const char* yes : {"GRAS", "SAND", "STRAND", "DIRT", "MUD", "WALD", "UNDERWATER", "SWAMP", "DARKSTONE"}) if (u.find(yes) != std::string::npos) return true;
    return false;
}
bool IsRock(const char* texture) {
    const std::string u = Upper(texture);
    if (!IsNaturalGround(texture)) return false;
    for (const char* no : {"GROUND", "BODEN", "PATH", "GRAS", "SAND", "SNOW", "ICE", "DIRT", "MUD", "WALD", "SWAMP", "TRANS"}) if (u.find(no) != std::string::npos) return false;
    for (const char* yes : {"STEIN", "FELS", "ROCK", "CAVEWALL", "CANYONWALL", "MOUNTAIN", "DARKSTONE"}) if (u.find(yes) != std::string::npos) return true;
    return false;
}
bool IsNature(const char* texture) {
    const std::string u = Upper(texture);
    if (IsNaturalGround(texture)) return true;
    for (const char* no : {"CITY", "MONASTERY", "HARBOUR", "MAYA", "TEMPLE", "HOUSE", "WOODWALL", "WOODBEAM", "WOODFENCE", "ROOF", "DOOR", "DIELEN", "HUT", "BRETT", "STAIRS"}) if (u.find(no) != std::string::npos) return false;
    for (const char* yes : {"NATURE", "MOSS", "CRYSTAL", "ROCK", "CAVE", "LIANA", "ROOT"}) if (u.find(yes) != std::string::npos) return true;
    return false;
}
void WorldSendAgain(ControlBlock* c) {
    if (c) c->worldSeq = 0;
    MemoryBarrier();
    if (g_published.tree) { g_again = g_published; g_tried = TreeKey(); }   // else: none yet, or already waiting
    g_published = TreeKey();
    TextureFeedReset();
    MeshFeedReset(0);
}
bool WorldIsDoorway(const float (*pos)[3], int n) {
    // caught on the screen and turned back: some centimetres off far away
    constexpr float kOff = 6;
    for (const Doorway& d : g_doorways) {
        bool in = n > 0;
        for (int i = 0; i < n && in; ++i) {
            const float* p = pos[i];
            in = fabsf(p[0] * d.plane[0] + p[1] * d.plane[1] + p[2] * d.plane[2] - d.plane[3]) < kOff;
            for (int k = 0; k < 3; ++k) in = in && p[k] > d.low[k] - kOff && p[k] < d.high[k] + kOff;
        }
        if (in) return true;
    }
    return false;
}
void WorldForget() { g_again = g_tried = TreeKey(); g_published = TreeKey(); }
