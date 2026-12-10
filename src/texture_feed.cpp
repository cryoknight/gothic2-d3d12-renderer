#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "texture_feed.h"
#include "render_link.h"
#include "common.h"

namespace {
constexpr size_t Tex_Surface = 0xD4;   // zCTexture -> IDirectDrawSurface7* (zCTex_D3D)

struct Tracked { uintptr_t id; void* sent; bool pending; };
TexReader g_reader = nullptr;
std::vector<Tracked> g_tracked;
std::unordered_map<uintptr_t, size_t> g_index;
std::unordered_set<void*> g_dirty;
std::vector<uint8_t> g_bytes;

bool SurfaceOf(uintptr_t tex, void** out) {
    __try { memcpy(out, (const uint8_t*)tex + Tex_Surface, sizeof(void*)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Writes one record; false when the ring lacks room (the consumer is behind).
bool Put(uint8_t* region, const TexRecord& r, const std::vector<uint8_t>& payload) {
    TexRingHeader* h = (TexRingHeader*)region;
    uint8_t* data = region + sizeof(TexRingHeader);
    const uint64_t need = G2TexRecordSize(r.bytes);
    if (need > h->cap) return false;
    const uint64_t readPos = *(volatile uint64_t*)&h->readPos;
    uint64_t pos = h->writePos;
    const uint64_t off = pos % h->cap, toEnd = h->cap - off;
    const uint64_t skip = toEnd < need ? toEnd : 0;
    if (h->cap - (pos - readPos) < skip + need) return false;
    if (skip) {
        if (toEnd >= sizeof(TexRecord)) { TexRecord z = {}; memcpy(data + off, &z, sizeof(z)); }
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

void TextureFeedSetReader(TexReader reader) { g_reader = reader; }

void* TextureSurface(uintptr_t texId) {
    void* s = nullptr;
    return texId && SurfaceOf(texId, &s) ? s : nullptr;
}

void TextureFeedReset() { g_tracked.clear(); g_index.clear(); g_dirty.clear(); }

void TextureFeedTrack(uintptr_t id) {
    if (!id || g_index.count(id)) return;
    g_index[id] = g_tracked.size();
    g_tracked.push_back({id, nullptr, false});
}

void TextureFeedDirty(void* surface) { if (surface && !g_tracked.empty()) g_dirty.insert(surface); }

void TextureFeedFlushTo(uint8_t* region) {
    if (!g_reader || !region) return;
    bool full = false;
    for (Tracked& t : g_tracked) {
        void* s = nullptr;
        if (!SurfaceOf(t.id, &s) || !s) continue;
        if (s != t.sent || g_dirty.count(s)) t.pending = true;
        if (!t.pending || full) continue;
        TexRecord r = {};
        if (!g_reader(s, &r, &g_bytes) || g_bytes.empty()) continue;   // not filled yet: try next flush
        r.id = (uint32_t)t.id;
        r.bytes = (uint32_t)g_bytes.size();
        if (G2TexRecordSize(r.bytes) > ((const TexRingHeader*)region)->cap) {   // can never fit: drop it
            LOG_ONCE("texture feed: %ux%u texture larger than the ring - not sent", r.w, r.h);
            t.sent = s; t.pending = false;
            continue;
        }
        if (!Put(region, r, g_bytes)) { full = true; continue; }
        t.sent = s;
        t.pending = false;
    }
    g_dirty.clear();
}

void TextureFeedFlush() {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    if (blob && LinkAlive()) TextureFeedFlushTo(blob);
}
