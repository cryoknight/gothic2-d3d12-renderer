#include "model_mesh.h"
#include <windows.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <unordered_set>
#include "common.h"
#include "vob_probe.h"
#include "world_extract.h"
#include "model_probe.h"
#include "probe1e.h"
#include <set>
#include <utility>
#include "vob_mesh.h"

namespace {
constexpr size_t Skin_WeightStream = 0xFC;   // zCMeshSoftSkin: packed weight stream (findings, ruling b)
constexpr size_t Node_Visual = 0x08;          // zCModelNodeInst (ruling a)
constexpr int32_t kMaxWeights = 16;           // per position; more means the stream is not what we think

bool Copy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Weight { float w; float local[3]; uint8_t node; };

// One position's entries: the 4 largest, renormalised. False when the stream is unreadable or implausible.
bool ReadPosition(const uint8_t*& at, std::vector<Weight>* out, bool* trimmed) {
    int32_t n = 0;
    if (!Copy(&n, at, 4) || n < 1 || n > kMaxWeights) return false;
    at += 4;
    out->resize(n);
    for (int32_t k = 0; k < n; ++k) {
        uint8_t e[17];
        if (!Copy(e, at, 17)) return false;
        at += 17;
        Weight& w = (*out)[k];
        memcpy(&w.w, e, 4);
        memcpy(w.local, e + 4, 12);
        w.node = e[16];
        if (!(w.w >= 0.0f && w.w <= 1.0001f)) return false;
    }
    std::stable_sort(out->begin(), out->end(), [](const Weight& a, const Weight& b) { return a.w > b.w; });
    if (out->size() > 4) {
        *trimmed = true;
        out->resize(4);
    }
    float sum = 0;
    for (const Weight& w : *out) sum += w.w;
    if (sum <= 0) return false;
    for (Weight& w : *out) w.w /= sum;
    return true;
}

// Bind pose of one bone from its (local, bind position) pairs: bind = R * local + t. Least squares on the centred
// pairs, then orthonormalised. Needs 4+ pairs that span 3D (ruling c).
struct BindFit {
    double n = 0, sl[3] = {}, sb[3] = {}, ll[3][3] = {}, bl[3][3] = {};
    void Add(const float* l, const float* b) {
        ++n;
        for (int i = 0; i < 3; ++i) {
            sl[i] += l[i]; sb[i] += b[i];
            for (int j = 0; j < 3; ++j) { ll[i][j] += (double)l[i] * l[j]; bl[i][j] += (double)b[i] * l[j]; }
        }
    }
    bool Solve(float R[3][3]) const {
        if (n < 4) return false;
        double c[3][3], d[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                c[i][j] = ll[i][j] - sl[i] * sl[j] / n;
                d[i][j] = bl[i][j] - sb[i] * sl[j] / n;
            }
        const double det = c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1]) - c[0][1] * (c[1][0] * c[2][2] - c[1][2] * c[2][0]) +
                           c[0][2] * (c[1][0] * c[2][1] - c[1][1] * c[2][0]);
        const double tr = (c[0][0] + c[1][1] + c[2][2]) / 3.0;
        if (tr <= 0 || det <= 1e-6 * tr * tr * tr) return false;   // flat or a line: rotation not determined
        double inv[3][3];
        inv[0][0] = (c[1][1] * c[2][2] - c[1][2] * c[2][1]) / det; inv[0][1] = (c[0][2] * c[2][1] - c[0][1] * c[2][2]) / det;
        inv[0][2] = (c[0][1] * c[1][2] - c[0][2] * c[1][1]) / det; inv[1][0] = (c[1][2] * c[2][0] - c[1][0] * c[2][2]) / det;
        inv[1][1] = (c[0][0] * c[2][2] - c[0][2] * c[2][0]) / det; inv[1][2] = (c[0][2] * c[1][0] - c[0][0] * c[1][2]) / det;
        inv[2][0] = (c[1][0] * c[2][1] - c[1][1] * c[2][0]) / det; inv[2][1] = (c[0][1] * c[2][0] - c[0][0] * c[2][1]) / det;
        inv[2][2] = (c[0][0] * c[1][1] - c[0][1] * c[1][0]) / det;
        double m[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) m[i][j] = d[i][0] * inv[0][j] + d[i][1] * inv[1][j] + d[i][2] * inv[2][j];
        double col[3][3];   // Gram-Schmidt on the columns
        for (int k = 0; k < 3; ++k) {
            for (int i = 0; i < 3; ++i) col[k][i] = m[i][k];
            for (int p = 0; p < k; ++p) {
                const double dot = col[k][0] * col[p][0] + col[k][1] * col[p][1] + col[k][2] * col[p][2];
                for (int i = 0; i < 3; ++i) col[k][i] -= dot * col[p][i];
            }
            const double len = sqrt(col[k][0] * col[k][0] + col[k][1] * col[k][1] + col[k][2] * col[k][2]);
            if (len < 1e-9) return false;
            for (int i = 0; i < 3; ++i) col[k][i] /= len;
        }
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 3; ++k) R[i][k] = (float)col[k][i];
        return true;
    }
};

std::unordered_set<uintptr_t> g_trimLogged;
}  // namespace

uint32_t ModelTextureSwaps(const std::vector<uint32_t>& bases, uint32_t (*resolve)(uint32_t), ModelMeshSet* set) {
    set->texRemapCount = 0;
    for (uint32_t b : bases) {
        if (!b || set->texRemapCount >= kG2MaxModelTexRemap) continue;
        bool seen = false;
        for (uint32_t k = 0; k < set->texRemapCount; ++k) seen = seen || set->texRemap[k][0] == b;
        const uint32_t shown = seen ? b : resolve(b);
        if (seen || !shown || shown == b) continue;
        set->texRemap[set->texRemapCount][0] = b;
        set->texRemap[set->texRemapCount][1] = shown;
        ++set->texRemapCount;
    }
    return set->texRemapCount;
}

bool BuildSkinMesh(const void* softSkin, std::vector<SkinVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs) {
    v->clear(); idx->clear(); subs->clear();
    ProgMeshView pmv;
    if (!ReadProgMesh(softSkin, &pmv)) return false;
    uintptr_t ws = 0;
    if (!Copy(&ws, (const uint8_t*)softSkin + Skin_WeightStream, 4) || !ws) return false;
    std::vector<std::vector<Weight>> perPos(pmv.numPos);
    std::vector<float> bindPos((size_t)pmv.numPos * 3);
    if (!Copy(bindPos.data(), pmv.pos, bindPos.size() * 4)) return false;
    const uint8_t* at = (const uint8_t*)ws;
    bool trimmed = false;
    std::vector<BindFit> fit(256);
    for (uint32_t p = 0; p < pmv.numPos; ++p) {
        if (!ReadPosition(at, &perPos[p], &trimmed)) return false;
        for (const Weight& w : perPos[p]) fit[w.node].Add(w.local, &bindPos[3 * p]);
    }
    struct Rot { float m[3][3]; };
    std::vector<Rot> rot(256);
    std::vector<bool> solved(256);
    for (int n = 0; n < 256; ++n) solved[n] = fit[n].Solve(rot[n].m);
    if (trimmed && g_trimLogged.insert((uintptr_t)softSkin).second)
        Log("models: soft skin %p has positions with more than 4 weights: the 4 largest kept", softSkin);
    for (uint32_t s = 0; s < pmv.numSub; ++s) {
        const ProgMeshView::Sub& sb = pmv.sub[s];
        if (!sb.numTri) continue;
        WorldMaterial mat;
        bool skip = true;
        if (!ReadWorldMaterial(sb.material, &mat, &skip) || skip) continue;   // blended: the stream keeps it
        std::vector<uint8_t> wedges(sb.numWedge * pm::Wedge_Size);
        std::vector<uint16_t> tris(sb.numTri * 3);
        if (!Copy(wedges.data(), sb.wedge, wedges.size()) || !Copy(tris.data(), sb.tri, tris.size() * 2)) return false;
        const uint32_t base = (uint32_t)v->size();
        for (uint32_t w = 0; w < sb.numWedge; ++w) {
            const uint8_t* wd = wedges.data() + w * pm::Wedge_Size;
            uint16_t p;
            memcpy(&p, wd + pm::Wedge_Pos, 2);
            float nrm[3];
            memcpy(nrm, wd + pm::Wedge_Normal, 12);
            SkinVertex sv = {};
            memcpy(sv.uv, wd + pm::Wedge_Uv, 8);
            const std::vector<Weight>& ww = perPos[p];
            for (size_t k = 0; k < ww.size(); ++k) {
                sv.weight[k] = ww[k].w;
                sv.node[k] = ww[k].node;
                memcpy(sv.local[k], ww[k].local, 12);
                if (solved[ww[k].node]) {   // local normal = R^T * bind normal
                    const float(&R)[3][3] = rot[ww[k].node].m;
                    for (int i = 0; i < 3; ++i) sv.localNrm[k][i] = R[0][i] * nrm[0] + R[1][i] * nrm[1] + R[2][i] * nrm[2];
                }
            }
            v->push_back(sv);
        }
        MeshSub ms = {mat.texId, mat.alphaMode, (uint32_t)idx->size(), sb.numTri * 3, 0, MaterialShine(sb.material)};
        for (uint16_t t : tris) idx->push_back(base + t);
        subs->push_back(ms);
    }
    return !subs->empty();
}

const void* MorphProgMesh(const void* morphMesh) {
    uintptr_t vt = 0, mesh = 0;
    char name[64];
    if (!morphMesh || !Copy(&vt, morphMesh, 4) || !VtableRttiName((const void*)vt, name, sizeof(name)) ||
        strcmp(name, ".?AVzCMorphMesh@@") != 0 || !Copy(&mesh, (const uint8_t*)morphMesh + 0x38, 4))
        return nullptr;
    return (const void*)mesh;
}

bool BuildMorphBase(const void* morphMesh, std::vector<MeshVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs) {
    const void* mesh = MorphProgMesh(morphMesh);
    std::vector<uint32_t> tex;
    return mesh && BuildMeshVerts(mesh, v, idx, subs, &tex);
}

void ModelSwapBases(const ModelMeshSet& set, std::vector<uint32_t>* bases) {
    for (uint32_t s = 0; s < set.skinCount && s < 16; ++s) MeshFeedTextures((const void*)(uintptr_t)set.skin[s], bases);
    if (set.morph) MeshFeedTextures((const void*)(uintptr_t)set.morph, bases);
}

bool ModelFeedEnsure(const void* model, uint32_t worldSeq, ModelMeshSet* out) {
    *out = {};
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h) || worldSeq != MeshFeedWorldSeq()) return false;
    bool all = true;
    for (uint32_t s = 0; s < h.softSkinCount && s < 16; ++s) {
        uintptr_t sk = 0;
        if (!Copy(&sk, (const uint8_t*)h.softSkins + 4 * s, 4) || !sk) { all = false; continue; }
        VobProbeHookRenderOf((const void*)sk);   // its draws are then marked with it (drop by part)
        const uint32_t id = MeshFeedRequestSkinned((const void*)sk);
        out->skin[out->skinCount++] = id;
        all = all && id;
    }
    for (uint32_t n = 0; n < h.nodeCount && n < 256; ++n) {   // rigid visuals on nodes (ruling d)
        uintptr_t node = 0, visual = 0, vt = 0;
        if (!Copy(&node, (const uint8_t*)h.nodes + 4 * n, 4) || !node) continue;
        if (!Copy(&visual, (const uint8_t*)node + Node_Visual, 4) || !visual) continue;
        if (!Copy(&vt, (const void*)visual, 4)) continue;
        char name[64];
        if (!VtableRttiName((const void*)vt, name, sizeof(name))) continue;
        if (Probe1EEnabled()) {   // diagnostics: which node visuals a model has (the morph chosen as its head)
            static std::set<std::pair<const void*, uintptr_t>> logged;
            if (logged.size() < 600 && logged.insert({model, visual}).second) {
                const bool morph = strcmp(name, ".?AVzCMorphMesh@@") == 0;
                const void* pm = morph ? MorphProgMesh((const void*)visual) : nullptr;
                Log("probe1e: model %p node %u of %u visual %p %s%s%s", model, n, h.nodeCount, (void*)visual, name,
                    morph ? (out->morphMesh ? " morph, not the head (one already chosen)" : " morph, chosen as the head") : "",
                    morph && !pm ? " (no current mesh)" : "");
            }
        }
        if (strcmp(name, ".?AVzCMorphMesh@@") == 0) {   // the head: drawn when sent, else the stream keeps it (not "all")
            VobProbeHookMorphRender((const void*)visual);
            if (const void* mesh = MorphProgMesh((const void*)visual)) {
                if (!out->morphMesh) {
                    out->morph = MeshFeedRequestMorph(mesh, (const void*)visual);
                    out->morphNode = (uint16_t)n;
                    out->morphMesh = (const void*)visual;
                } else if (out->extraMorphCount < kG2MaxModelExtraMorphs) {   // another one (a skull on a staff)
                    const uint32_t id = MeshFeedRequestMorph(mesh, (const void*)visual);
                    if (id) {
                        out->extraMorph[out->extraMorphCount] = id;
                        out->extraMorphNode[out->extraMorphCount] = (uint16_t)n;
                        out->extraMorphMesh[out->extraMorphCount++] = (const void*)visual;
                    }
                }
            }
            continue;
        }
        if (strcmp(name, ".?AVzCProgMeshProto@@") != 0) continue;
        if (out->rigidCount >= 24) { all = false; break; }
        const uint32_t id = MeshFeedRequest((const void*)visual);
        out->rigid[out->rigidCount++] = {id, (uint16_t)n};
        all = all && id;
    }
    return all && (out->skinCount || out->rigidCount);
}

