#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <unordered_map>
#include <vector>
#include "world_extract.h"
#include "world_light.h"
#include "world_dump.h"
#include "texture_feed.h"
#include "vob_mesh.h"
#include "render_link.h"
#include "common.h"
#include "water_probe.h"

namespace {
constexpr size_t Tree_PolyArray = 0x10, Tree_NumPolys = 0x24;
constexpr size_t Obj_Name = 0x10, Mat_Texture = 0x34, Mat_Color = 0x38, Mat_Flags = 0x70, Mat_AlphaFunc = 0x74;
constexpr size_t Tex_Flags = 0x88;
constexpr uint32_t TexFlag_HasAlpha = 0x1;

uint32_t g_seq = 0;
struct TreeKey {
    const void* tree = nullptr;
    uintptr_t list = 0;
    int n = -1;
    bool operator==(const TreeKey& o) const { return tree == o.tree && list == o.list && n == o.n; }
};
TreeKey g_tried;       // the last tree extraction was attempted for (not retried every frame when it failed)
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

struct MatInfo { bool skip; WorldMaterial m; };
bool ReadMatInfo(uintptr_t mat, MatInfo* out) {
    memset(out, 0, sizeof(*out));
    if (!mat) { out->skip = true; return true; }
    uint32_t alphaFunc = 0, texFlags = 0;
    __try {
        out->m.texId = At<uint32_t>((void*)mat, Mat_Texture);
        out->m.color = At<uint32_t>((void*)mat, Mat_Color);
        out->m.flags = At<uint32_t>((void*)mat, Mat_Flags);
        alphaFunc = At<uint32_t>((void*)mat, Mat_AlphaFunc);
        if (out->m.texId) texFlags = At<uint32_t>((void*)(uintptr_t)out->m.texId, Tex_Flags);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    char name[32];
    ReadZString((const uint8_t*)mat + Obj_Name, name, sizeof(name));
    // zTRnd_AlphaBlendFunc: 0 material default, 1 none; 2.. blend/add/sub/mul stay on the stream. "P:" portals and
    // GHOSTOCCLUDER polygons (invisible occluders, session DM-3) are never drawn by the game.
    out->skip = alphaFunc > 1 || (name[0] == 'P' && name[1] == ':') || _stricmp(name, "GHOSTOCCLUDER") == 0;
    out->m.alphaMode = (texFlags & TexFlag_HasAlpha) ? WORLD_ALPHA_TEST : WORLD_OPAQUE;
    return true;
}

size_t Align16(size_t x) { return (x + 15) & ~(size_t)15; }
}  // namespace

bool ReadWorldMaterial(uintptr_t mat, WorldMaterial* m, bool* skip) {
    MatInfo mi;
    if (!ReadMatInfo(mat, &mi)) return false;
    *m = mi.m;
    *skip = mi.skip;
    return true;
}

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
    struct P { uintptr_t ptr; uint32_t group; uint32_t n; };
    std::vector<P> polys;
    polys.reserve((size_t)n);
    uint32_t bad = 0, skipped = 0;
    struct Blend { uint32_t polys = 0; float bmin[3] = {3e38f, 3e38f, 3e38f}, bmax[3] = {-3e38f, -3e38f, -3e38f}; };
    std::unordered_map<uintptr_t, Blend> blended;   // [Debug] WaterProbe: skipped blended materials
    WorldPoly wp;
    for (int i = 0; i < n; ++i) {
        uintptr_t pp = 0;
        if (!ReadPtr(list, i, &pp) || !pp || !ReadWorldPoly((const void*)pp, &wp)) { ++bad; continue; }
        if (wp.n < 3) { ++skipped; continue; }
        auto it = matSlot.find(wp.material);
        int slot;
        if (it != matSlot.end()) slot = it->second;
        else {
            MatInfo mi;
            if (!ReadMatInfo(wp.material, &mi)) mi.skip = true;
            slot = mi.skip ? -1 : (int)mats.size();
            if (!mi.skip) mats.push_back(mi.m);
            matSlot[wp.material] = slot;
        }
        if (slot < 0) {
            ++skipped;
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
        polys.push_back({pp, g, wp.n});
    }
    for (auto& kv : blended) WaterProbeNoteMaterial((const void*)kv.first, kv.second.polys, kv.second.bmin, kv.second.bmax);
    uint64_t vtxCount = 0, idxCount = 0;
    for (auto& g : groups) { vtxCount += g.vtx; idxCount += g.idx; }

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
    h.groupOffset = at; at += groups.size() * sizeof(WorldGroup);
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
        for (uint32_t i = 0; i < nv; ++i) {
            WorldVertex& o = vout[base + i];
            memset(&o, 0, sizeof(o));
            if (!ok) continue;
            memcpy(o.pos, wp.pos[i], 12);
            memcpy(o.nrm, wp.nrm[i], 12);
            o.uv[0] = wp.uv[i][0]; o.uv[1] = wp.uv[i][1];
            o.color = wp.lightStat[i];
            if (wp.lightmap) {
                const float q[3] = {wp.pos[i][0] - wp.lmOrigin[0], wp.pos[i][1] - wp.lmOrigin[1], wp.pos[i][2] - wp.lmOrigin[2]};
                o.lmuv[0] = q[0] * wp.lmRight[0] + q[1] * wp.lmRight[1] + q[2] * wp.lmRight[2];
                o.lmuv[1] = q[0] * wp.lmUp[0] + q[1] * wp.lmUp[1] + q[2] * wp.lmUp[2];
                o.lmIndex = (uint32_t)wp.lmTexture;
            }
            LightAddWorldVertex(o.pos, o.color, wp.lightmap != 0, o.uv, o.lmuv, (const void*)wp.feature[i]);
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
    return true;
}

bool WorldPublish(void* tree, uint8_t* world, size_t cap, ControlBlock* c, int minPolys) {
    TreeKey k;
    k.tree = tree;
    if (!c || !ReadTree(tree, &k.list, &k.n) || k.n < minPolys) return false;   // menus and small trees: not the world
    if (k == g_published) return true;
    if (k == g_tried) return false;            // this tree failed to extract: the stream draws it
    // a new level: withdraw the old world first, so g2render's copy of it can never be composited under this camera
    c->worldSeq = 0;
    MemoryBarrier();
    g_published = TreeKey();
    g_tried = k;
    WorldHeader h;
    const DWORD t0 = GetTickCount();
    if (!WorldExtract(tree, world, cap, &h)) return false;
    TextureFeedReset();
    MeshFeedReset(h.worldSeq);   // vob meshes are sent again for this world (g2render drops the old ones)
    const WorldMaterial* mats = (const WorldMaterial*)(world + h.matOffset);
    const WorldGroup* groups = (const WorldGroup*)(world + h.groupOffset);
    for (uint32_t i = 0; i < h.matCount; ++i) if (mats[i].texId) TextureFeedTrack(mats[i].texId);
    for (uint32_t i = 0; i < h.groupCount; ++i) if (groups[i].lmTexId) TextureFeedTrack(groups[i].lmTexId);
    MemoryBarrier();
    c->worldSeq = h.worldSeq;
    g_published = k;
    Log("world: published world %u in %lu ms", h.worldSeq, GetTickCount() - t0);
    return true;
}

bool WorldOnBspRender(void* tree) {
    if (!LinkAlive()) return false;
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    const size_t ring = (size_t)G2WorldRegionOffset(size);
    return WorldPublish(tree, blob + ring, size - ring, LinkControl(), 1000);
}

void WorldForget() { g_tried = TreeKey(); g_published = TreeKey(); }
