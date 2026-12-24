#include "preview_frame.h"
#include "vob_mesh.h"
#include <map>
#include <string.h>
#include <tuple>

namespace {
// (vob, visual, viewport x, y): the selected item is the same vob drawn again in a larger viewport
using Key = std::tuple<const void*, const void*, int, int>;
struct Entry {
    uint32_t cell;
    uint64_t lastFrame;           // the frame it was last noted in
    uint64_t replacedFrame;       // the frame its quad was drawn in (0: none)
    PreviewInstance inst;
};
bool g_on = false;
uint64_t g_frame = 1;
std::map<Key, Entry> g_entries;
bool g_cellUsed[kG2MaxPreviews] = {};
std::map<Key, uint32_t> g_committed, g_covered;   // key -> cell

bool Alloc(uint32_t* cell) {
    for (uint32_t c = 0; c < kG2MaxPreviews; ++c)
        if (!g_cellUsed[c]) { g_cellUsed[c] = true; *cell = c; return true; }
    return false;
}
// clip' = clip * M: NDC x in [-1, 1] onto the cell's left w pixels, y onto its top h pixels
void Remap(const float p[16], float w, float h, float out[16]) {
    const float sx = w / kG2PreviewCell, sy = h / kG2PreviewCell, ox = sx - 1, oy = 1 - sy;
    for (int r = 0; r < 4; ++r) {
        const float* a = p + 4 * r;
        float* o = out + 4 * r;
        o[0] = a[0] * sx + a[3] * ox;
        o[1] = a[1] * sy + a[3] * oy;
        o[2] = a[2];
        o[3] = a[3];
    }
}
}  // namespace

void PreviewFrameReset() {
    g_entries.clear(); g_committed.clear(); g_covered.clear();
    memset(g_cellUsed, 0, sizeof(g_cellUsed));
    g_frame = 1;
}
void PreviewFrameEnable(bool on) { g_on = on; }
bool PreviewFrameEnabled() { return g_on; }

PreviewAction PreviewFrameNote(const VobDraw& d, const float proj[16], const float vp[4], PreviewQuad* q) {
    if (!g_on || d.worldPass || !d.vob || !d.visual) return PreviewAction::Stream;
    if (vp[2] <= 0 || vp[3] <= 0 || vp[2] > kG2PreviewCell || vp[3] > kG2PreviewCell) return PreviewAction::Stream;
    const Key k = {d.vob, d.visual, (int)vp[0], (int)vp[1]};
    auto it = g_entries.find(k);
    if (it == g_entries.end()) {
        uint32_t cell;
        if (!Alloc(&cell)) return PreviewAction::Stream;   // all cells taken: the stream draws it
        it = g_entries.emplace(k, Entry{cell, 0, 0, {}}).first;
    }
    Entry& e = it->second;
    if (e.lastFrame == g_frame)   // a later draw (submesh) of the same item this frame
        return e.replacedFrame == g_frame ? PreviewAction::Drop : PreviewAction::Stream;
    e.lastFrame = g_frame;
    PreviewInstance& pi = e.inst;
    pi = {};
    pi.meshId = (uint32_t)(uintptr_t)d.visual;
    pi.cell = e.cell;
    pi.ambient = d.ambient;
    pi.size[0] = (uint32_t)vp[2]; pi.size[1] = (uint32_t)vp[3];
    pi.numLights = d.numLights < kG2MaxVobLights ? d.numLights : kG2MaxVobLights;
    memcpy(pi.lights, d.lights, sizeof(VobLight) * pi.numLights);
    memcpy(pi.objToView, d.world, sizeof(pi.objToView));   // WORLD is object -> camera (VIEW identity), lights camera space
    Remap(proj, vp[2], vp[3], pi.proj);
    auto cv = g_covered.find(k);
    if (cv == g_covered.end() || cv->second != e.cell) return PreviewAction::Stream;
    uint32_t r[4];
    G2PreviewCellRect(e.cell, r);
    q->cell = e.cell;
    q->dst[0] = (int)vp[0]; q->dst[1] = (int)vp[1]; q->dst[2] = (int)(vp[0] + vp[2]); q->dst[3] = (int)(vp[1] + vp[3]);
    q->src[0] = (int)r[0]; q->src[1] = (int)r[1]; q->src[2] = (int)r[0] + (int)vp[2]; q->src[3] = (int)r[1] + (int)vp[3];
    e.replacedFrame = g_frame;
    return PreviewAction::Quad;
}

uint32_t PreviewFrameCommit(PreviewInstance* slot, uint32_t cap) {
    g_committed.clear();
    if (!g_on) return 0;
    uint32_t n = 0;
    for (auto& kv : g_entries) {
        const Entry& e = kv.second;
        if (e.lastFrame + 1 != g_frame || n == cap) continue;   // not in the last finished frame
        if (!MeshFeedRequest(std::get<1>(kv.first)) || !MeshFeedTexturesSent(std::get<1>(kv.first))) continue;          // not in g2render yet: the stream keeps drawing it
        slot[n++] = e.inst;
        g_committed[kv.first] = e.cell;
    }
    return n;
}
void PreviewFrameCover() { g_covered = g_committed; }
void PreviewFrameUncover() { g_covered.clear(); }

void PreviewFrameEndFrame() {
    ++g_frame;
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        if (it->second.lastFrame + 2 < g_frame) {   // absent for 2 whole frames
            g_cellUsed[it->second.cell] = false;
            it = g_entries.erase(it);
        } else ++it;
    }
}
int PreviewFrameCellOf(const void* vob, const void* visual) {
    for (const auto& kv : g_entries)
        if (std::get<0>(kv.first) == vob && std::get<1>(kv.first) == visual) return (int)kv.second.cell;
    return -1;
}
