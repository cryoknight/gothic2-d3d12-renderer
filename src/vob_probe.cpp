#include "vob_probe.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "common.h"
#include "world_dump.h"
#include "model_frame.h"
#include "world_frame.h"

namespace {
template <class T> T At(const void* base, size_t off) { T v; memcpy(&v, (const uint8_t*)base + off, sizeof(T)); return v; }

struct Mark { const void* vob; const void* visual; };
std::vector<Mark> g_marks;

// hook state
constexpr int kRenderSlot = 4;     // zCVisual::Render(zTRenderContext&) - hypothesis, confirmed by the session
void* g_origRender = nullptr;
void* g_origMorphRender = nullptr;
constexpr int kCtxVob = 1;          // zTRenderContext dword 1 = the vob (Phase 1C Task 1 session)
bool g_diag = false;                // [Debug] VobProbe: context logs, mesh dump, draw counts
std::unordered_map<uint32_t, uint64_t> g_drawCounts;   // (fvf << 1 | blend) -> draws inside the marker
uint32_t g_frames = 0;
uint64_t g_renders = 0;
std::vector<const void*> g_seen;   // distinct visuals in first-seen order (dump candidates)
std::unordered_set<const void*> g_seenSet;
bool g_dumped = false;
constexpr size_t kDumpMeshes = 300;

bool SafeCopy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SafeRead32(const void* p, uint32_t* v) { return SafeCopy(v, p, 4); }



int __fastcall D_ProgMeshRender(void* self, void*, void* ctx) {
    uint32_t vob = 0;
    SafeRead32((const uint8_t*)ctx + 4 * kCtxVob, &vob);
    ++g_renders;
    if (g_diag && !g_dumped && g_seenSet.size() < kDumpMeshes && g_seenSet.insert(self).second) g_seen.push_back(self);
    VisualMarkerPush((const void*)(uintptr_t)vob, self);
    const int r = ((int(__fastcall*)(void*, void*, void*))g_origRender)(self, nullptr, ctx);
    VisualMarkerPop();
    if (g_diag && !g_dumped && g_seen.size() >= kDumpMeshes) VobProbeDumpMeshes();
    return r;
}

int __fastcall D_MorphRender(void* self, void*, void* ctx) {
    uint32_t vob = 0;
    const bool mark = !CurrentModel() && !WorldFrameInWorldBsp() && MorphIsStill(self) && SafeRead32((const uint8_t*)ctx + 4 * kCtxVob, &vob);
    if (mark) VisualMarkerPush((const void*)(uintptr_t)vob, self);
    const int r = ((int(__fastcall*)(void*, void*, void*))g_origMorphRender)(self, nullptr, ctx);
    if (mark) VisualMarkerPop();
    return r;
}

void Put(std::vector<uint8_t>& b, const void* p, size_t n) { b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + n); }
void Put32(std::vector<uint8_t>& b, uint32_t v) { Put(b, &v, 4); }
}  // namespace

bool ReadProgMesh(const void* visual, ProgMeshView* out) {
    if (!visual || !out) return false;
    __try {
        const uint8_t* p = (const uint8_t*)visual;
        out->numPos = At<uint32_t>(p, pm::Proto_NumPositions);
        out->pos = At<const float*>(p, pm::Proto_Positions);
        out->nrm = At<uint32_t>(p, pm::Proto_NumNormals) == out->numPos ? At<const float*>(p, pm::Proto_Normals) : nullptr;
        out->numSub = At<uint32_t>(p, pm::Proto_NumSubmeshes);
        const uint8_t* subs = At<const uint8_t*>(p, pm::Proto_Submeshes);
        if (out->numPos == 0 || out->numPos > 65536 || !out->pos || out->numSub == 0 || out->numSub > pm::kMaxSub || !subs)
            return false;
        volatile float touch = out->pos[3 * out->numPos - 1];   // the whole position list is readable
        (void)touch;
        for (uint32_t s = 0; s < out->numSub; ++s) {
            const uint8_t* sm = subs + s * pm::Sub_Size;
            ProgMeshView::Sub& o = out->sub[s];
            o.material = At<uintptr_t>(sm, pm::Sub_Material);
            o.numTri = At<uint32_t>(sm, pm::Sub_NumTris);
            o.tri = At<const uint16_t*>(sm, pm::Sub_Tris);
            o.numWedge = At<uint32_t>(sm, pm::Sub_NumWedges);
            o.wedge = At<const uint8_t*>(sm, pm::Sub_Wedges);
            if (o.numTri > 65536 || o.numWedge > 65536 || (o.numTri && (!o.tri || !o.wedge))) return false;
            for (uint32_t i = 0; i < o.numTri * 3; ++i)
                if (o.tri[i] >= o.numWedge) return false;
            for (uint32_t w = 0; w < o.numWedge; ++w)
                if (At<uint16_t>(o.wedge, w * pm::Wedge_Size + pm::Wedge_Pos) >= out->numPos) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void VisualMarkerPush(const void* vob, const void* visual) { g_marks.push_back({vob, visual}); }
void VisualMarkerPop() { if (!g_marks.empty()) g_marks.pop_back(); }
const void* CurrentStaticVisual() { return g_marks.empty() ? nullptr : g_marks.back().visual; }
const void* CurrentStaticVob() { return g_marks.empty() ? nullptr : g_marks.back().vob; }
void VisualMarkerReset() { g_marks.clear(); }

bool VtableRttiName(const void* vtable, char* buf, size_t cap) {
    if (!vtable || !buf || cap < 2) return false;
    buf[0] = 0;
    __try {
        const uint32_t* col = ((const uint32_t* const*)vtable)[-1];
        if (!col || col[0] != 0) return false;   // locator signature 0 (x86)
        const char* name = (const char*)(uintptr_t)col[3] + 8;
        size_t n = 0;
        while (n + 1 < cap && name[n]) { buf[n] = name[n]; ++n; }
        buf[n] = 0;
        return n > 4 && strncmp(buf, ".?AV", 4) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { buf[0] = 0; return false; }
}

void VobProbeDumpMeshes() {
    if (g_dumped || !g_diag) return;
    g_dumped = true;
    std::vector<uint8_t> b;
    uint32_t written = 0, bad = 0;
    for (const void* vis : g_seen) {
        ProgMeshView v;
        if (!ReadProgMesh(vis, &v)) { ++bad; continue; }
        std::vector<uint8_t> m;
        Put32(m, (uint32_t)(uintptr_t)vis);
        Put32(m, v.numPos);
        std::vector<float> f(v.numPos * 3);
        if (!SafeCopy(f.data(), v.pos, f.size() * 4)) { ++bad; continue; }
        Put(m, f.data(), f.size() * 4);
        if (!v.nrm || !SafeCopy(f.data(), v.nrm, f.size() * 4)) std::fill(f.begin(), f.end(), 0.0f);
        Put(m, f.data(), f.size() * 4);
        Put32(m, v.numSub);
        bool ok = true;
        for (uint32_t s = 0; s < v.numSub && ok; ++s) {
            const ProgMeshView::Sub& sb = v.sub[s];
            Put32(m, (uint32_t)sb.material);
            char tex[64] = "";
            uint32_t texObj = 0;
            if (sb.material && SafeRead32((const uint8_t*)sb.material + 0x34, &texObj) && texObj)
                ReadZString((const uint8_t*)(uintptr_t)texObj + 0x10, tex, sizeof(tex));
            Put(m, tex, sizeof(tex));
            Put32(m, sb.numTri);
            std::vector<uint8_t> t(sb.numTri * pm::Tri_Size), w(sb.numWedge * pm::Wedge_Size);
            ok = SafeCopy(t.data(), sb.tri, t.size()) && SafeCopy(w.data(), sb.wedge, w.size());
            Put(m, t.data(), t.size());
            Put32(m, sb.numWedge);
            Put(m, w.data(), w.size());
        }
        if (!ok) { ++bad; continue; }
        b.insert(b.end(), m.begin(), m.end());
        ++written;
    }
    std::wstring path = std::wstring(ModuleDir()) + L"gothic_d3d12_vobmesh.bin";
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) { Log("vobprobe: cannot write the mesh dump"); return; }
    fwrite("G2VM", 1, 4, f);
    const uint32_t hdr[2] = {1, written};
    fwrite(hdr, 4, 2, f);
    fwrite(b.data(), 1, b.size(), f);
    fclose(f);
    Log("vobprobe: dumped %u meshes (%u unreadable) to gothic_d3d12_vobmesh.bin", written, bad);
}

void VobProbeInstall(bool diagnostics) {
    g_diag = diagnostics;
    if (g_origRender) return;
    // 2.6 fix: RTTI locator 0x847D90 -> vtable 0x8329CC; slot 4 = Render(zTRenderContext&) at 0x5C9470 (ends "ret 4").
    // The vtable's RTTI name and slot 4 must both match, or the probe stays off.
    constexpr uintptr_t kVtable = 0x008329CC, kRender = 0x005C9470;
    const uintptr_t vt = kVtable;
    char rtti[64] = "";
    if (!VtableRttiName((const void*)vt, rtti, sizeof(rtti)) || strcmp(rtti, ".?AVzCProgMeshProto@@") != 0 ||
        ((void**)vt)[kRenderSlot] != (void*)kRender) {
        Log("vobprobe: vtable %08X is '%s', not zCProgMeshProto with Render at %08X - probe off", (unsigned)vt, rtti, (unsigned)kRender);
        return;
    }
    void** slot = (void**)vt + kRenderSlot;
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { Log("vobprobe: vtable not writable"); return; }
    g_origRender = *slot;
    *slot = (void*)&D_ProgMeshRender;
    VirtualProtect(slot, sizeof(void*), old, &old);
    Log("vobprobe: zCProgMeshProto vtable %08X, render slot %d (%p) hooked", (unsigned)vt, kRenderSlot, g_origRender);
}

void VobProbeHookRenderOf(const void* visual) {
    static std::unordered_set<uintptr_t> done;
    uintptr_t vt = 0;
    if (!g_origRender || !visual || !SafeRead32(visual, (uint32_t*)&vt) || !vt || !done.insert(vt).second) return;
    void** slot = (void**)vt + kRenderSlot;
    void* cur = nullptr;
    if (!SafeCopy(&cur, slot, sizeof(cur)) || cur != g_origRender) return;   // already ours, or another Render
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return;
    *slot = (void*)&D_ProgMeshRender;
    VirtualProtect(slot, sizeof(void*), old, &old);
    char rtti[64] = "";
    VtableRttiName((const void*)vt, rtti, sizeof(rtti));
    Log("vobprobe: render slot of vtable %08X ('%s') hooked too", (unsigned)vt, rtti);
}

bool MorphIsStill(const void* morphMesh) {
    uint32_t moving = 1;   // zCMorphMesh's active movements: an array at +0x6C, its count the third dword
    return morphMesh && SafeRead32((const uint8_t*)morphMesh + 0x6C + 8, &moving) && !moving;
}

void VobProbeHookMorphRender(const void* morphMesh) {
    uint32_t vt = 0;
    char rtti[64] = "";
    if (!g_origRender || g_origMorphRender || !SafeRead32(morphMesh, &vt) || !VtableRttiName((const void*)(uintptr_t)vt, rtti, sizeof(rtti)) ||
        strcmp(rtti, ".?AVzCMorphMesh@@") != 0) return;
    void** slot = (void**)(uintptr_t)vt + kRenderSlot;
    void* cur = nullptr;
    DWORD old;
    if (!SafeCopy(&cur, slot, sizeof(cur)) || !cur || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return;
    g_origMorphRender = cur;
    *slot = (void*)&D_MorphRender;
    VirtualProtect(slot, sizeof(void*), old, &old);
    Log("vobprobe: zCMorphMesh vtable %08X, render slot %d (%p) hooked", vt, kRenderSlot, cur);
}

void VobProbeNoteDraw(uint32_t fvf, bool blend) {
    if (g_marks.empty() || !g_diag) return;
    ++g_drawCounts[(fvf << 1) | (blend ? 1u : 0u)];
}

void VobProbeOnFrame() {
    if (!g_origRender || ++g_frames % 3600 != 0) return;
    std::string line;
    for (auto& kv : g_drawCounts) {
        char part[64];
        snprintf(part, sizeof(part), " fvf %X%s: %llu", kv.first >> 1, (kv.first & 1) ? " blended" : "", (unsigned long long)kv.second);
        line += part;
    }
    Log("vobprobe: %u frames: %llu static-visual renders; draws inside them:%s", g_frames, (unsigned long long)g_renders, line.c_str());
}
