#include "vob_mesh.h"
#include <windows.h>
#include <string.h>
#include <unordered_map>
#include <algorithm>
#include "common.h"
#include "render_link.h"
#include "texture_feed.h"
#include "vob_probe.h"
#include "world_extract.h"
#include "model_mesh.h"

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
    MeshRecord rec;
    std::vector<uint8_t> payload;     // until written
    bool layoutLogged = false;        // MeshFeedMorphPositions: a changed layout reported once
};
std::unordered_map<uintptr_t, Entry> g_meshes;
std::vector<uintptr_t> g_queue;       // queued ids in request order
uint32_t g_worldSeq = 0;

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
                    std::vector<MeshSub>* subsOut, std::vector<uint32_t>* coveredTex) {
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
        if (!ReadWorldMaterial(sb.material, &mat, &skip) || skip) continue;   // blended/portal: the stream keeps it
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
        MeshSub ms = {mat.texId, mat.alphaMode, (uint32_t)idx.size(), sb.numTri * 3};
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

bool BuildMeshRecord(const void* visual, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                     std::vector<uint32_t>* coveredTex) {
    payload->clear();
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    if (!BuildMeshVerts(visual, &verts, &idx, &subs, coveredTex)) return false;
    *r = {};
    r->meshId = (uint32_t)(uintptr_t)visual;
    r->worldSeq = worldSeq;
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

static uint32_t Request(const void* visual, uint32_t kind) {
    const uintptr_t id = (uintptr_t)visual;
    if (!id) return 0;
    Sig sig = {};
    if (!ReadSig(visual, &sig)) return 0;
    auto it = g_meshes.find(id);
    if (it != g_meshes.end() && (!(it->second.sig == sig) || it->second.kind != kind)) {   // another mesh now: again
        g_meshes.erase(it);
        it = g_meshes.end();
    }
    if (it == g_meshes.end()) {
        Entry e;
        e.sig = sig;
        e.kind = kind;
        const bool built = kind == MESH_SKINNED ? BuildSkinRecord(visual, g_worldSeq, &e.rec, &e.payload, &e.tex)
                                                : BuildMeshRecord(visual, g_worldSeq, &e.rec, &e.payload, &e.tex);
        if (built) e.rec.kind = kind;
        e.state = built ? State::Queued : State::Failed;
        if (e.state == State::Queued) {
            for (uint32_t t : e.tex) if (t) TextureFeedTrack(t);
            g_queue.push_back(id);
        }
        g_meshes.emplace(id, std::move(e));
        return 0;
    }
    return it->second.state == State::Sent ? (uint32_t)id : 0;
}

uint32_t MeshFeedRequest(const void* visual) { return Request(visual, MESH_STATIC); }
uint32_t MeshFeedRequestSkinned(const void* softSkin) { return Request(softSkin, MESH_SKINNED); }
uint32_t MeshFeedRequestMorph(const void* progMesh) { return Request(progMesh, MESH_MORPH_BASE); }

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

