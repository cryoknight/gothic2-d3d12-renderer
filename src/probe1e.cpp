#include <vector>
#include <map>
#include <algorithm>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <string>
#include <unordered_set>
#include "probe1e.h"
#include "common.h"
#include "vob_frame.h"
#include "world_dump.h"

namespace {
constexpr uint32_t kProbe1ELines = 400;
bool g_on = false;
uint32_t g_lines = 0;
std::unordered_set<std::string> g_seen;

bool Line(const std::string& key) {
    if (!g_on || g_lines >= kProbe1ELines || g_seen.count(key)) return false;
    g_seen.insert(key);
    ++g_lines;
    return true;
}
void VisualName(const void* visual, char* out, size_t cap) {
    out[0] = 0;
    if (visual) ReadZString((const uint8_t*)visual + 0x10, out, cap);   // zCObject::objectName
    if (!out[0]) snprintf(out, cap, "%p", visual);
}
bool Identity(const float m[16]) {
    for (int i = 0; i < 16; ++i)
        if (fabsf(m[i] - ((i % 5) == 0 ? 1.0f : 0.0f)) > 1e-6f) return false;
    return true;
}
bool VobPos(const void* vob, float p[3]) {   // zCVob::trafoObjToWorld (+0x3C, column-vector 4x4): translation column
    if (!vob) return false;
    __try {
        const float* m = (const float*)((const uint8_t*)vob + 0x3C);
        p[0] = m[3]; p[1] = m[7]; p[2] = m[11];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadVert(const void* verts, size_t off, float q[3]) {
    __try { memcpy(q, (const uint8_t*)verts + off, 12); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uint32_t Stride(uint32_t fvf) {
    uint32_t s = 12;
    if (fvf & 0x10) s += 12;                 // normal
    if (fvf & 0x40) s += 4;                  // diffuse
    if (fvf & 0x80) s += 4;                  // specular
    s += 8 * ((fvf >> 8) & 0xF);             // uv sets
    return s;
}
}  // namespace

void Probe1EEnable(bool on) { g_on = on; if (on) Log("probe1e: on (wind draws, previews, kept model draws)"); }
bool Probe1EEnabled() { return g_on; }

void Probe1EStaticDraw(const void* vob, const void* visual, uint32_t fvf, const void* verts, uint32_t nv,
                       const float world[16], bool worldPass, const float vp[4], const float proj[16]) {
    if (!g_on) return;
    char name[64];
    VisualName(visual, name, sizeof(name));
    const bool ident = Identity(world);
    if (worldPass && !ident) return;   // ordinary 1C vob
    if (!Line(std::string(worldPass ? "W:" : "P:") + name)) return;
    if (worldPass) {
        uint32_t mode = 0;
        float strength = 0, p[3] = {};
        const bool w = ReadVobWind(vob, &mode, &strength);
        const bool hp = VobPos(vob, p);
        char vs[160] = "";
        const uint32_t st = Stride(fvf);
        for (uint32_t i = 0; i < nv && i < 3 && verts; ++i) {
            float q[3] = {};
            if (!ReadVert(verts, (size_t)i * st, q)) break;
            const size_t n = strlen(vs);
            snprintf(vs + n, sizeof(vs) - n, " (%.1f %.1f %.1f)", q[0], q[1], q[2]);
        }
        Log("probe1e: identity draw %s vob %p wind %s mode %u strength %.3f fvf %X verts %u vobpos %s%.1f %.1f %.1f first%s",
            name, vob, w ? "read" : "unreadable", mode, strength, fvf, nv, hp ? "" : "(unreadable) ", p[0], p[1], p[2], vs);
    } else {
        Log("probe1e: preview draw %s vob %p fvf %X verts %u world-identity %d viewport %.0f %.0f %.0f %.0f "
            "proj %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f",
            name, vob, fvf, nv, ident ? 1 : 0, vp[0], vp[1], vp[2], vp[3], proj[0], proj[5], proj[10], proj[11], proj[14],
            proj[15], proj[8], proj[9]);
    }
}

void Probe1EModelKept(const void* model, const char* modelName, const void* surface, uint32_t fvf, uint32_t nv,
                      bool identityWorld) {
    if (!g_on) return;
    char key[96];
    snprintf(key, sizeof(key), "K:%s:%p", modelName ? modelName : "?", surface);
    if (!Line(key)) return;
    Log("probe1e: kept model draw %s model %p surface %p fvf %X verts %u world-identity %d", modelName ? modelName : "?",
        model, surface, fvf, nv, identityWorld ? 1 : 0);
}

namespace {
constexpr size_t kCensusMax = 300;
std::map<std::string, uint32_t> g_census;       // signature -> draws since the last report
std::string CensusKey(const CensusDraw& d) {
    char k[256];
    snprintf(k, sizeof(k), "%s %s fvf %X prim %u blend %u/%u zwrite %u phase %u tex %ux%u%s", d.kind, d.name ? d.name : "",
             d.fvf, d.prim, d.srcBlend, d.dstBlend, d.zwrite, d.phase, d.texW, d.texH, d.alpha < 0.999f ? " faded" : "");
    return k;
}
}  // namespace
bool CensusNote(const CensusDraw& d) {
    const std::string k = CensusKey(d);
    auto it = g_census.find(k);
    if (it != g_census.end()) { ++it->second; return false; }
    if (g_census.size() >= kCensusMax) return false;
    g_census[k] = 1;
    Log("census: new: %s (first: %u vertices, alpha %.2f)", k.c_str(), d.nv, d.alpha);
    return true;
}
uint32_t CensusCount(const CensusDraw& d) {
    auto it = g_census.find(CensusKey(d));
    return it == g_census.end() ? 0 : it->second;
}
void CensusReport() {
    std::vector<std::pair<uint32_t, const std::string*>> v;
    for (auto& kv : g_census) if (kv.second) v.push_back({kv.second, &kv.first});
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < v.size() && i < 40; ++i) Log("census: %7u %s", v[i].first, v[i].second->c_str());
    for (auto& kv : g_census) kv.second = 0;
}

bool Probe1ECopy(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

namespace {
struct EffectKind { uint32_t draws, corners; };
std::map<std::string, EffectKind> g_effects;
}
void Probe1EEffect(const char* key, const void* verts, uint32_t nv, const float w[16], const float vw[16]) {
    EffectKind& e = g_effects[key];
    if (!e.draws++) {
        struct V { float x, y, z; uint32_t diffuse; float u, v; } c[6] = {};
        const uint32_t n = nv < 6 ? nv : 6;
        Probe1ECopy(c, verts, n * sizeof(V));
        Log("effect kind (%u corners): %s", nv, key);
        Log("  world %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f at %.1f %.1f %.1f; view row3 %.1f %.1f %.1f", w[0], w[1], w[2], w[4], w[5], w[6], w[8], w[9], w[10], w[12], w[13], w[14], vw[12], vw[13], vw[14]);
        for (uint32_t i = 0; i < n; ++i) Log("  corner %u: %.1f %.1f %.1f diffuse %08X uv %.3f %.3f", i, c[i].x, c[i].y, c[i].z, c[i].diffuse, c[i].u, c[i].v);
    }
    e.corners += nv;
}
void Probe1EEffectReport() {
    for (auto& e : g_effects) Log("effect total: %6u draws %7u corners | %s", e.second.draws, e.second.corners, e.first.c_str());
    g_effects.clear();
}
