#include "effect_frame.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unordered_set>
#include <vector>
#include "texture_feed.h"
#include "world_light.h"

namespace {
bool g_on = false;
std::vector<EffectDraw> g_draws[2];      // [g_now] this frame's, the other the last one's
std::vector<EffectVertex> g_verts[2];
int g_now = 0;
bool g_committed = false;                // this frame's packet took the last frame's effects
std::unordered_set<uint32_t> g_ready;    // textures g2render had at this frame's commit
struct Shown { float at[3]; uint32_t blend; };
std::vector<Shown> g_shown;              // what this frame's packet carried and no draw of the game's has been matched with yet

enum : uint32_t { kZero = 1, kOne = 2, kDestAlpha = 7, kInvDestAlpha = 8, kInvDestColor = 10 };   // D3DBLEND
enum : uint32_t { kDisable = 1, kArg1 = 2, kArg2 = 3, kModulate = 4 };                             // D3DTOP
enum : uint32_t { kDiffuse = 0, kCurrent = 1, kTexture = 2, kFactor = 3 };                         // D3DTA
constexpr uint32_t kProjected = 0x144, kLevel = 0x142, kCmpAlways = 8, kCullCw = 2, kCullCcw = 3;

struct Sources { bool texture, diffuse, factor; };
bool Decode(const EffectInput& in, int i, Sources* s) {
    const uint32_t op = in.op[i];
    if (op != kArg1 && op != kArg2 && op != kModulate) return false;
    *s = {};
    for (int k = 0; k < 2; ++k) {
        if ((k == 0 && op == kArg2) || (k == 1 && op == kArg1)) continue;
        const uint32_t a = k ? in.arg2[i] : in.arg1[i];
        if (a == kDiffuse || a == kCurrent) s->diffuse = true;
        else if (a == kTexture) s->texture = in.texId != 0;   // an empty stage reads white
        else if (a == kFactor) s->factor = true;
        else return false;
    }
    return true;
}
bool Blendable(uint32_t b) { return b >= kZero && b <= kInvDestColor && b != kDestAlpha && b != kInvDestAlpha; }

bool Wanted(const EffectInput& in) {
    return (in.fvf == kProjected || in.fvf == kLevel) && in.verts && in.count && in.blend && in.zEnable && !in.zWrite && in.zFunc != kCmpAlways &&
           !in.alphaTest && in.nextOp <= kDisable && Blendable(in.srcBlend) && Blendable(in.dstBlend) &&
           !(in.srcBlend == kOne && in.dstBlend == kZero);
}

// colour channels (mask 0x00FFFFFF) from one set of sources, alpha from the other
uint32_t Colour(const Sources& rgb, const Sources& a, uint32_t diffuse, uint32_t factor) {
    uint32_t out = 0;
    for (int i = 0; i < 4; ++i) {
        const Sources& s = i == 3 ? a : rgb;
        uint32_t c = 255;
        if (s.diffuse) c = (diffuse >> (8 * i)) & 255;
        if (s.factor) c = (c * ((factor >> (8 * i)) & 255) + 127) / 255;
        out |= c << (8 * i);
    }
    return out;
}

void ToWorld(const float view[16], const float v[3], float w[3]) {   // view = rotation and translation
    const float d[3] = {v[0] - view[12], v[1] - view[13], v[2] - view[14]};
    for (int i = 0; i < 3; ++i) w[i] = d[0] * view[i * 4] + d[1] * view[i * 4 + 1] + d[2] * view[i * 4 + 2];
}
Shown Mark(const EffectDraw& d, const EffectVertex* v) {
    Shown s = {{}, d.srcBlend << 8 | d.dstBlend};
    for (uint32_t i = 0; i < d.count; ++i) for (int k = 0; k < 3; ++k) s.at[k] += v[i].pos[k] / d.count;
    return s;
}
float Dist(const float a[3], const float b[3]) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}
}  // namespace

void EffectFrameEnable(bool on) { g_on = on; if (!on) EffectFrameReset(); }
bool EffectFrameEnabled() { return g_on; }
void EffectFrameReset() {
    for (int i = 0; i < 2; ++i) { g_draws[i].clear(); g_verts[i].clear(); }
    g_committed = false;
    g_ready.clear();
    g_shown.clear();
}
void EffectFrameBegin() {
    g_now ^= 1;
    g_draws[g_now].clear();
    g_verts[g_now].clear();
    g_committed = false;
    g_shown.clear();
}

static bool (*g_isDoorway)(const float (*pos)[3], int n) = nullptr;
void EffectFrameSetDoorways(bool (*isDoorway)(const float (*pos)[3], int n)) { g_isDoorway = isDoorway; }
bool EffectFrameNote(const EffectInput& in, const EffectCamera& c) {
    Sources rgb, alpha;
    if (!g_on || !Wanted(in) || !Decode(in, 0, &rgb) || !Decode(in, 1, &alpha)) return false;
    if (fabsf(c.proj[0]) < 1e-6f || fabsf(c.proj[5]) < 1e-6f || c.viewport[2] <= 0 || c.viewport[3] <= 0) return false;
    const uint32_t texId = rgb.texture || alpha.texture ? in.texId : 0;
    if (texId) TextureFeedTrack(texId);
    std::vector<EffectVertex>& out = g_verts[g_now];
    std::vector<EffectDraw>& draws = g_draws[g_now];
    const uint32_t corners = (in.index ? in.indexCount : in.count) / 3 * 3;
    if (draws.size() >= kG2MaxEffectDraws || out.size() + corners > kG2MaxEffectVerts) return false;

    const bool projected = in.fvf == kProjected;
    const size_t stride = projected ? 28 : 24;
    // level polygons are drawn with the camera's own matrix: their corners are the world's, to the last bit
    bool level = !projected;
    for (int i = 0; i < 16 && level; ++i) level = fabsf(in.worldView[i] - c.view[i]) <= (i >= 12 ? 0.05f : 1e-5f);
    EffectDraw d = {texId, (uint32_t)out.size(), 0, in.srcBlend, in.dstBlend,
                    (uint32_t)((rgb.texture ? EFFECT_TEX_COLOR : 0) | (alpha.texture ? EFFECT_TEX_ALPHA : 0) | (in.fog ? EFFECT_FOG : 0) | (level ? EFFECT_LEVEL : 0))};
    bool panels = false;
    const bool mark = in.dstBlend == kZero || in.srcBlend == kZero;   // darkens what is there: a shadow or stain
    for (uint32_t t = 0; t < corners; t += 3) {
        EffectVertex o[3];
        float view[3][3], rhw[3] = {};
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) {
            const uint32_t i = in.index ? in.index[t + k] : t + k;
            if (i >= in.count) { ok = false; break; }
            float f[7];
            memcpy(f, in.verts + i * stride, stride);
            uint32_t diffuse;
            memcpy(&diffuse, &f[projected ? 4 : 3], 4);
            const float* uv = &f[projected ? 5 : 4];
            if (projected) {
                rhw[k] = f[3];
                if (!(f[3] > 1e-7f && f[3] < 10)) { ok = false; break; }
                const float z = 1 / f[3];
                view[k][0] = (((f[0] - c.viewport[0]) / c.viewport[2] * 2 - 1) - c.proj[8]) * z / c.proj[0];
                view[k][1] = ((1 - (f[1] - c.viewport[1]) / c.viewport[3] * 2) - c.proj[9]) * z / c.proj[5];
                view[k][2] = z;
            } else {
                for (int j = 0; j < 3; ++j)
                    view[k][j] = f[0] * in.worldView[j] + f[1] * in.worldView[4 + j] + f[2] * in.worldView[8 + j] + in.worldView[12 + j];
            }
            if (level) memcpy(o[k].pos, f, 12);
            else ToWorld(c.view, view[k], o[k].pos);
            o[k].color = Colour(rgb, alpha, diffuse, in.factor);
            o[k].uv[0] = uv[0]; o[k].uv[1] = uv[1];
            if (const float* m = in.texMatrix) {   // D3D7: (u, v, 1) row vector, the translation in the third row
                o[k].uv[0] = uv[0] * m[0] + uv[1] * m[4] + m[8];
                o[k].uv[1] = uv[0] * m[1] + uv[1] * m[5] + m[9];
            }
        }
        if (!ok) continue;
        if (!projected && (in.cull == kCullCw || in.cull == kCullCcw)) {
            float a[3], b[3];
            for (int j = 0; j < 3; ++j) { a[j] = view[1][j] - view[0][j]; b[j] = view[2][j] - view[0][j]; }
            const float side = (a[1] * b[2] - a[2] * b[1]) * view[0][0] + (a[2] * b[0] - a[0] * b[2]) * view[0][1] + (a[0] * b[1] - a[1] * b[0]) * view[0][2];
            if (in.cull == kCullCw ? side < 0 : side > 0) continue;   // side < 0: clockwise on the screen
        }
        if (!texId && g_isDoorway) {
            const float at[3][3] = {{o[0].pos[0], o[0].pos[1], o[0].pos[2]}, {o[1].pos[0], o[1].pos[1], o[1].pos[2]}, {o[2].pos[0], o[2].pos[1], o[2].pos[2]}};
            if (g_isDoorway(at, 3)) { panels = true; continue; }
        }
        // a particle faces the camera, all corners equally far; marks on surfaces lean and must stay sharp
        float soft = 0;
        if (projected && !mark && fabsf(rhw[1] - rhw[0]) <= 1e-4f * rhw[0] && fabsf(rhw[2] - rhw[0]) <= 1e-4f * rhw[0]) {
            const float e = fmaxf(Dist(o[0].pos, o[1].pos), fmaxf(Dist(o[1].pos, o[2].pos), Dist(o[2].pos, o[0].pos)));
            soft = fminf(fmaxf(e * 0.15f, 4.0f), 60.0f);
        }
        if (projected && in.dstBlend == kOne && !mark && soft == 0) d.flags |= EFFECT_STRIP;
        for (EffectVertex& v : o) { v.soft = soft; out.push_back(v); }
        d.count += 3;
    }
    if (d.count) draws.push_back(d);
    else if (panels) return true;
    if (!g_committed) return false;
    const bool ready = !texId || g_ready.count(texId);
    if (d.count) {   // an animated flame whose next picture is not here yet: the packet still shows the last one, two would be too bright
        const Shown s = Mark(d, out.data() + d.first);
        for (size_t i = 0; i < g_shown.size(); ++i)
            if (g_shown[i].blend == s.blend && Dist(g_shown[i].at, s.at) < 100) {
                g_shown[i] = g_shown.back();
                g_shown.pop_back();
                return true;
            }
    }
    return ready;
}

uint32_t EffectFrameCommit(uint8_t* slot, uint32_t* vertices) {
    *vertices = 0;
    if (!g_on || !slot) return 0;
    const std::vector<EffectDraw>& draws = g_draws[g_now ^ 1];
    const std::vector<EffectVertex>& verts = g_verts[g_now ^ 1];
    EffectDraw* d = (EffectDraw*)slot;
    EffectVertex* v = (EffectVertex*)(slot + kG2MaxEffectDraws * sizeof(EffectDraw));
    uint32_t n = 0, at = 0;
    for (const EffectDraw& e : draws) {
        if (e.texId && !TextureFeedSent(e.texId)) continue;
        d[n] = e;
        d[n++].first = at;
        memcpy(v + at, verts.data() + e.first, e.count * sizeof(EffectVertex));
        g_shown.push_back(Mark(e, verts.data() + e.first));
        at += e.count;
    }
    // what was sent by now, not only what the last frame showed: an animated flame changes its texture every few frames
    TextureFeedSentSurfaces(&g_ready);
    g_committed = true;
    *vertices = at;
    return n;
}

void EffectFrameDump() {   // the last frame's: this frame's are drawn after the dump is closed
    for (const EffectDraw& d : g_draws[g_now ^ 1]) {
        const EffectVertex& v = g_verts[g_now ^ 1][d.first];
        char row[160];
        snprintf(row, sizeof(row), "#effect,%X,%u/%u,%u corners,at %.0f %.0f %.0f,color %08X,soft %.0f", d.texId, d.srcBlend, d.dstBlend, d.count,
                 v.pos[0], v.pos[1], v.pos[2], v.color, v.soft);
        LightDumpLine(row);
    }
}
