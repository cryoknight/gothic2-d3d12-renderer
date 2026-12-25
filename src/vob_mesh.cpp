#include "vob_mesh.h"
#include <windows.h>
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <algorithm>
#include "common.h"
#include "render_link.h"
#include "texture_feed.h"
#include "vob_probe.h"
#include "world_extract.h"
#include "model_mesh.h"
#include "world_dump.h"

namespace {
enum class State : uint8_t { Queued, Sent, Failed };
// What a visual's address held when its record was built: positions, counts and submesh list. Another mesh at the
// same address (a freed visual's memory reused) differs here, and is sent again.
struct Sig {
    uint32_t pos, numPos, subs, numSub;
    bool operator==(const Sig& o) const { return pos == o.pos && numPos == o.numPos && subs == o.subs && numSub == o.numSub; }
};
bool ReadSig(const void* visual, Sig* out) {
    __try {
        const uint8_t* p = (const uint8_t*)visual;
        memcpy(&out->pos, p + pm::Proto_Positions, 4);
        memcpy(&out->numPos, p + pm::Proto_NumPositions, 4);
        memcpy(&out->subs, p + pm::Proto_Submeshes, 4);
        memcpy(&out->numSub, p + pm::Proto_NumSubmeshes, 4);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Entry {
    State state;
    Sig sig;
    uint32_t kind;                    // MeshKind it was built as
    std::vector<uint32_t> tex;        // texture ids of the sent submeshes
    std::vector<uint32_t> blendTex;   // of them, those of see-through parts
    MeshRecord rec;
    std::vector<uint8_t> payload;     // until written
    bool layoutLogged = false;        // MeshFeedMorphPositions: a changed layout reported once
};
std::unordered_map<uintptr_t, Entry> g_meshes;
std::unordered_map<uintptr_t, bool> g_morphVt;      // vtables of visuals: zCMorphMesh?
std::vector<uintptr_t> g_queue;       // queued ids in request order
uint32_t g_worldSeq = 0;
bool g_paused = false;

bool SafeCopy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Same writer rules as the texture ring (see TexRingHeader); false when the ring lacks room.
bool Put(uint8_t* region, const MeshRecord& r, const std::vector<uint8_t>& payload) {
    TexRingHeader* h = (TexRingHeader*)region;
    uint8_t* data = region + sizeof(TexRingHeader);
    const uint64_t need = G2MeshRecordSize(r.bytes);
    if (need > h->cap) return false;
    const uint64_t readPos = *(volatile uint64_t*)&h->readPos;
    uint64_t pos = h->writePos;
    const uint64_t off = pos % h->cap, toEnd = h->cap - off;
    const uint64_t skip = toEnd < need ? toEnd : 0;
    if (h->cap - (pos - readPos) < skip + need) return false;
    if (skip) {
        if (toEnd >= sizeof(MeshRecord)) { MeshRecord z = {}; memcpy(data + off, &z, sizeof(z)); }
        pos += skip;
    }
    uint8_t* at = data + pos % h->cap;
    memcpy(at, &r, sizeof(r));
    memcpy(at + sizeof(r), payload.data(), r.bytes);
    MemoryBarrier();
    *(volatile uint64_t*)&h->writePos = pos + need;
    return true;
}
}  // namespace

bool BuildMeshVerts(const void* visual, std::vector<MeshVertex>* vertsOut, std::vector<uint32_t>* idxOut,
                    std::vector<MeshSub>* subsOut, std::vector<uint32_t>* coveredTex, bool seeThrough) {
    coveredTex->clear();
    vertsOut->clear(); idxOut->clear(); subsOut->clear();
    ProgMeshView v;
    if (!ReadProgMesh(visual, &v)) return false;
    std::vector<MeshVertex>& verts = *vertsOut;
    std::vector<uint32_t>& idx = *idxOut;
    std::vector<MeshSub>& subs = *subsOut;
    for (uint32_t s = 0; s < v.numSub; ++s) {
        const ProgMeshView::Sub& sb = v.sub[s];
        if (!sb.numTri) continue;
        WorldMaterial mat;
        bool skip = true;
        if (!ReadWorldMaterial(sb.material, &mat, &skip)) continue;
        const bool blended = seeThrough && ReadBlendMaterial(sb.material, &mat);
        if (skip && !blended) {   // the stream keeps it
            uint32_t w[4] = {};
            char name[64] = {}, vname[96] = {};
            SafeCopy(w, (const uint8_t*)sb.material + 0x34, 8);
            SafeCopy(w + 2, (const uint8_t*)sb.material + 0x70, 8);
            ReadZString((const uint8_t*)sb.material + 0x10, name, sizeof(name));
            ReadZString((const uint8_t*)visual + 0x10, vname, sizeof(vname));
            Log("mesh feed: part %u of %s left to the game: material %s texture %08X colour %08X flags %08X alpha function %08X",
                s, vname, name, w[0], w[1], w[2], w[3]);
            continue;
        }
        std::vector<uint8_t> wedges(sb.numWedge * pm::Wedge_Size);
        std::vector<uint16_t> tris(sb.numTri * 3);
        if (!SafeCopy(wedges.data(), sb.wedge, wedges.size()) || !SafeCopy(tris.data(), sb.tri, tris.size() * 2)) return false;
        const uint32_t base = (uint32_t)verts.size();
        for (uint32_t w = 0; w < sb.numWedge; ++w) {
            const uint8_t* wd = wedges.data() + w * pm::Wedge_Size;
            uint16_t p;
            memcpy(&p, wd + pm::Wedge_Pos, 2);
            MeshVertex mv;
            if (!SafeCopy(mv.pos, v.pos + 3 * p, 12)) return false;
            memcpy(mv.nrm, wd + pm::Wedge_Normal, 12);
            memcpy(mv.uv, wd + pm::Wedge_Uv, 8);
            verts.push_back(mv);
        }
        MeshSub ms = {mat.texId, mat.alphaMode, (uint32_t)idx.size(), sb.numTri * 3, (mat.color >> 24) / 255.0f, MaterialShine(sb.material)};
        for (uint16_t t : tris) idx.push_back(base + t);
        subs.push_back(ms);
        if (std::find(coveredTex->begin(), coveredTex->end(), mat.texId) == coveredTex->end()) coveredTex->push_back(mat.texId);
    }
    return !subs.empty();
}

bool MeshVertexPositions(const void* progMesh, std::vector<float>* out) {
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx, tex;
    std::vector<MeshSub> subs;
    if (!BuildMeshVerts(progMesh, &verts, &idx, &subs, &tex)) return false;
    out->resize(verts.size() * 3);
    for (size_t i = 0; i < verts.size(); ++i) memcpy(&(*out)[3 * i], verts[i].pos, 12);
    return true;
}

static bool BuildStaticRecord(const void* visual, uint32_t kind, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                              std::vector<uint32_t>* coveredTex);
bool BuildMeshRecord(const void* visual, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                     std::vector<uint32_t>* coveredTex) {
    return BuildStaticRecord(visual, MESH_STATIC, worldSeq, r, payload, coveredTex);
}
// A morph mesh's vertices must match MeshFeedMorphPositions: its see-through parts stay with the game.
static bool BuildStaticRecord(const void* visual, uint32_t kind, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                              std::vector<uint32_t>* coveredTex) {
    payload->clear();
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    if (!BuildMeshVerts(visual, &verts, &idx, &subs, coveredTex, kind == MESH_STATIC)) return false;
    *r = {};
    r->meshId = (uint32_t)(uintptr_t)visual;
    r->worldSeq = worldSeq;
    if (kind == MESH_STATIC) ReadObjectName(visual, r->name);
    r->vtxCount = (uint32_t)verts.size();
    r->idxCount = (uint32_t)idx.size();
    r->subCount = (uint32_t)subs.size();
    const size_t vb = verts.size() * sizeof(MeshVertex), ib = idx.size() * 4, sbytes = subs.size() * sizeof(MeshSub);
    r->bytes = (uint32_t)(vb + ib + sbytes);
    payload->resize(r->bytes);
    memcpy(payload->data(), verts.data(), vb);
    memcpy(payload->data() + vb, idx.data(), ib);
    memcpy(payload->data() + vb + ib, subs.data(), sbytes);
    return true;
}

void MeshFeedReset(uint32_t worldSeq) {
    g_morphVt.clear();
    g_meshes.clear();
    g_queue.clear();
    g_worldSeq = worldSeq;
}

static bool BuildSkinRecord(const void* softSkin, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                            std::vector<uint32_t>* coveredTex) {
    std::vector<SkinVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    coveredTex->clear();
    payload->clear();
    if (!BuildSkinMesh(softSkin, &v, &idx, &subs)) return false;
    for (const MeshSub& s : subs)
        if (std::find(coveredTex->begin(), coveredTex->end(), s.texId) == coveredTex->end()) coveredTex->push_back(s.texId);
    *r = {};
    r->meshId = (uint32_t)(uintptr_t)softSkin;
    r->worldSeq = worldSeq;
    r->kind = MESH_SKINNED;
    r->vtxCount = (uint32_t)v.size();
    r->idxCount = (uint32_t)idx.size();
    r->subCount = (uint32_t)subs.size();
    const size_t vb = v.size() * sizeof(SkinVertex), ib = idx.size() * 4, sbytes = subs.size() * sizeof(MeshSub);
    r->bytes = (uint32_t)(vb + ib + sbytes);
    payload->resize(r->bytes);
    memcpy(payload->data(), v.data(), vb);
    memcpy(payload->data() + vb, idx.data(), ib);
    memcpy(payload->data() + vb + ib, subs.data(), sbytes);
    return true;
}

// zCMorphMesh: +0x34 its zCMorphMeshProto, the name of whose file is a zSTRING at +0x0C ("ITRW_BOW_M_01.MMS")
static void ReadMorphName(const void* morphMesh, char (&out)[64]) {
    uintptr_t proto = 0;
    if (morphMesh && SafeCopy(&proto, (const uint8_t*)morphMesh + 0x34, 4) && proto) ReadObjectName((const uint8_t*)proto + 0x0C - 0x10, out);   // which reads at +0x10
}
// The mesh inside, when an object's visual is a zCMorphMesh. Asked for every object in every frame: the kind of a vtable is remembered.
static bool IsMorph(const void* visual) {
    uintptr_t vt = 0;
    if (!SafeCopy(&vt, visual, 4)) return false;
    auto it = g_morphVt.find(vt);
    if (it == g_morphVt.end()) {
        char name[64];
        it = g_morphVt.emplace(vt, VtableRttiName((const void*)vt, name, sizeof(name)) && !strcmp(name, ".?AVzCMorphMesh@@")).first;
    }
    return it->second;
}
static const void* MeshInMorph(const void* visual) { return IsMorph(visual) ? MorphProgMesh(visual) : nullptr; }
bool MeshIsMorph(const void* visual) { return visual && MeshInMorph(visual); }
bool MorphPlace(const void* visual, const void* verts, uint32_t stride, uint32_t count, float world[16]) {
    const void* mesh = visual ? MeshInMorph(visual) : nullptr;
    ProgMeshView view;
    if (!mesh || !verts || stride < 12 || !ReadProgMesh(mesh, &view)) return false;
    std::vector<double> x(3 * (size_t)count), y(x.size());
    for (uint32_t s = 0; s < view.numSub; ++s) {
        const ProgMeshView::Sub& sb = view.sub[s];
        if (sb.numWedge != count || count < 4) continue;
        double mx[3] = {}, my[3] = {}, size = 0;
        bool read = true;
        for (uint32_t i = 0; i < count && read; ++i) {
            uint16_t p;
            float a[3], b[3];
            read = SafeCopy(&p, sb.wedge + i * pm::Wedge_Size + pm::Wedge_Pos, 2) && p < view.numPos && SafeCopy(a, view.pos + 3 * p, 12) && SafeCopy(b, (const uint8_t*)verts + (size_t)i * stride, 12);
            for (int c = 0; c < 3 && read; ++c) { x[3 * i + c] = a[c]; y[3 * i + c] = b[c]; mx[c] += a[c] / (double)count; my[c] += b[c] / (double)count; }
        }
        if (!read) return false;
        double xx[3][3] = {}, yx[3][3] = {};                 // least squares: y - my = (x - mx) M
        for (uint32_t i = 0; i < count; ++i)
            for (int r = 0; r < 3; ++r) {
                const double u = x[3 * i + r] - mx[r];
                size = (std::max)(size, fabs(u));
                for (int c = 0; c < 3; ++c) { xx[r][c] += u * (x[3 * i + c] - mx[c]); yx[r][c] += u * (y[3 * i + c] - my[c]); }
            }
        double inv[3][3];
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) {
            const int a = (c + 1) % 3, b = (c + 2) % 3, d = (r + 1) % 3, e = (r + 2) % 3;
            inv[r][c] = xx[a][d] * xx[b][e] - xx[a][e] * xx[b][d];
        }
        const double det = xx[0][0] * inv[0][0] + xx[0][1] * inv[1][0] + xx[0][2] * inv[2][0];
        if (!(det > 1e-9 * pow(xx[0][0] + xx[1][1] + xx[2][2], 3))) continue;   // flat
        float m[16] = {};
        m[15] = 1;
        for (int c = 0; c < 3; ++c) {
            double t = my[c];
            for (int r = 0; r < 3; ++r) {
                double w = 0;
                for (int k = 0; k < 3; ++k) w += inv[r][k] / det * yx[k][c];
                m[4 * r + c] = (float)w;
                t -= mx[r] * w;
            }
            m[12 + c] = (float)t;
        }
        double off = 0;
        for (uint32_t i = 0; i < count; ++i) for (int c = 0; c < 3; ++c)
            off = (std::max)(off, fabs(x[3 * i] * m[c] + x[3 * i + 1] * m[4 + c] + x[3 * i + 2] * m[8 + c] + m[12 + c] - y[3 * i + c]));
        if (!(off < 0.02 + 2e-3 * size)) continue;
        memcpy(world, m, sizeof(m));
        return true;
    }
    return false;
}
static uint32_t Request(const void* visual, uint32_t kind, const void* morphMesh = nullptr) {
    const uintptr_t id = (uintptr_t)visual;
    if (!id) return 0;
    if (kind == MESH_STATIC && IsMorph(visual)) {            // known by the object's visual
        const void* mesh = MorphProgMesh(visual);
        if (!mesh) return 0;
        morphMesh = visual; visual = mesh;
    }
    Sig sig = {};
    if (!ReadSig(visual, &sig)) return 0;
    auto it = g_meshes.find(id);
    if (it != g_meshes.end() && (!(it->second.sig == sig) || it->second.kind != kind)) {   // another mesh now: again
        g_meshes.erase(it);
        it = g_meshes.end();
    }
    if (it == g_meshes.end() && g_paused) return 0;
    if (it == g_meshes.end()) {
        Entry e;
        e.sig = sig;
        e.kind = kind;
        const bool built = kind == MESH_SKINNED ? BuildSkinRecord(visual, g_worldSeq, &e.rec, &e.payload, &e.tex)
                                                : BuildStaticRecord(visual, kind, g_worldSeq, &e.rec, &e.payload, &e.tex);
        if (built) { e.rec.kind = kind; e.rec.meshId = (uint32_t)id; }
        if (built && morphMesh) ReadMorphName(morphMesh, e.rec.name);
        e.state = built ? State::Queued : State::Failed;
        if (e.state == State::Queued) {
            for (uint32_t t : e.tex) if (t) TextureFeedTrack(t);
            for (uint32_t s = 0; s < e.rec.subCount; ++s) {
                MeshSub ms;
                memcpy(&ms, e.payload.data() + e.payload.size() - (e.rec.subCount - s) * sizeof(ms), sizeof(ms));
                if (ms.alphaMode != WORLD_BLEND) continue;
                e.blendTex.push_back(ms.texId);
                char name[96] = {};
                ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name));
                Log("mesh feed: see-through part of %s: opacity %.2f, %u triangles", name, ms.opacity, ms.indexCount / 3);
            }
            g_queue.push_back(id);
        }
        g_meshes.emplace(id, std::move(e));
        return 0;
    }
    return it->second.state == State::Sent ? (uint32_t)id : 0;
}

void MeshFeedPause(bool on) { g_paused = on; }
uint32_t MeshFeedRequest(const void* visual) { return Request(visual, MESH_STATIC); }
uint32_t MeshFeedRequestSkinned(const void* softSkin) { return Request(softSkin, MESH_SKINNED); }
uint32_t MeshFeedRequestMorph(const void* progMesh, const void* morphMesh) { return Request(progMesh, MESH_MORPH_BASE, morphMesh); }

bool MeshFeedMorphPositions(const void* progMesh, std::vector<float>* out) {
    auto it = g_meshes.find((uintptr_t)progMesh);
    if (it == g_meshes.end() || it->second.state != State::Sent || it->second.kind != MESH_MORPH_BASE) return false;
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx, tex;
    std::vector<MeshSub> subs;
    if (!BuildMeshVerts(progMesh, &verts, &idx, &subs, &tex)) return false;
    Entry& e = it->second;
    if (verts.size() != e.rec.vtxCount || idx.size() != e.rec.idxCount || subs.size() != e.rec.subCount) {
        if (!e.layoutLogged) {
            e.layoutLogged = true;
            Log("models: morph mesh %p changed since it was sent (%u vertices, %u indices, %u parts; now %zu, %zu, %zu) - "
                "left to the game", progMesh, e.rec.vtxCount, e.rec.idxCount, e.rec.subCount, verts.size(), idx.size(),
                subs.size());
        }
        return false;
    }
    out->resize(verts.size() * 3);
    for (size_t i = 0; i < verts.size(); ++i) memcpy(&(*out)[3 * i], verts[i].pos, 12);
    return true;
}
uint32_t MeshFeedWorldSeq() { return g_worldSeq; }

bool MeshFeedCovers(const void* visual, uint32_t texId) {
    auto it = g_meshes.find((uintptr_t)visual);
    if (it == g_meshes.end() || it->second.state != State::Sent) return false;
    const auto& t = it->second.tex;   // g2render draws a submesh whose texture never arrived white: keep the stream
    return std::find(t.begin(), t.end(), texId) != t.end() && TextureFeedSent(texId);
}

bool MeshFeedTexturesSent(const void* visual) {
    auto it = g_meshes.find((uintptr_t)visual);
    if (it == g_meshes.end()) return false;
    for (uint32_t t : it->second.tex) if (t && !TextureFeedSent(t)) return false;
    return true;
}
void MeshFeedTextures(const void* visual, std::vector<uint32_t>* out) {
    auto it = g_meshes.find((uintptr_t)visual);
    if (it != g_meshes.end()) out->insert(out->end(), it->second.tex.begin(), it->second.tex.end());
}
bool MeshFeedCoversSurface(const void* visual, const void* surface) {
    auto it = g_meshes.find((uintptr_t)visual);
    if (!surface || it == g_meshes.end() || it->second.state != State::Sent) return false;
    for (uint32_t t : it->second.tex)
        if (t && TextureSurface(t) == surface && TextureFeedSent(t)) return true;
    return false;
}

bool MeshFeedSurfaceBlends(const void* visual, const void* surface) {
    auto it = g_meshes.find((uintptr_t)visual);
    if (!surface || it == g_meshes.end()) return false;
    for (uint32_t t : it->second.blendTex)
        if (t && TextureSurface(t) == surface) return true;
    return false;
}

void MeshFeedFlushTo(uint8_t* region) {
    if (!region) return;
    size_t done = 0;
    for (; done < g_queue.size(); ++done) {
        auto it = g_meshes.find(g_queue[done]);
        if (it == g_meshes.end() || it->second.state != State::Queued) continue;
        Entry& e = it->second;
        if (G2MeshRecordSize(e.rec.bytes) > ((const TexRingHeader*)region)->cap) {   // can never fit
            LOG_ONCE("mesh feed: a %u-vertex mesh is larger than the ring - it stays on the stream", e.rec.vtxCount);
            e.state = State::Failed;
            e.payload.clear();
            continue;
        }
        if (!Put(region, e.rec, e.payload)) break;   // the ring is full: the rest waits for the next flush
        e.state = State::Sent;
        e.payload.clear();
        e.payload.shrink_to_fit();
    }
    g_queue.erase(g_queue.begin(), g_queue.begin() + done);
}

size_t MeshFeedCount() { return g_meshes.size() + g_queue.size(); }

void MeshFeedFlush() {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    if (blob && LinkAlive()) MeshFeedFlushTo(blob + G2MeshRingOffset(size));
}

