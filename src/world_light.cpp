#include <algorithm>
#include "world_light.h"
#include <string.h>
#include "common.h"
#include <stdio.h>
#include <unordered_map>

namespace {
struct Key {
    uint32_t x, y, z;
    bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        uint32_t h = k.x * 0x9E3779B1u;
        h ^= (k.y + 0x7F4A7C15u) * 0x85EBCA77u;
        h ^= (k.z + 0x165667B1u) * 0xC2B2AE3Du;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
        return h;
    }
};
struct Entry { uint8_t level; bool lightmapped; bool ambiguous; uint32_t lightStat; float uv[2], lmuv[2]; const void* feature; };   // ambiguous: polygons
                                                                                                  // at this position differ
bool g_diagWant[2] = {false, false};
wchar_t g_dumpPath[MAX_PATH] = {};   // non-empty: the next frame is dumped here
FILE* g_dump = nullptr;

bool ReadFeature(const void* f, uint32_t* stat, uint32_t* dyn) {   // fault-safe: the game may have freed it
    if (!f) return false;
    __try {
        memcpy(stat, (const uint8_t*)f + 0x0C, 4);
        memcpy(dyn, (const uint8_t*)f + 0x10, 4);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

std::unordered_map<Key, Entry, KeyHash> g_pos;
uint32_t g_cur[2][256];          // learned colour per level (valid where g_has)
bool g_has[2][256];
uint32_t g_frameMin[2][256];     // this frame's per-channel minimum (valid where g_seen)
bool g_seen[2][256];
uint32_t g_lut[2][256];
// Set 0 (vertex-lit): the engine draws lightStat x the sky's light colour, so one per-channel scale (colour at level
// 255, may exceed 255) describes every level - levels off screen follow the sky with the rest (session 1C-2).
float g_scale[3];
bool g_hasScale;

Key MakeKey(const float p[3]) {
    Key k;
    memcpy(&k.x, &p[0], 4); memcpy(&k.y, &p[1], 4); memcpy(&k.z, &p[2], 4);
    return k;
}
int Ch(uint32_t c, int sh) { return (int)((c >> sh) & 255); }
uint32_t Rgb(int r, int g, int b) {
    auto cl = [](int v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
    return 0xFF000000u | (cl(r) << 16) | (cl(g) << 8) | cl(b);
}
uint32_t MinRgb(uint32_t a, uint32_t b) {
    return Rgb(Ch(a, 16) < Ch(b, 16) ? Ch(a, 16) : Ch(b, 16), Ch(a, 8) < Ch(b, 8) ? Ch(a, 8) : Ch(b, 8),
               Ch(a, 0) < Ch(b, 0) ? Ch(a, 0) : Ch(b, 0));
}
// darker channels are taken at once; brighter ones move 1/16 of the way
uint32_t Follow(uint32_t cur, uint32_t s) {
    int o[3];
    const int sh[3] = {16, 8, 0};
    for (int i = 0; i < 3; ++i) {
        const int c = Ch(cur, sh[i]), n = Ch(s, sh[i]);
        o[i] = n <= c ? n : c + (n - c) / 16;
    }
    return Rgb(o[0], o[1], o[2]);
}
uint32_t Scale(uint32_t c, int num, int den) {
    return Rgb(Ch(c, 16) * num / den, Ch(c, 8) * num / den, Ch(c, 0) * num / den);
}
uint32_t Lerp(uint32_t a, uint32_t b, int t, int n) {   // a + (b - a) * t / n
    return Rgb(Ch(a, 16) + (Ch(b, 16) - Ch(a, 16)) * t / n, Ch(a, 8) + (Ch(b, 8) - Ch(a, 8)) * t / n,
               Ch(a, 0) + (Ch(b, 0) - Ch(a, 0)) * t / n);
}
void BuildLut(int s) {
    int lo = -1, hi = -1;
    for (int i = 0; i < 256; ++i) if (g_has[s][i]) { if (lo < 0) lo = i; hi = i; }
    if (lo < 0) { memset(g_lut[s], 0, sizeof(g_lut[s])); return; }
    int prev = -1;
    for (int i = 0; i < 256; ++i) {
        if (g_has[s][i]) { g_lut[s][i] = g_cur[s][i]; prev = i; continue; }
        if (i < lo) { g_lut[s][i] = lo ? Scale(g_cur[s][lo], i, lo) : g_cur[s][lo]; continue; }
        if (i > hi) { g_lut[s][i] = hi ? Scale(g_cur[s][hi], i, hi) : g_cur[s][hi]; continue; }
        int next = i + 1;
        while (!g_has[s][next]) ++next;
        g_lut[s][i] = Lerp(g_cur[s][prev], g_cur[s][next], i - prev, next - prev);
    }
}

// This frame's scale from the per-level minima: the median estimate per channel over levels >= 16 (low levels round
// badly), skipping saturated samples, which hide how bright the sky is. A median, not the darkest: a few vertices
// draw far below the sky (black, or stale per-frame light) and turned the whole world black (session 1C-3).
bool FrameScale(float out[3]) {
    const int sh[3] = {16, 8, 0};
    float est[3][256];
    int n = 0;
    for (int pass = 0; pass < 2 && n == 0; ++pass) {
        for (int i = 1; i < 256; ++i) {
            if (!g_seen[0][i] || (pass == 0 && i < 16)) continue;
            const uint32_t c = g_frameMin[0][i];
            if (Ch(c, 16) == 255 || Ch(c, 8) == 255 || Ch(c, 0) == 255) continue;
            for (int k = 0; k < 3; ++k) est[k][n] = Ch(c, sh[k]) * 255.0f / i;
            ++n;
        }
    }
    if (n == 0) return false;
    for (int k = 0; k < 3; ++k) {
        std::nth_element(est[k], est[k] + n / 2, est[k] + n);
        out[k] = est[k][n / 2];
    }
    return true;
}
void BuildScaleLut() {
    for (int i = 0; i < 256; ++i)
        g_lut[0][i] = Rgb((int)(g_scale[0] * i / 255.0f + 0.5f), (int)(g_scale[1] * i / 255.0f + 0.5f),
                          (int)(g_scale[2] * i / 255.0f + 0.5f));
}
}  // namespace

size_t LightPosCount() { return g_pos.size(); }

void LightReset() {
    g_hasScale = false;
    g_pos.clear();
    memset(g_has, 0, sizeof(g_has));
    memset(g_seen, 0, sizeof(g_seen));
    memset(g_lut, 0, sizeof(g_lut));
}

void LightLearn(int set, int level, uint32_t argb) {
    if (set < 0 || set > 1 || level < 0 || level > 255) return;
    g_frameMin[set][level] = g_seen[set][level] ? MinRgb(g_frameMin[set][level], argb) : (argb | 0xFF000000u);
    g_seen[set][level] = true;
}

void LightDumpNextFrame(const wchar_t* path) { wcsncpy_s(g_dumpPath, path ? path : L"", _TRUNCATE); }

void LightFrameEnd() {
    if (g_dump) { fclose(g_dump); g_dump = nullptr; }
    float fs[3];
    if (FrameScale(fs)) {
        for (int k = 0; k < 3; ++k)   // darker at once, brighter 1/16 of the way (torch-lit samples barely move it)
            g_scale[k] = !g_hasScale || fs[k] <= g_scale[k] ? fs[k] : g_scale[k] + (fs[k] - g_scale[k]) / 16.0f;
        g_hasScale = true;
        BuildScaleLut();
    }
    for (int i = 0; i < 256; ++i) g_seen[0][i] = g_seen[1][i] = false;
    // Lightmapped (set 1): the engine draws the vertex's static light unless a torch is near; the table stays
    // empty, so g2render uses the vertex light itself (session 1C-3: torch-lit samples taught it orange).
}

const uint32_t* LightLut(int set) { return g_lut[set ? 1 : 0]; }

bool LightKeepsPosition(const float pos[3]) { return (KeyHash()(MakeKey(pos)) & 63) == 0; }

void LightAddWorldVertex(const float pos[3], uint32_t lightStat, bool lightmapped, const float* uv, const float* lmuv,
                         const void* feature) {
    if (!LightKeepsPosition(pos)) return;
    int lv = Ch(lightStat, 16);
    if (Ch(lightStat, 8) > lv) lv = Ch(lightStat, 8);
    if (Ch(lightStat, 0) > lv) lv = Ch(lightStat, 0);
    auto it = g_pos.find(MakeKey(pos));
    if (it != g_pos.end()) {   // a shared corner: a stream sample here cannot tell which polygon's level it shows
        if (it->second.level != lv || it->second.lightmapped != lightmapped) it->second.ambiguous = true;
        return;
    }
    Entry e = {(uint8_t)lv, lightmapped, false, lightStat, {0, 0}, {0, 0}, feature};
    if (uv) { e.uv[0] = uv[0]; e.uv[1] = uv[1]; }
    if (lmuv) { e.lmuv[0] = lmuv[0]; e.lmuv[1] = lmuv[1]; }
    g_pos[MakeKey(pos)] = e;
}

void LightExcludePosition(const float pos[3]) {
    if (!LightKeepsPosition(pos)) return;
    Entry e = {};
    e.ambiguous = true;
    auto r = g_pos.emplace(MakeKey(pos), e);
    r.first->second.ambiguous = true;
}

static void OpenPendingDump() {
    if (g_dumpPath[0] && !g_dump) {
        _wfopen_s(&g_dump, g_dumpPath, L"w");
        g_dumpPath[0] = 0;
        if (g_dump) fprintf(g_dump, "set,x,y,z,ambiguous,stream,lightStatExtracted,lightStatNow,lightDynNow\n");
    }
}

bool LightDumpActive() { return g_dumpPath[0] != 0 || g_dump != nullptr; }

void LightDumpLine(const char* line) {
    OpenPendingDump();
    if (g_dump && line) fprintf(g_dump, "%s\n", line);
}

void LightDumpDraw(const uint8_t* v, uint32_t stride, uint32_t count, const char* state) {
    OpenPendingDump();
    if (!g_dump || !v) return;
    uint32_t world = 0;
    for (uint32_t i = 0; i < count; ++i) {
        float pos[3];
        memcpy(pos, v + (size_t)i * stride, 12);
        if (LightKeepsPosition(pos) && g_pos.count(MakeKey(pos))) ++world;
    }
    fprintf(g_dump, "#draw,%u,%u,%s\n", count, world, state ? state : "");
}

int LightSampleStream(const uint8_t* v, uint32_t stride, uint32_t count, uint32_t diffuseOffset, bool lightmapped) {
    if (!v || g_pos.empty()) return 0;
    OpenPendingDump();
    int matched = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* p = v + (size_t)i * stride;
        float pos[3];
        memcpy(pos, p, 12);
        if (!LightKeepsPosition(pos)) continue;
        auto it = g_pos.find(MakeKey(pos));
        if (it == g_pos.end() || it->second.lightmapped != lightmapped) continue;
        uint32_t dif;
        memcpy(&dif, p + diffuseOffset, 4);
        if (g_dump) {
            uint32_t sNow = 0, dNow = 0;
            ReadFeature(it->second.feature, &sNow, &dNow);
            fprintf(g_dump, "%d,%.1f,%.1f,%.1f,%d,%08X,%08X,%08X,%08X\n", lightmapped ? 1 : 0, pos[0], pos[1], pos[2],
                    it->second.ambiguous ? 1 : 0, dif, it->second.lightStat, sNow, dNow);
        }
        if (it->second.ambiguous) continue;
        LightLearn(lightmapped ? 1 : 0, it->second.level, dif);
        ++matched;
    }
    return matched;
}

void LightDiagRequest() { g_diagWant[0] = g_diagWant[1] = true; }
bool LightDiagWanted(bool lightmapped) { return g_diagWant[lightmapped ? 1 : 0] && !g_pos.empty(); }

void LightDiagLog(const uint8_t* v, uint32_t stride, uint32_t count, bool lightmapped, const char* state) {
    if (!v || !LightDiagWanted(lightmapped)) return;
    int shown = 0;
    for (uint32_t i = 0; i < count && shown < 3; ++i) {
        const uint8_t* p = v + (size_t)i * stride;
        float pos[3], t[4] = {0, 0, 0, 0};
        memcpy(pos, p, 12);
        if (!LightKeepsPosition(pos)) continue;
        auto it = g_pos.find(MakeKey(pos));
        if (it == g_pos.end() || it->second.ambiguous) continue;
        uint32_t dif;
        memcpy(&dif, p + 12, 4);
        memcpy(t, p + 16, lightmapped ? 16 : 8);
        const Entry& e = it->second;
        if (!shown) Log("light diag %s: %s", lightmapped ? "lightmapped (242)" : "vertex-lit (142)", state);
        Log("light diag   pos (%.0f %.0f %.0f): stream diffuse %08X uv (%.4f %.4f) uv1 (%.4f %.4f) | world lightStat %08X%s uv (%.4f %.4f) lmuv (%.4f %.4f) lut %08X",
            pos[0], pos[1], pos[2], dif, t[0], t[1], t[2], t[3], e.lightStat, e.lightmapped ? " (lightmapped)" : "", e.uv[0], e.uv[1],
            e.lmuv[0], e.lmuv[1], g_lut[lightmapped ? 1 : 0][e.level]);
        ++shown;
    }
    if (shown) g_diagWant[lightmapped ? 1 : 0] = false;
}

void LightLogTables() {
    for (int s = 0; s < 2; ++s) {
        int n = 0;
        for (int i = 0; i < 256; ++i) n += g_has[s][i];
        if (s == 0) n = g_hasScale ? 256 : 0;   // one sky scale covers every level
        Log("light table %d (%s): %d levels learned; 0:%08X 32:%08X 64:%08X 128:%08X 192:%08X 255:%08X", s, s ? "lightmapped" : "vertex-lit", n,
            g_lut[s][0], g_lut[s][32], g_lut[s][64], g_lut[s][128], g_lut[s][192], g_lut[s][255]);
    }
}
