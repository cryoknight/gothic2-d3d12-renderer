#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "texture_feed.h"
#include "render_link.h"
#include "common.h"
#include "world_dump.h"

namespace {
constexpr size_t Tex_Surface = 0xD4;   // zCTexture -> IDirectDrawSurface7* (zCTex_D3D)

struct Tracked { uintptr_t id; void* sent; bool pending; uint32_t sends; bool newSurface, unlocked; uint64_t hash; uint32_t waits; const char* why; uint32_t askAt = 60; };
// FNV-1a over the record header and pixels: the game's texture cache rewrites textures with identical pixels as it
// cycles them (session 1C-4), and those are not resent.
uint64_t Hash(const TexRecord& r, const std::vector<uint8_t>& b) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](const uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; } };
    const uint32_t k[4] = {r.w, r.h, r.levels, r.fmt};
    mix((const uint8_t*)k, sizeof(k));
    mix(b.data(), b.size());
    return h;
}
// Diagnostics (session 1C-4: ~280 textures resent every flush): why each resend happened, logged per 600 flushes.
uint32_t g_flushes = 0, g_sendNew = 0, g_sendUnlocked = 0, g_sendFirst = 0;
TexReader g_reader = nullptr;
TexLoader g_loader = nullptr;
double g_loadMs = 0, g_loadMax = 0;
uint32_t g_loads = 0;
uintptr_t g_wanted = 0;    // the texture the next TextureFeedLoadWanted loads
const char* g_readWhy = nullptr;
std::vector<Tracked> g_tracked;
std::unordered_map<uintptr_t, size_t> g_index;
std::unordered_set<void*> g_dirty;
bool g_paused = false;
std::vector<uint8_t> g_bytes;

bool SurfaceOf(uintptr_t tex, void** out) {
    if (tex & 1) { *out = (void*)(tex & ~(uintptr_t)1); return true; }   // known by its surface only (Phase 1H effects)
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
void TextureFeedSetLoader(TexLoader loader) { g_loader = loader; }
void TextureFeedLoadWanted() {
    if (!g_wanted || !g_loader) return;
    const uintptr_t id = g_wanted;
    g_wanted = 0;
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    g_loader(id);
    QueryPerformanceCounter(&b);
    const double ms = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart;
    g_loadMs += ms; g_loadMax = ms > g_loadMax ? ms : g_loadMax; ++g_loads;
}
void TextureFeedNoteReadFailure(const char* why) { g_readWhy = why; }
TexFeedUnsent TextureFeedUnsent(uint32_t minFlushes) {
    TexFeedUnsent u = {};
    for (const Tracked& t : g_tracked) {
        if (t.sends || t.waits < minFlushes) continue;
        if (t.why) ++u.unreadable; else ++u.noSurface;
        if (u.n < 8) { u.id[u.n] = (uint32_t)t.id; u.why[u.n] = t.why; ++u.n; }
    }
    return u;
}

void* TextureSurface(uintptr_t texId) {
    void* s = nullptr;
    return texId && SurfaceOf(texId, &s) ? s : nullptr;
}

size_t TextureFeedTrackedCount() { return g_tracked.size(); }

void TextureFeedReset() { g_wanted = 0; g_tracked.clear(); g_index.clear(); g_dirty.clear(); }

void TextureFeedTrack(uintptr_t id) {
    if (!id || g_index.count(id)) return;
    g_index[id] = g_tracked.size();
    Tracked t = {id, nullptr, false, 0, false, false, 0, 0, nullptr};
    g_tracked.push_back(t);
}

bool TextureFeedSent(uintptr_t id) {
    auto it = g_index.find(id);
    return it != g_index.end() && g_tracked[it->second].sends > 0;
}

void TextureFeedSentSurfaces(std::unordered_set<uint32_t>* out) {
    out->clear();
    for (const Tracked& t : g_tracked) if ((t.id & 1) && t.sends) out->insert((uint32_t)t.id);
}

void TextureFeedDirty(void* surface) { if (surface && !g_tracked.empty()) g_dirty.insert(surface); }

void TextureFeedPause(bool on) { g_paused = on; }
void TextureFeedFlushTo(uint8_t* region) {
    if (!g_reader || !region) return;
    if (g_paused) {
        if (!g_dirty.empty()) for (Tracked& t : g_tracked) if (t.sent && g_dirty.count(t.sent)) t.pending = t.unlocked = true;
        g_dirty.clear();
        return;
    }
    bool full = false;
    for (Tracked& t : g_tracked) {
        void* s = nullptr;
        if (!SurfaceOf(t.id, &s) || !s) {
            if (!t.sends) {
                ++t.waits;
                t.why = nullptr;
                if (g_loader && !g_wanted && t.waits > t.askAt) {   // one at a time, kept until it is loaded
                    t.askAt = t.waits + 600;
                    g_wanted = t.id;
                }
            }
            continue;
        }
        if (s != t.sent || g_dirty.count(s)) {
            t.pending = true;
            if (t.sent && s != t.sent) t.newSurface = true;
            if (s == t.sent) t.unlocked = true;
        }
        if (!t.pending || full) continue;
        TexRecord r = {};
        g_readWhy = nullptr;
        if (!g_reader(s, &r, &g_bytes) || g_bytes.empty()) {   // not filled yet: try next flush
            if (!t.sends) { ++t.waits; t.why = g_readWhy ? g_readWhy : "no pixels"; }
            continue;
        }
        r.id = (uint32_t)t.id;
        if (!(t.id & 1)) ReadObjectName((const void*)t.id, r.name);   // odd: only a surface is known (effects)
        r.bytes = (uint32_t)g_bytes.size();
        const uint64_t hash = Hash(r, g_bytes);
        if (t.sends && hash == t.hash) {   // same pixels as g2render already has
            t.newSurface = t.unlocked = false;
            t.sent = s; t.pending = false;
            continue;
        }
        if (G2TexRecordSize(r.bytes) > ((const TexRingHeader*)region)->cap) {   // can never fit: drop it
            LOG_ONCE("texture feed: %ux%u texture larger than the ring - not sent", r.w, r.h);
            t.sent = s; t.pending = false;
            continue;
        }
        if (!Put(region, r, g_bytes)) { full = true; continue; }
        if (!t.sends) ++g_sendFirst;
        else if (t.newSurface) ++g_sendNew;
        else ++g_sendUnlocked;
        if (++t.sends == 4)
            Log("texture feed: %08X (%ux%u fmt %u) resent 3 times: %s", (uint32_t)t.id, r.w, r.h, r.fmt,
                t.newSurface ? "its surface changed" : "the game unlocked it");
        t.newSurface = t.unlocked = false;
        t.hash = hash;
        t.sent = s;
        t.pending = false;
    }
    g_dirty.clear();
    if ((g_flushes + 1) % 600 == 0 && g_loads) {
        Log("texture feed: %u textures loaded for g2render, %.2f ms each, at most %.2f ms", g_loads, g_loadMs / g_loads, g_loadMax);
        g_loads = 0; g_loadMs = g_loadMax = 0;
    }
    if ((g_flushes + 1) % 3600 == 0) {   // session DM-3: textured polygons drawn white - which textures never went, why
        const TexFeedUnsent u = TextureFeedUnsent(600);
        if (u.n) {
            Log("texture feed: %u tracked textures never sent after 600+ flushes: %u without a surface, %u unreadable",
                u.noSurface + u.unreadable, u.noSurface, u.unreadable);
            for (int i = 0; i < u.n; ++i) {
                char name[64] = "?";
                ReadZString((const uint8_t*)(uintptr_t)u.id[i] + 0x10, name, sizeof(name));
                Log("  %08X %s: %s", u.id[i], name, u.why[i] ? u.why[i] : "no surface (the game has not loaded it)");
            }
        }
    }
    if (++g_flushes % 600 == 0 && (g_sendNew || g_sendUnlocked)) {
        Log("texture feed: 600 flushes: %u first sends, %u resends after a surface change, %u after an unlock",
            g_sendFirst, g_sendNew, g_sendUnlocked);
        g_sendFirst = g_sendNew = g_sendUnlocked = 0;
    }
}

void TextureFeedFlush() {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    if (blob && LinkAlive()) TextureFeedFlushTo(blob);
}
