#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_set>
#include <vector>
#include "model_probe.h"
#include "vob_probe.h"
#include "world_dump.h"
#include "common.h"
#include "world_frame.h"
#include "model_mesh.h"
#include "model_frame.h"
#include "vob_mesh.h"
#include "vob_frame.h"
#include "texture_feed.h"
#include "probe1e.h"
#include <unordered_map>

namespace {
// zCModel (reference offsets): homeVob 0x60, modelProtoList zCArray 0x64, nodeList zCArray 0x70, meshSoftSkinList
// zCArray 0x7C, attachedVobList 0x98, fatness 0x128, scale 0x12C. zCArray = {T* array; int numAlloc; int numInArray}.
constexpr size_t M_HomeVob = 0x60, M_Protos = 0x64, M_Nodes = 0x70, M_Skins = 0x7C, M_Attached = 0x98, M_Fat = 0x128, M_Scale = 0x12C;
constexpr size_t Arr_Ptr = 0, Arr_Num = 8;
constexpr size_t Proto_Name = 0x20;           // zCModelPrototype::modelProtoFileName (zSTRING)
constexpr size_t Skin_WeightStream = 0xFC;
constexpr uintptr_t kModelVtable = 0x0083234C, kModelRender = 0x0057A4E0;
// Body variants (skin colour, armour/body texture number) are texture animation frames: zCModel::Render first runs
// zCModelTexAniState::UpdateTexList for each entry of the mesh-lib list (+0xBC, count +0xC4), which sets the frame on
// each shared texture; zCTexture::GetAniTexture then gives the frame shown.
constexpr size_t M_MeshLibs = 0xBC;
constexpr uintptr_t kUpdateTexList = 0x00576DA0, kGetAniTexture = 0x005F35C0;
constexpr uintptr_t kMorphVtable = 0x008324D4, kSkinVtable = 0x00832964, kProgVtable = 0x008329CC;
constexpr int kRenderSlot = 4;

template <class T> T At(const void* b, size_t o) { T v; memcpy(&v, (const uint8_t*)b + o, sizeof(T)); return v; }
bool Copy(const void* src, void* dst, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Bytes readable from src, up to n (stops at the first fault, 4 KB granularity).
size_t CopyUpTo(const void* src, std::vector<uint8_t>* out, size_t n) {
    out->resize(n);
    size_t got = 0;
    while (got < n) {
        const size_t chunk = n - got < 4096 ? n - got : 4096;
        if (!Copy((const uint8_t*)src + got, out->data() + got, chunk)) break;
        got += chunk;
    }
    out->resize(got);
    return got;
}

bool g_diag = false;
void* g_orig = nullptr;
std::unordered_set<std::string> g_seenProto;
std::vector<uint8_t> g_dump;
uint32_t g_dumped = 0;
uint64_t g_renders = 0;

void Put32(std::vector<uint8_t>& b, uint32_t v) { b.insert(b.end(), (uint8_t*)&v, (uint8_t*)&v + 4); }
void PutBlock(std::vector<uint8_t>& b, const void* src, size_t n) {   // u32 length, bytes (unreadable -> shorter)
    std::vector<uint8_t> tmp;
    CopyUpTo(src, &tmp, n);
    Put32(b, (uint32_t)tmp.size());
    b.insert(b.end(), tmp.begin(), tmp.end());
}

void ProtoName(const void* model, char* name, size_t cap) {
    name[0] = 0;
    uintptr_t protos = 0, proto = 0;
    if (!Copy((const uint8_t*)model + M_Protos + Arr_Ptr, &protos, 4) || !protos) return;
    if (!Copy((const void*)protos, &proto, 4) || !proto) return;
    ReadZString((const uint8_t*)proto + Proto_Name, name, cap);
}

const char* KindOfPtr(uintptr_t p) {
    uintptr_t vt = 0;
    if (!p || !Copy((const void*)p, &vt, 4)) return nullptr;
    if (vt == kMorphVtable) return "zCMorphMesh";
    if (vt == kSkinVtable) return "zCMeshSoftSkin";
    if (vt == kProgVtable) return "zCProgMeshProto";
    return nullptr;
}

void Diagnose(const void* model, bool after) {
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h)) return;
    char name[96];
    ProtoName(model, name, sizeof(name));
    if (!after) {
        if (!g_seenProto.insert(name).second) return;
        // which dwords of a node instance point at visuals (morph heads, rigid meshes, soft skins)
        std::string vis;
        for (uint32_t n = 0; n < h.nodeCount && n < 128; ++n) {
            uintptr_t node = 0;
            if (!Copy((const uint8_t*)h.nodes + 4 * n, &node, 4) || !node) continue;
            uint8_t nb[0x100];
            if (!Copy((const void*)node, nb, sizeof(nb))) continue;
            for (size_t o = 0; o < sizeof(nb); o += 4) {
                const char* k = KindOfPtr(At<uintptr_t>(nb, o));
                if (k) { char part[64]; snprintf(part, sizeof(part), " node%u+%02X=%s", n, (unsigned)o, k); vis += part; }
            }
        }
        float w[16] = {};
        if (h.homeVob) Copy((const uint8_t*)h.homeVob + 0x3C, w, sizeof(w));
        Log("modelprobe: '%s' model %p vob %p nodes %u softskins %u attached %u fatness %.3f scale %.3f pos (%.0f %.0f %.0f)%s",
            name, model, h.homeVob, h.nodeCount, h.softSkinCount, h.attachedCount, h.fatness, h.scale, w[3], w[7], w[11], vis.c_str());
        for (uint32_t s = 0; s < h.softSkinCount && s < 16; ++s) {
            uintptr_t sk = 0;
            if (!Copy((const uint8_t*)h.softSkins + 4 * s, &sk, 4) || !sk) continue;
            ProgMeshView v;
            const bool pmOk = ReadProgMesh((const void*)sk, &v);
            uintptr_t ws = 0;
            Copy((const uint8_t*)sk + Skin_WeightStream, &ws, 4);
            uint8_t head[32] = {};
            if (ws) Copy((const void*)ws, head, sizeof(head));
            Log("modelprobe:   softskin %u %p mesh %s positions %u submeshes %u weightStream %p head %08X %08X %08X %08X %08X %08X %08X %08X",
                s, (void*)sk, pmOk ? "ok" : "unreadable", pmOk ? v.numPos : 0, pmOk ? v.numSub : 0, (void*)ws,
                At<uint32_t>(head, 0), At<uint32_t>(head, 4), At<uint32_t>(head, 8), At<uint32_t>(head, 12),
                At<uint32_t>(head, 16), At<uint32_t>(head, 20), At<uint32_t>(head, 24), At<uint32_t>(head, 28));
        }
    }
    if (g_dumped >= 8) return;
    // dump: before and after Render for the same model (positions change if the engine skins into the mesh)
    static const void* s_dumping = nullptr;
    if (!after) { if (s_dumping) return; s_dumping = model; }
    else if (s_dumping != model) return;
    std::vector<uint8_t>& b = g_dump;
    b.insert(b.end(), after ? "AFTR" : "BEFR", (after ? "AFTR" : "BEFR") + 4);
    Put32(b, (uint32_t)(uintptr_t)model);
    char nm[64] = {};
    memcpy(nm, name, strnlen(name, 63));
    b.insert(b.end(), nm, nm + 64);
    PutBlock(b, model, 0x300);
    if (h.homeVob) PutBlock(b, h.homeVob, 0x100); else Put32(b, 0);
    const uint32_t nn = h.nodeCount < 128 ? h.nodeCount : 128;
    Put32(b, nn);
    for (uint32_t n = 0; n < nn; ++n) {
        uintptr_t node = 0;
        Copy((const uint8_t*)h.nodes + 4 * n, &node, 4);
        Put32(b, (uint32_t)node);
        if (node) PutBlock(b, (const void*)node, 0x100); else Put32(b, 0);
        for (int k = 0; k < 8; ++k) {   // what the node's first dwords point at (proto node, names, visuals)
            uintptr_t p = 0;
            if (node) Copy((const uint8_t*)node + 4 * k, &p, 4);
            if (p) PutBlock(b, (const void*)p, 0x60); else Put32(b, 0);
        }
    }
    const uint32_t ns = h.softSkinCount < 16 ? h.softSkinCount : 16;
    Put32(b, ns);
    for (uint32_t s = 0; s < ns; ++s) {
        uintptr_t sk = 0;
        Copy((const uint8_t*)h.softSkins + 4 * s, &sk, 4);
        Put32(b, (uint32_t)sk);
        PutBlock(b, (const void*)sk, 0x200);
        ProgMeshView v = {};
        const bool ok = sk && ReadProgMesh((const void*)sk, &v);
        Put32(b, ok ? v.numPos : 0);
        if (ok) { PutBlock(b, v.pos, (size_t)v.numPos * 12); if (v.nrm) PutBlock(b, v.nrm, (size_t)v.numPos * 12); else Put32(b, 0); }
        uintptr_t ws = 0;
        if (sk) Copy((const uint8_t*)sk + Skin_WeightStream, &ws, 4);
        if (ws && !after) PutBlock(b, (const void*)ws, 256 * 1024); else Put32(b, 0);
    }
    if (after) {
        ++g_dumped;
        s_dumping = nullptr;
        const std::wstring path = std::wstring(ModuleDir()) + L"gothic_d3d12_modeldump.bin";
        FILE* f = _wfopen(path.c_str(), L"wb");
        if (f) {
            fwrite("G2MD", 1, 4, f);
            const uint32_t hdr[2] = {1, g_dumped};
            fwrite(hdr, 4, 2, f);
            fwrite(g_dump.data(), 1, g_dump.size(), f);
            fclose(f);
        }
        Log("modelprobe: dumped model %u ('%s') to gothic_d3d12_modeldump.bin (%u KB)", g_dumped, name, (unsigned)(g_dump.size() >> 10));
    }
}

// Phase 1D: a model rendered in the published world, with every mesh in g2render's ring, becomes an instance.
using ThisFn = void*(__fastcall*)(void* self, void* edx);
uint32_t AniTexture(uint32_t tex) {
    __try { return (uint32_t)(uintptr_t)((ThisFn)kGetAniTexture)((void*)(uintptr_t)tex, nullptr); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool SetTexAniState(const void* model) {   // what Render does first (and again, identically)
    __try {
        const uintptr_t libs = At<uintptr_t>(model, M_MeshLibs + Arr_Ptr);
        const uint32_t n = At<uint32_t>(model, M_MeshLibs + Arr_Num);
        if (n > 64) return false;
        for (uint32_t i = 0; i < n; ++i)
            if (void* lib = ((void* const*)libs)[i]) ((ThisFn)kUpdateTexList)(lib, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The textures this model shows on its soft skins; false while one is not in g2render yet (tracked: sent soon).
bool SetHeadTexAniState(const void* morphMesh) {   // zCMorphMesh texAniState +0x40 (reference header): the face variant
    __try { ((ThisFn)kUpdateTexList)((uint8_t*)morphMesh + 0x40, nullptr); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ShownTextures(ModelMeshSet* set);
bool ModelSwaps(const void* model, ModelMeshSet* set) {
    if (!SetTexAniState(model)) return false;
    if (set->morph && (!set->morphMesh || !SetHeadTexAniState(set->morphMesh))) set->morph = 0;   // head: the stream
    return ShownTextures(set);
}
bool ShownTextures(ModelMeshSet* set) {
    std::vector<uint32_t> bases;
    ModelSwapBases(*set, &bases);
    ModelTextureSwaps(bases, &AniTexture, set);
    bool sent = true;
    for (uint32_t t = 0; t < set->texRemapCount; ++t) {
        TextureFeedTrack(set->texRemap[t][1]);
        sent = sent && TextureFeedSent(set->texRemap[t][1]);
    }
    return sent;
}

std::unordered_map<const void*, std::vector<const void*>> g_headMesh;   // recorded model -> head, extra morphs' ProgMeshes
// [Debug] Probe1E: why a model stays with the game, once per prototype name and reason
std::unordered_set<std::string> g_whyLogged;
bool Why(const void* model, const char* reason) {
    if (Probe1EEnabled()) {
        char name[64] = {};
        ProtoName(model, name, sizeof(name));
        if (g_whyLogged.size() < 400 && g_whyLogged.insert(std::string(name) + "|" + reason).second) {
            ModelHeaderInfo h;
            const bool hh = ReadModelHeader(model, &h);
            Log("probe1e: model %s left to the game: %s (skins %u nodes %u)", name, reason, hh ? h.softSkinCount : 0, hh ? h.nodeCount : 0);
        }
    }
    return false;
}
bool RecordModel(const void* model) {
    if (!WorldFrameInWorldBsp()) return false;   // inventory previews, other worlds: inside the published world's BSP only
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h)) return Why(model, "header unreadable");
    if (!h.homeVob) return Why(model, "no home vob");
    if (VobFaded(h.homeVob)) return Why(model, "see-through");   // the stream draws it
    ModelMeshSet set;
    if (!ModelFeedEnsure(model, MeshFeedWorldSeq(), &set)) return Why(model, set.skinCount || set.rigidCount ? "meshes not all sent" : "no skin or rigid mesh");
    if (!ModelSwaps(model, &set)) return Why(model, "texture variant not sent");
    std::vector<float> nodes;
    float world[16];
    if (!ReadModelNodes(model, &nodes)) return Why(model, "nodes unreadable");
    if (!ReadVobWorld(h.homeVob, world)) return false;
    if (!ModelFrameHasName(model)) {   // for snapshot rows
        char name[64] = {};
        ProtoName(model, name, sizeof(name));
        ModelFrameSetName(model, name);
    }
    if (!ModelFrameRecord(model, set, world, nodes.data(), (uint32_t)(nodes.size() / 12), h.fatness, h.scale)) return false;
    auto& hm = g_headMesh[model];
    hm.assign(1, set.morph ? (const void*)(uintptr_t)set.morph : nullptr);
    for (uint32_t x = 0; x < set.extraMorphCount; ++x) hm.push_back((const void*)(uintptr_t)set.extraMorph[x]);
    return true;
}
// After Render: the head's positions as the engine morphed them for this frame (findings c).
void RecordHead(const void* model) {
    auto it = g_headMesh.find(model);
    if (it == g_headMesh.end()) return;
    std::vector<float> pos;
    for (uint32_t i = 0; i < (uint32_t)it->second.size(); ++i)
        if (it->second[i] && MeshFeedMorphPositions(it->second[i], &pos))
            ModelFrameMorphPositions(model, pos.data(), (uint32_t)(pos.size() / 3), i);
}

// Phase 1E Task 1: the head (zCMorphMesh on a node): where its current positions live and how often they change,
// and which texture it shows. Up to 6 models, 120 renders each, one summary line per model.
uint32_t Checksum(const void* progMesh, uint32_t* numPos) {
    ProgMeshView pv;
    *numPos = 0;
    if (!progMesh || !ReadProgMesh(progMesh, &pv)) return 0;
    *numPos = pv.numPos;
    uint32_t h = 2166136261u;
    std::vector<uint8_t> b;
    CopyUpTo(pv.pos, &b, (size_t)pv.numPos * 12);
    for (uint8_t c : b) h = (h ^ c) * 16777619u;
    return h;
}
void ProbeHead(const void* model) {
    struct Track { uint32_t renders, protoChanged, mmChanged, lastProto, lastMm; };
    static std::unordered_map<const void*, Track> tracks;
    auto it = tracks.find(model);
    if (it == tracks.end() && tracks.size() >= 6) return;
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h)) return;
    uintptr_t morph = 0;
    for (uint32_t n = 0; n < h.nodeCount && n < 256 && !morph; ++n) {
        uintptr_t node = 0, visual = 0, vt = 0;
        if (!Copy((const uint8_t*)h.nodes + 4 * n, &node, 4) || !node) continue;
        if (!Copy((const uint8_t*)node + 0x08, &visual, 4) || !visual) continue;
        if (Copy((const void*)visual, &vt, 4) && vt == kMorphVtable) morph = visual;
    }
    if (!morph) return;
    uintptr_t proto = 0, mm = 0;
    Copy((const uint8_t*)morph + 0x34, &proto, 4);
    Copy((const uint8_t*)morph + 0x38, &mm, 4);
    uint32_t np = 0, nm = 0;
    const uint32_t cp = Checksum((const void*)proto, &np), cm = Checksum((const void*)mm, &nm);
    char name[64] = {};
    ProtoName(model, name, sizeof(name));
    if (it == tracks.end()) {
        char rp[64] = "?", rm[64] = "?";
        uintptr_t vt = 0;
        if (proto && Copy((const void*)proto, &vt, 4)) VtableRttiName((const void*)vt, rp, sizeof(rp));
        if (mm && Copy((const void*)mm, &vt, 4)) VtableRttiName((const void*)vt, rm, sizeof(rm));
        uintptr_t mat = 0, tex = 0;
        ProgMeshView pv;
        if (proto && ReadProgMesh((const void*)proto, &pv) && pv.numSub) mat = pv.sub[0].material;
        if (mat) Copy((const uint8_t*)mat + 0x34, &tex, 4);
        char tn[64] = "";
        if (tex) ReadZString((const uint8_t*)tex + 0x10, tn, sizeof(tn));
        const uint32_t ani = tex ? AniTexture((uint32_t)tex) : 0;
        Log("probe1e: head %s model %p morph %p +0x34 %p %s (%u positions) +0x38 %p %s (%u positions) material %p "
            "texture %p %s surface %p shown frame %p surface %p", name, model, (void*)morph, (void*)proto, rp, np, (void*)mm, rm,
            nm, (void*)mat, (void*)tex, tn, TextureSurface(tex), (void*)(uintptr_t)ani, TextureSurface(ani));
        tracks[model] = {1, 0, 0, cp, cm};
        return;
    }
    Track& t = it->second;
    if (t.renders >= 120) return;
    if (cp != t.lastProto) ++t.protoChanged;
    if (cm != t.lastMm) ++t.mmChanged;
    t.lastProto = cp; t.lastMm = cm;
    if (++t.renders == 120)
        Log("probe1e: head %s model %p: +0x34 positions changed in %u of 119 renders, +0x38 in %u", name, model,
            t.protoChanged, t.mmChanged);
}

using RenderFn = int(__fastcall*)(void* self, void* edx, void* ctx);
int __fastcall D_ModelRender(void* self, void* edx, void* ctx) {
    ++g_renders;
    if (g_diag) Diagnose(self, false);
    const bool rec = ModelFrameEnabled() && RecordModel(self);
    const bool mark = ModelFrameEnabled() && ModelFrameShouldMark(self, rec);   // g2render may still draw it from the last record
    if (mark) ModelMarkerPush(self);
    const int r = ((RenderFn)g_orig)(self, edx, ctx);
    if (mark) ModelMarkerPop();
    if (rec) RecordHead(self);
    if (Probe1EEnabled()) ProbeHead(self);
    if (g_diag) Diagnose(self, true);
    return r;
}

void* g_origMorph = nullptr;
const void* VisualOf(const void* vob) {
    uintptr_t v = 0;
    return vob && Copy((const uint8_t*)vob + kVobVisualOffset, &v, 4) ? (const void*)v : nullptr;
}
constexpr int kCtxVob = 1;                       // zTRenderContext dword 1 = the vob
constexpr uintptr_t kMorphRender = 0x005A6370;
constexpr size_t Morph_Proto = 0x34, MorphProto_Name = 0x0C;
bool RecordFreeMorph(const void* vob, const void* morph) {
    if (!WorldFrameInWorldBsp()) return false;
    ModelMeshSet set;
    float world[16];
    std::vector<float> nodes;
    if (!FreeMorphSet(vob, morph, MeshFeedWorldSeq(), &set) || !SetHeadTexAniState(morph) || !ShownTextures(&set) ||
        !FreeMorphPose(vob, world, &nodes))
        return false;
    if (!ModelFrameHasName(vob)) {   // for snapshot rows
        char name[64] = {};
        uintptr_t proto = 0;
        if (Copy((const uint8_t*)morph + Morph_Proto, &proto, 4) && proto) ReadZString((const uint8_t*)proto + MorphProto_Name, name, sizeof(name));
        ModelFrameSetName(vob, name);
    }
    return ModelFrameRecord(vob, set, world, nodes.data(), 1, 0, 1);
}
int __fastcall D_MorphRender(void* self, void* edx, void* ctx) {
    uint32_t v = 0;
    if (!ModelFrameEnabled() || CurrentModel() || !Copy((const uint8_t*)ctx + 4 * kCtxVob, &v, 4) || !v || VisualOf((const void*)(uintptr_t)v) != self)
        return ((RenderFn)g_origMorph)(self, edx, ctx);   // a head: its character takes care of it
    const void* vob = (const void*)(uintptr_t)v;
    const bool rec = RecordFreeMorph(vob, self);
    const bool mark = ModelFrameShouldMark(vob, rec);
    if (mark) ModelMarkerPush(vob);
    const int r = ((RenderFn)g_origMorph)(self, edx, ctx);
    if (mark) ModelMarkerPop();
    std::vector<float> pos;
    if (rec && MeshFeedMorphPositions(MorphProgMesh(self), &pos)) ModelFrameMorphPositions(vob, pos.data(), (uint32_t)(pos.size() / 3));
    return r;
}

// The pose at packet commit (ModelFrameSetPoseReader): the model must still be a zCModel on the same vob.
bool EnginePose(const void* model, float world[16], std::vector<float>* nodes) {
    uintptr_t vt = 0;
    __try { vt = *(const uintptr_t*)model; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (vt != kModelVtable) return FreeMorphPose(model, world, nodes);
    ModelHeaderInfo h;
    return ReadModelHeader(model, &h) && h.homeVob && ReadVobWorld(h.homeVob, world) && ReadModelNodes(model, nodes);
}
}  // namespace
void ModelProtoName(const void* model, char* name, size_t cap) { ProtoName(model, name, cap); }

// zCVob (reference header, values only): flags +0x104 (bit 0x4 visual alpha), visual alpha +0xCC
bool VobFaded(const void* vob) {
    if (!vob) return false;
    uint32_t flags = 0;
    float alpha = 1.0f;
    __try {
        flags = At<uint32_t>(vob, 0x104);
        alpha = At<float>(vob, 0xCC);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return (flags & 0x4) && alpha < 0.999f;
}

bool FreeMorphSet(const void* vob, const void* morphMesh, uint32_t worldSeq, ModelMeshSet* set) {
    *set = {};
    if (!morphMesh || VisualOf(vob) != morphMesh || VobFaded(vob) || worldSeq != MeshFeedWorldSeq()) return false;
    const void* mesh = MorphProgMesh(morphMesh);
    if (!mesh) return false;
    set->morph = MeshFeedRequestMorph(mesh, morphMesh);
    set->morphMesh = morphMesh;
    return set->morph != 0;
}
bool FreeMorphPose(const void* vob, float world[16], std::vector<float>* nodes) {
    if (!MorphProgMesh(VisualOf(vob)) || VobFaded(vob) || !ReadVobWorld(vob, world)) return false;
    nodes->assign(12, 0.0f);
    (*nodes)[0] = (*nodes)[5] = (*nodes)[10] = 1.0f;
    return true;
}

bool ReadModelHeader(const void* model, ModelHeaderInfo* out) {
    if (!model || !out) return false;
    memset(out, 0, sizeof(*out));
    __try {
        out->homeVob = At<const void*>(model, M_HomeVob);
        out->nodes = At<uintptr_t>(model, M_Nodes + Arr_Ptr);
        out->nodeCount = At<uint32_t>(model, M_Nodes + Arr_Num);
        out->softSkins = At<uintptr_t>(model, M_Skins + Arr_Ptr);
        out->softSkinCount = At<uint32_t>(model, M_Skins + Arr_Num);
        out->attachedCount = At<uint32_t>(model, M_Attached + Arr_Num);
        out->fatness = At<float>(model, M_Fat);
        out->scale = At<float>(model, M_Scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

bool ModelProbeInstall(bool diagnostics) {
    g_diag = diagnostics;
    if (g_orig) return true;
    char rtti[64] = "";
    if (!VtableRttiName((const void*)kModelVtable, rtti, sizeof(rtti)) || strcmp(rtti, ".?AVzCModel@@") != 0 ||
        ((void**)kModelVtable)[kRenderSlot] != (void*)kModelRender) {
        Log("modelprobe: vtable %08X is '%s', not zCModel with Render at %08X - probe off", (unsigned)kModelVtable, rtti, (unsigned)kModelRender);
        return false;
    }
    void** slot = (void**)kModelVtable + kRenderSlot;
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { Log("modelprobe: vtable not writable"); return false; }
    g_orig = *slot;
    *slot = (void*)&D_ModelRender;
    VirtualProtect(slot, sizeof(void*), old, &old);
    ModelFrameSetPoseReader(&EnginePose);
    slot = (void**)kMorphVtable + kRenderSlot;
    if (!VtableRttiName((const void*)kMorphVtable, rtti, sizeof(rtti)) || strcmp(rtti, ".?AVzCMorphMesh@@") != 0 || *slot != (void*)kMorphRender ||
        !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old))
        Log("modelprobe: zCMorphMesh's render not found - fish, flags and water plants stay with the game");
    else {
        g_origMorph = *slot;
        *slot = (void*)&D_MorphRender;
        VirtualProtect(slot, sizeof(void*), old, &old);
    }
    Log("modelprobe: zCModel vtable %08X render slot hooked (%p)", (unsigned)kModelVtable, g_orig);
    return true;
}

bool ModelReadFar(const void* model, ModelFar* o) {
    ModelHeaderInfo h;
    if (!ReadModelHeader(model, &h) || !h.homeVob || VobFaded(h.homeVob)) return false;
    if (!ModelFeedEnsure(model, MeshFeedWorldSeq(), &o->set) || (o->set.morphMesh && !o->set.morph)) return false;   // nobody without a head
    if (!ModelSwaps(model, &o->set)) return false;
    bool sent = true;                        // here no drawing of the game's covers one that is white until its textures come
    auto there = [&](uint32_t mesh) { sent = MeshFeedTexturesSent((const void*)(uintptr_t)mesh) && sent; };
    for (uint32_t s = 0; s < o->set.skinCount; ++s) there(o->set.skin[s]);
    for (uint32_t r = 0; r < o->set.rigidCount; ++r) there(o->set.rigid[r].meshId);
    if (o->set.morph) there(o->set.morph);
    for (uint32_t x = 0; x < o->set.extraMorphCount; ++x) there(o->set.extraMorph[x]);
    if (!sent || !ReadModelNodes(model, &o->nodes) || !ReadVobWorld(h.homeVob, o->world)) return false;
    if (o->set.morph && !MeshFeedMorphPositions((const void*)(uintptr_t)o->set.morph, &o->morph)) return false;
    for (uint32_t x = 0; x < o->set.extraMorphCount; ++x) MeshFeedMorphPositions((const void*)(uintptr_t)o->set.extraMorph[x], &o->extra[x]);
    o->model = model;
    o->fatness = h.fatness; o->scale = h.scale;
    return true;
}
