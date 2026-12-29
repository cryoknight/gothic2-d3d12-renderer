#include "model_frame.h"
#include <algorithm>
#include "vob_mesh.h"
#include "texture_feed.h"
#include <windows.h>
#include <string.h>
#include <math.h>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include "model_probe.h"

namespace {
constexpr size_t Node_Parent = 0x00, Node_Trafo = 0x0C;   // zCModelNodeInst (findings, ruling a)
constexpr size_t Vob_Trafo = 0x3C;                         // zCVob::trafoObjToWorld, column-vector 4x4
constexpr double kKeepMs = 2000.0;
constexpr float kKeepDist = 3000.0f;                       // 30 m

bool Copy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool Invert(const float* m, float* out) {   // general 4x4 (Gauss-Jordan, partial pivoting)
    double a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j) a[i][j] = j < 4 ? m[4 * i + j] : (j - 4 == i ? 1.0 : 0.0);
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-12) return false;
        if (p != c) for (int j = 0; j < 8; ++j) { const double t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        const double d = a[c][c];
        for (int j = 0; j < 8; ++j) a[c][j] /= d;
        for (int r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double f = a[r][c];
            if (f != 0) for (int j = 0; j < 8; ++j) a[r][j] -= f * a[c][j];
        }
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[4 * i + j] = (float)a[i][j + 4];
    return true;
}
void Xform(const float* v, float w, const float* m, float* o) {   // o = (v, w) * m, row-vector
    float t[3];
    for (int j = 0; j < 3; ++j) t[j] = v[0] * m[j] + v[1] * m[4 + j] + v[2] * m[8 + j] + w * m[12 + j];
    memcpy(o, t, sizeof(t));
}

struct Entry {
    const void* model;
    ModelMeshSet set;
    float world[16];
    std::vector<float> nodes;
    std::vector<float> morphPos;          // this frame's head positions (3 per vertex of set.morph)
    std::vector<float> extraPos[kG2MaxModelExtraMorphs];   // the extra morph meshes' positions
    float fatness, scale;
    uint32_t ambient = 0, numLights = 0;
    VobLight lights[kG2MaxVobLights];   // camera space while recorded, world space once ready
    bool lightsSet = false;
    bool drawn = true;
    bool far_ = false;                  // the game leaves it out: with the pose it was given (ModelFrameAddFar)
    float gone = 0;
    double lastSeen = 0;
    uint32_t worldSeq = 0;
};
bool g_enabled = false;
float g_view[16];
bool g_haveView = false;
std::vector<Entry> g_cur;
std::unordered_map<const void*, size_t> g_curIndex;
std::vector<Entry> g_ready;
std::unordered_map<const void*, std::unordered_set<uint32_t>> g_covered;   // drawn model -> its mesh ids
struct Swap { uint32_t from, to; };
std::unordered_map<const void*, std::vector<Swap>> g_coveredSwaps;          // drawn model -> its texture swaps
ModelPoseReader g_reader = nullptr;
}  // namespace

namespace { std::unordered_map<const void*, std::string> g_names; }
const char* ModelFrameName(const void* model) {
    auto it = g_names.find(model);
    return it == g_names.end() ? "-" : it->second.c_str();
}
bool ModelFrameHasName(const void* model) { return g_names.count(model) != 0; }
void ModelFrameSetName(const void* model, const char* name) { g_names[model] = name && *name ? name : "-"; }
void ModelFrameReset() {
    g_cur.clear(); g_curIndex.clear(); g_ready.clear(); g_covered.clear(); g_coveredSwaps.clear(); g_names.clear();
    g_haveView = false;
}
void ModelFrameEnable(bool on) { g_enabled = on; if (!on) ModelFrameReset(); }
bool ModelFrameEnabled() { return g_enabled; }
void ModelFrameSetView(const float view[16]) { memcpy(g_view, view, sizeof(g_view)); g_haveView = true; }
void ModelFrameSetPoseReader(ModelPoseReader r) { g_reader = r; }

bool ReadModelNodes(const void* model, std::vector<float>* nodes) {
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h) || h.nodeCount == 0 || h.nodeCount > 256) return false;
    std::vector<uintptr_t> ptr(h.nodeCount);
    if (!Copy(ptr.data(), (const void*)h.nodes, 4 * h.nodeCount)) return false;
    std::unordered_map<uintptr_t, uint32_t> index;
    for (uint32_t i = 0; i < h.nodeCount; ++i) index[ptr[i]] = i;
    std::vector<float> local(16 * h.nodeCount);
    std::vector<int> parent(h.nodeCount, -1);
    for (uint32_t i = 0; i < h.nodeCount; ++i) {
        uintptr_t par = 0;
        if (!ptr[i] || !Copy(&par, (const uint8_t*)ptr[i] + Node_Parent, 4) || !Copy(&local[16 * i], (const uint8_t*)ptr[i] + Node_Trafo, 64))
            return false;
        auto it = index.find(par);
        if (par && it != index.end()) parent[i] = (int)it->second;
    }
    nodes->assign(12 * h.nodeCount, 0.0f);
    std::vector<uint8_t> done(h.nodeCount, 0);
    std::vector<float> full(16 * h.nodeCount);
    for (uint32_t i = 0; i < h.nodeCount; ++i) {
        // compose up the parent chain (parents may come after children in the list)
        std::vector<uint32_t> chain;
        for (int n = (int)i; n >= 0 && !done[n]; n = parent[n]) {
            if (chain.size() > h.nodeCount) return false;   // a cycle
            chain.push_back((uint32_t)n);
        }
        for (size_t c = chain.size(); c-- > 0;) {
            const uint32_t n = chain[c];
            const float* L = &local[16 * n];
            float* F = &full[16 * n];
            if (parent[n] < 0) memcpy(F, L, 64);
            else {
                const float* P = &full[16 * parent[n]];
                for (int r = 0; r < 4; ++r)
                    for (int k = 0; k < 4; ++k) F[4 * r + k] = P[4 * r] * L[k] + P[4 * r + 1] * L[4 + k] + P[4 * r + 2] * L[8 + k] + P[4 * r + 3] * L[12 + k];
            }
            done[n] = 1;
        }
        memcpy(&(*nodes)[12 * i], &full[16 * i], 48);
    }
    return true;
}

bool ReadVobWorld(const void* vob, float world[16]) {
    float m[16];
    if (!vob || !Copy(m, (const uint8_t*)vob + Vob_Trafo, 64)) return false;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) world[4 * r + c] = m[4 * c + r];
    return true;
}

bool ModelFrameRecord(const void* model, const ModelMeshSet& set, const float world[16], const float* nodes, uint32_t nodeCount,
                      float fatness, float scale) {
    if (!g_enabled || !model || !nodeCount) return false;
    if (g_curIndex.count(model)) return true;   // rendered twice in a frame: the first one counts
    Entry e;
    e.model = model;
    e.set = set;
    memcpy(e.world, world, sizeof(e.world));
    e.nodes.assign(nodes, nodes + 12 * nodeCount);
    e.fatness = fatness;
    e.scale = scale;
    g_curIndex[model] = g_cur.size();
    g_cur.push_back(std::move(e));
    return true;
}

void ModelFrameNoteLights(const void* model, uint32_t ambient, const VobLight* lights, uint32_t numLights) {
    auto it = g_curIndex.find(model);
    if (it == g_curIndex.end()) return;
    Entry& e = g_cur[it->second];
    if (e.lightsSet) return;
    e.lightsSet = true;
    e.ambient = ambient;
    e.numLights = numLights < kG2MaxVobLights ? numLights : kG2MaxVobLights;
    memcpy(e.lights, lights, sizeof(VobLight) * e.numLights);
}

static bool g_keepNear = false;
void ModelFrameKeepNear(bool on) { g_keepNear = on; }
bool ModelFrameDrawn(const void* model) {
    for (const Entry& e : g_ready) if (e.model == model) return e.drawn;
    return false;
}
void ModelFrameForget(const void* model) {
    for (size_t i = 0; i < g_ready.size(); ++i)
        if (g_ready[i].model == model) { g_ready.erase(g_ready.begin() + i); return; }
}
void ModelFrameAddFar(ModelFar&& f) {
    if (!g_enabled || !f.model || f.nodes.empty() || ModelFrameDrawn(f.model)) return;
    ModelFrameForget(f.model);              // kept for its shadow
    Entry e;
    e.model = f.model;
    e.set = f.set;
    memcpy(e.world, f.world, sizeof(e.world));
    e.nodes = std::move(f.nodes);
    e.morphPos = std::move(f.morph);
    for (uint32_t x = 0; x < kG2MaxModelExtraMorphs; ++x) e.extraPos[x] = std::move(f.extra[x]);
    e.fatness = f.fatness; e.scale = f.scale; e.gone = f.gone;
    e.ambient = f.ambient;
    e.numLights = f.numLights < kG2MaxVobLights ? f.numLights : kG2MaxVobLights;
    memcpy(e.lights, f.lights, sizeof(VobLight) * e.numLights);
    e.lightsSet = e.far_ = true;
    g_ready.push_back(std::move(e));
}
void ModelFrameEndFrame(double nowMs) {
    float inv[16];
    const bool haveInv = g_haveView && Invert(g_view, inv);
    float cam[3] = {0, 0, 0};
    if (haveInv) { cam[0] = inv[12]; cam[1] = inv[13]; cam[2] = inv[14]; }
    std::vector<Entry> next;
    next.reserve(g_cur.size());
    std::unordered_set<const void*> seen;
    for (Entry& e : g_cur) {
        if (haveInv)
            for (uint32_t i = 0; i < e.numLights; ++i) {   // camera -> world
                Xform(e.lights[i].pos, 1, inv, e.lights[i].pos);
                Xform(e.lights[i].dir, 0, inv, e.lights[i].dir);
            }
        e.drawn = true;
        e.lastSeen = nowMs;
        seen.insert(e.model);
        next.push_back(std::move(e));
    }
    for (Entry& e : g_ready) {   // known, not rendered this frame: kept a while when near
        if (seen.count(e.model) || (!g_keepNear && nowMs - e.lastSeen > kKeepMs)) continue;
        const float dx = e.world[12] - cam[0], dy = e.world[13] - cam[1], dz = e.world[14] - cam[2];
        if (!haveInv || dx * dx + dy * dy + dz * dz > kKeepDist * kKeepDist) continue;
        e.drawn = e.far_ = false;
        next.push_back(std::move(e));
    }
    g_ready = std::move(next);
    g_cur.clear();
    g_curIndex.clear();   // the view stays: a frame without world draws keeps the last camera
}

uint32_t ModelFrameMorphPositions(const void* model, const float* pos, uint32_t count, uint32_t index) {
    auto it = g_curIndex.find(model);
    if (it == g_curIndex.end() || !pos || !count || count > kG2MaxMorphVerts) return 0;
    Entry& e = g_cur[it->second];
    if (index == 0) e.morphPos.assign(pos, pos + 3 * (size_t)count);
    else if (index <= e.set.extraMorphCount && index <= kG2MaxModelExtraMorphs) e.extraPos[index - 1].assign(pos, pos + 3 * (size_t)count);
    else return 0;
    return count;
}

static const void* g_hidden = nullptr;
void ModelFrameHide(const void* model) { g_hidden = model; }
uint32_t ModelFrameCommit(ModelInstance* slot, float* nodes, float* morph) {
    g_covered.clear(); g_coveredSwaps.clear();
    uint32_t count = 0, nodeAt = 0, morphAt = 0;
    std::vector<float> fresh;
    for (int pass = 0; pass < 2; ++pass)
        for (Entry& e : g_ready) {
            if (e.drawn != (pass == 0)) continue;
            if (count >= kG2MaxModels) return count;
            float world[16];
            memcpy(world, e.world, sizeof(world));
            const float* src = e.nodes.data();
            uint32_t n = (uint32_t)(e.nodes.size() / 12);
            if (g_reader && !e.far_) {
                if (!g_reader(e.model, world, &fresh) || fresh.size() != e.nodes.size()) continue;   // gone or changed
                src = fresh.data();
            }
            if (nodeAt + n > kG2MaxNodes) continue;
            if (e.far_) {                    // the game draws nothing of it: all of it or none
                size_t all = e.set.morph ? e.morphPos.size() / 3 : 0;
                for (uint32_t x = 0; x < e.set.extraMorphCount && x < kG2MaxModelExtraMorphs; ++x) all += e.extraPos[x].size() / 3;
                if (morphAt + all > kG2MaxMorphVerts) continue;
            }
            ModelInstance& in = slot[count++];
            memset(&in, 0, sizeof(in));
            memcpy(in.skin, e.set.skin, sizeof(in.skin));
            in.skinCount = e.set.skinCount;
            in.rigidCount = e.set.rigidCount < kG2MaxModelRigid ? e.set.rigidCount : kG2MaxModelRigid;
            for (uint32_t r = 0; r < in.rigidCount; ++r) { in.rigid[r][0] = e.set.rigid[r].meshId; in.rigid[r][1] = e.set.rigid[r].node; }
            in.texRemapCount = e.set.texRemapCount < kG2MaxModelTexRemap ? e.set.texRemapCount : kG2MaxModelTexRemap;
            memcpy(in.texRemap, e.set.texRemap, sizeof(in.texRemap));
            const uint32_t mc = (uint32_t)(e.morphPos.size() / 3);
            if (e.set.morph && morph && mc && morphAt + mc <= kG2MaxMorphVerts) {   // else the head stays with the stream
                in.morph = e.set.morph;
                in.morphNode = e.set.morphNode;
                in.firstMorphVert = morphAt;
                in.morphVertCount = mc;
                memcpy(morph + 3 * (size_t)morphAt, e.morphPos.data(), 12 * (size_t)mc);
                morphAt += mc;
            }
            for (uint32_t x = 0; x < e.set.extraMorphCount && x < kG2MaxModelExtraMorphs; ++x) {   // else it stays with the stream
                const uint32_t xc = (uint32_t)(e.extraPos[x].size() / 3);
                if (!e.set.extraMorph[x] || !morph || !xc || morphAt + xc > kG2MaxMorphVerts) continue;
                uint32_t* o = in.extraMorph[in.extraMorphCount++];
                o[0] = e.set.extraMorph[x]; o[1] = e.set.extraMorphNode[x]; o[2] = morphAt; o[3] = xc;
                memcpy(morph + 3 * (size_t)morphAt, e.extraPos[x].data(), 12 * (size_t)xc);
                morphAt += xc;
            }
            in.firstNode = nodeAt;
            in.nodeCount = n;
            memcpy(nodes + 12 * (size_t)nodeAt, src, 48 * (size_t)n);
            nodeAt += n;
            in.ambient = e.ambient;
            in.numLights = e.numLights;
            memcpy(in.lights, e.lights, sizeof(VobLight) * e.numLights);
            in.flags = e.drawn && e.model != g_hidden ? MODEL_DRAWN : 0;
            in.modelId = (uint32_t)(uintptr_t)e.model;
            memcpy(in.world, world, sizeof(world));
            in.fatness = e.fatness;
            in.scale = e.scale;
            in.gone = e.gone;
            if (e.drawn) {
                auto& parts = g_covered[e.model];
                for (uint32_t k = 0; k < in.skinCount && k < 16; ++k) parts.insert(in.skin[k]);
                for (uint32_t r = 0; r < in.rigidCount; ++r) parts.insert(in.rigid[r][0]);
                if (in.morph) parts.insert(in.morph);
                for (uint32_t x = 0; x < in.extraMorphCount; ++x) parts.insert(in.extraMorph[x][0]);
                auto& swaps = g_coveredSwaps[e.model];
                swaps.clear();
                std::vector<uint32_t> used;   // a head left to the stream keeps its face there
                for (uint32_t id : parts) MeshFeedTextures((const void*)(uintptr_t)id, &used);
                for (uint32_t t = 0; t < in.texRemapCount; ++t)
                    if (std::find(used.begin(), used.end(), in.texRemap[t][0]) != used.end()) swaps.push_back({in.texRemap[t][0], in.texRemap[t][1]});
            }
        }
    return count;
}

void ModelFrameUncover() { g_covered.clear(); g_coveredSwaps.clear(); }
bool ModelFrameCovers(const void* model) { return g_covered.count(model) != 0; }

bool ModelFrameCoversSurface(const void* model, const void* surface) {
    auto it = g_covered.find(model);
    if (!surface || it == g_covered.end()) return false;
    for (uint32_t id : it->second)
        if (MeshFeedCoversSurface((const void*)(uintptr_t)id, surface)) {
            // the prototype's texture: g2render drew this part with it unless the model swaps it for another
            bool swapped = false;
            auto sw = g_coveredSwaps.find(model);
            if (sw != g_coveredSwaps.end())
                for (const Swap& s : sw->second) swapped = swapped || TextureSurface(s.from) == surface;
            if (!swapped) return true;
        }
    auto sw = g_coveredSwaps.find(model);
    if (sw != g_coveredSwaps.end())
        for (const Swap& s : sw->second)
            if (TextureSurface(s.to) == surface && TextureFeedSent(s.to)) return true;
    return false;
}
bool ModelFrameCovered(const void* model) { return g_covered.count(model) != 0; }
bool ModelFrameShouldMark(const void* model, bool recorded) { return recorded || ModelFrameCovered(model); }
bool ModelFrameCoversPart(const void* model, const void* part) {
    auto it = g_covered.find(model);
    return it != g_covered.end() && part && it->second.count((uint32_t)(uintptr_t)part) != 0;
}

namespace { std::vector<const void*> g_marks; }
void ModelMarkerPush(const void* model) { g_marks.push_back(model); }
void ModelMarkerPop() { if (!g_marks.empty()) g_marks.pop_back(); }
const void* CurrentModel() { return g_marks.empty() ? nullptr : g_marks.back(); }

