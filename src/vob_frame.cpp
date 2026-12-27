#include "vob_frame.h"
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "common.h"
#include "vob_mesh.h"
#include "world_dump.h"
#include "world_light.h"
#include <stdio.h>

namespace {
struct Key {
    const void* vob;
    const void* visual;
    bool operator==(const Key& o) const { return vob == o.vob && visual == o.visual; }
};
struct KeyHash {
    size_t operator()(const Key& k) const { return (size_t)k.vob * 31 ^ (size_t)k.visual; }
};

struct Note {
    VobDraw d;
    bool objToWorld;                              // d.world is the vob's object -> world (a wind vob), not -> camera
    float wind;
};
std::vector<Note> g_cur;                          // this frame's notes
std::unordered_set<Key, KeyHash> g_curKeys;
float g_view[16];
bool g_haveView = false;
std::vector<std::pair<Key, VobInstance>> g_ready; // last frame's instances (world space), for the next packet
std::unordered_set<Key, KeyHash> g_covered;       // committed with the current packet

// General 4x4 inverse (Gauss-Jordan, partial pivoting); false if singular.
bool Invert(const float* m, float* out) {
    double a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j) a[i][j] = j < 4 ? m[4 * i + j] : (j - 4 == i ? 1.0 : 0.0);
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-12) return false;
        if (p != c) for (int j = 0; j < 8; ++j) { const double t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        const double d = a[c][c];
        for (int j = 0; j < 8; ++j) a[c][j] /= d;
        for (int r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double f = a[r][c];
            if (f != 0) for (int j = 0; j < 8; ++j) a[r][j] -= f * a[c][j];
        }
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[4 * i + j] = (float)a[i][j + 4];
    return true;
}
void Mul(const float* a, const float* b, float* o) {   // o = a * b, row-major
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float t = 0;
            for (int k = 0; k < 4; ++k) t += a[4 * i + k] * b[4 * k + j];
            o[4 * i + j] = t;
        }
}
void Xform(const float* v, float w, const float* m, float* o) {   // o = (v, w) * m
    float t[3];
    for (int j = 0; j < 3; ++j) t[j] = v[0] * m[j] + v[1] * m[4 + j] + v[2] * m[8 + j] + w * m[12 + j];
    memcpy(o, t, sizeof(t));
}
}  // namespace

namespace { bool g_enabled = true, g_vegetation = false; float g_windScale = 1.0f; }
void VobFrameSetWindScale(float scale) { g_windScale = scale >= 0 && scale <= 10 ? scale : 1.0f; }
void VobFrameEnableVegetation(bool on) { g_vegetation = on; }
bool VobFrameVegetation() { return g_vegetation; }
void VobFrameEnable(bool on) { g_enabled = on; if (!on) VobFrameReset(); }
bool VobFrameEnabled() { return g_enabled; }

namespace { std::unordered_map<const void*, float> g_defaultWind; }   // per visual, by name (VobFrameReset forgets)
void VobFrameReset() {
    g_cur.clear(); g_curKeys.clear(); g_ready.clear(); g_covered.clear(); g_defaultWind.clear();
    g_haveView = false;
}

void VobFrameSetView(const float view[16]) {
    memcpy(g_view, view, sizeof(g_view));
    g_haveView = true;
}

bool ReadVobWind(const void* vob, uint32_t* mode, float* strength) {
    if (!vob || !mode || !strength) return false;
    __try {
        *mode = *(const uint32_t*)((const uint8_t*)vob + 0xD4);
        *strength = *(const float*)((const uint8_t*)vob + 0xD8);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// zCVob::trafoObjToWorld (+0x3C, column-vector) as a row-vector matrix; false when unreadable or not affine.
static bool VobObjToWorld(const void* vob, float out[16]) {
    float m[16];
    __try { memcpy(m, (const uint8_t*)vob + 0x3C, 64); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (m[12] != 0 || m[13] != 0 || m[14] != 0 || m[15] != 1) return false;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[4 * r + c] = m[4 * c + r];
    return true;
}

static bool OwnsVisual(const void* vob, const void* visual) {
    if (!vob) return false;
    __try { return *(const void* const*)((const uint8_t*)vob + kVobVisualOffset) == visual; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

float DefaultVegetationWind(const char* visualName) {
    if (!visualName || !*visualName) return 0;
    char up[96];
    size_t n = 0;
    for (; visualName[n] && n + 1 < sizeof(up); ++n) up[n] = (char)toupper((unsigned char)visualName[n]);
    up[n] = 0;
    for (const char* still : {"STUMP", "TRUNK", "LOG", "ROOT", "DEAD", "STUMPF"})
        if (strstr(up, still)) return 0;
    for (char* p = up; (p = strstr(p, "STREET")) != nullptr; ) memset(p, '_', 6);   // not a tree
    for (const char* tree : {"TREE", "TANNE", "BAUM", "FICHTE", "BIRKE", "PALM"})
        if (strstr(up, tree)) return 0.05f;
    for (const char* low : {"BUSH", "FARN", "PLANT", "STRAUCH", "SHRUB", "GRASS"})
        if (strstr(up, low)) return 0.02f;
    return 0;
}

static float DefaultWindFor(const void* visual) {
    static uint32_t seq = 0;   // a new world may reuse a visual's address for another mesh
    if (MeshFeedWorldSeq() != seq) { g_defaultWind.clear(); seq = MeshFeedWorldSeq(); }
    auto it = g_defaultWind.find(visual);
    if (it != g_defaultWind.end()) return it->second;
    char name[96] = {};
    if (visual) ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name));   // zCObject::objectName
    return g_defaultWind[visual] = DefaultVegetationWind(name);
}

// Grass visuals seen in the current world: the clutter's meshes.
static struct { uint32_t seq = 0, n = 0, id[4] = {}; std::unordered_set<const void*> seen; } g_grass;
static void NoteGrass(const void* visual) {
    if (g_grass.seq != MeshFeedWorldSeq()) { g_grass.seq = MeshFeedWorldSeq(); g_grass.n = 0; g_grass.seen.clear(); memset(g_grass.id, 0, sizeof(g_grass.id)); }
    if (g_grass.n >= 4 || !g_grass.seen.insert(visual).second) return;
    char name[96] = {};
    ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name));
    for (char* p = name; *p; ++p) *p = (char)toupper((unsigned char)*p);
    if (strstr(name, "GRASS")) g_grass.id[g_grass.n++] = (uint32_t)(uintptr_t)visual;
}
void VobFrameClutterMeshes(uint32_t out[4]) {
    const bool now = g_grass.seq == MeshFeedWorldSeq();
    for (int i = 0; i < 4; ++i) out[i] = now ? g_grass.id[i] : 0;
}

bool IsTreeName(const char* visualName) {
    if (!visualName) return false;
    char up[96];
    size_t n = 0;
    for (; visualName[n] && n + 1 < sizeof(up); ++n) up[n] = (char)toupper((unsigned char)visualName[n]);
    up[n] = 0;
    for (const char* low : {"STUMP", "STAMM", "TRUNK", "LOG", "ROOT"}) if (strstr(up, low)) return false;
    for (char* p = up; (p = strstr(p, "STREET")) != nullptr; ) memset(p, '_', 6);
    for (const char* tree : {"TREE", "TANNE", "BAUM", "FICHTE", "BIRKE", "PALM"}) if (strstr(up, tree)) return true;
    return false;
}
float VobWind(const void* vob, const void* visual) {
    if (!g_vegetation) return 0;
    uint32_t mode = 0;
    float strength = 0;
    if (!ReadVobWind(vob, &mode, &strength) || mode == 0 || !(strength > 0 && strength < 100)) strength = DefaultWindFor(visual);
    return strength > 0 ? sqrtf(strength) * g_windScale : 0;   // ruling b: 0.001 -> 3 cm, 0.5 -> 71 cm at scale 1
}

void VobFrameNote(const VobDraw& d) {
    if (!g_enabled) return;
    const Key k = {d.vob, d.visual};
    if (d.blended && g_curKeys.count(k)) {   // solid part noted before: a fade covers the whole object
        if (d.transparency > 0 && !MeshFeedSurfaceBlends(d.visual, d.surface))
            for (Note& n : g_cur) if (n.d.vob == d.vob && n.d.visual == d.visual) n.d.transparency = d.transparency;
        return;
    }
    if (g_curKeys.count(k)) return;
    if (!d.worldPass) return;                   // an inventory / chest preview: not part of the world
    if (!OwnsVisual(d.vob, d.visual)) return;   // a held item: the stream keeps drawing it with its model
    // WORLD = identity: the engine bent the vertices itself (a wind vob, findings a). With [Vegetation] Source=engine
    // g2render draws the vob's own mesh at its object -> world and adds its own wind; else the stream keeps it.
    bool identity = true;
    for (int i = 0; i < 16 && identity; ++i) identity = fabsf(d.world[i] - ((i % 5) == 0 ? 1.0f : 0.0f)) < 1e-6f;
    Note n = {d, false, 0.0f};
    if (identity) {
        uint32_t mode = 0;
        float strength = 0;
        if (!g_vegetation || !VobObjToWorld(d.vob, n.d.world)) return;
        n.objToWorld = true;
        if (ReadVobWind(d.vob, &mode, &strength) && mode != 0 && strength > 0 && strength < 100)
            n.wind = sqrtf(strength) * g_windScale;   // ruling b: 0.001 -> 3 cm, 0.5 -> 71 cm at scale 1
    }
    if (g_vegetation && n.wind == 0) {   // vegetation the level gave no wind: a gentle default
        const float s = DefaultWindFor(d.visual);
        if (s > 0) n.wind = sqrtf(s) * g_windScale;
    }
    if (!MeshFeedRequest(d.visual)) return;   // not in g2render yet (or unreadable): the stream keeps drawing it
    if (!d.blended || MeshFeedSurfaceBlends(d.visual, d.surface)) n.d.transparency = 0;   // glass: its part's own opacity
    NoteGrass(d.visual);
    if (LightDumpActive()) {   // snapshot: what g2render draws, by name, with the sway it gets
        char name[96] = {}, row[256];
        ReadZString((const uint8_t*)d.visual + 0x10, name, sizeof(name));
        snprintf(row, sizeof(row), "#g2vob,%p,%p,%s,wind %.3f,level wind %d,camera %.0f %.0f %.0f", d.vob, d.visual, name,
                 n.wind, identity ? 1 : 0, n.d.world[12], n.d.world[13], n.d.world[14]);
        LightDumpLine(row);
    }
    g_curKeys.insert(k);
    g_cur.push_back(n);
}

void VobFrameEndFrame() {
    g_ready.clear();
    float inv[16];
    if (g_haveView && Invert(g_view, inv)) {
        g_ready.reserve(g_cur.size());
        for (const Note& n : g_cur) {
            const VobDraw& d = n.d;
            VobInstance in = {};
            in.meshId = (uint32_t)(uintptr_t)d.visual;
            in.ambient = d.ambient;
            in.wind = n.wind;
            in.key = (uint32_t)(uintptr_t)d.vob;
            in.transparency = d.transparency > 0 ? (d.transparency < 1 ? d.transparency : 1.0f) : 0.0f;
            if (n.objToWorld) memcpy(in.world, d.world, sizeof(in.world));
            else Mul(d.world, inv, in.world);   // object -> camera -> world
            in.numLights = d.numLights < kG2MaxVobLights ? d.numLights : kG2MaxVobLights;
            for (uint32_t i = 0; i < in.numLights; ++i) {
                in.lights[i] = d.lights[i];
                Xform(d.lights[i].pos, 1, inv, in.lights[i].pos);
                Xform(d.lights[i].dir, 0, inv, in.lights[i].dir);
            }
            g_ready.push_back({{d.vob, d.visual}, in});
        }
    }
    g_cur.clear();
    g_curKeys.clear();
    g_haveView = false;
}

uint32_t VobFrameCommit(VobInstance* slot, uint32_t cap) {
    g_covered.clear();
    uint32_t n = 0;
    for (auto& r : g_ready) {
        if (!MeshFeedRequest(r.first.visual)) continue;   // its world is gone: not drawn, not covered
        if (n == cap) {
            LOG_ONCE("vobs: more than %u objects in one frame - the stream draws the objects in such frames", cap);
            g_covered.clear();
            g_ready.clear();
            return UINT32_MAX;
        }
        slot[n++] = r.second;
        g_covered.insert(r.first);
    }
    g_ready.clear();
    return n;
}

void VobFrameUncover() { g_covered.clear(); }

bool VobFrameCovered(const void* vob, const void* visual, uint32_t texId) {
    return g_covered.count({vob, visual}) && MeshFeedCovers(visual, texId);
}

bool VobFrameCoveredVob(const void* vob, const void* visual) { return g_covered.count({vob, visual}) != 0; }

bool VobFrameCoveredSurface(const void* vob, const void* visual, const void* surface) {
    return g_covered.count({vob, visual}) && MeshFeedCoversSurface(visual, surface);
}


