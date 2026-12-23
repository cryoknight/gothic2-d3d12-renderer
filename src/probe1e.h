// Phase 1E Task 1: read-only logging of wind-swayed draws, previews, model draws the game keeps and heads.
// [Debug] Probe1E=1. Each kind logs once per distinct name, at most kProbe1ELines lines in all.
#pragma once
#include <stdint.h>

void Probe1EEnable(bool on);
bool Probe1EEnabled();
// A static-mesh visual's draw (fvf, the draw's vertices, WORLD, whether inside the published world's BSP, viewport
// x y w h, PROJECTION).
void Probe1EStaticDraw(const void* vob, const void* visual, uint32_t fvf, const void* verts, uint32_t nv,
                       const float world[16], bool worldPass, const float viewport[4], const float proj[16]);
// A model draw the game still draws (not dropped): which textures (heads, hair) stay with the game.
void Probe1EModelKept(const void* model, const char* modelName, const void* surface, uint32_t fvf, uint32_t nv,
                      bool identityWorld);

// What the game still draws in 3D, by kind ([Debug] Probe1E=1): each distinct signature logs once with the engine
// functions that issued it, and CensusReport (every 3600 frames) logs the counts, most frequent first, and resets them.
struct CensusDraw {
    const char* kind;                  // "model", "object", "world", "other"
    const char* name;                  // model or visual name, "" when none
    uint32_t fvf, prim, nv;
    uint32_t srcBlend, dstBlend;       // 0, 0: no blending
    uint32_t zwrite, phase;            // DrawPhase
    uint32_t texW, texH;               // bound texture's size (0: untextured)
    float alpha;                       // material diffuse alpha (a fading object: below 1)
};
// Phase 1H probe: an unlit, blended draw of the late pass, counted by its states; the first of each kind in full.
void Probe1EEffect(const char* key, const void* verts, uint32_t nv, const float world[16], const float view[16]);
void Probe1EEffectReport();
bool Probe1ECopy(void* dst, const void* src, size_t n);   // fault-safe
bool CensusNote(const CensusDraw& d);  // true: first time this signature is seen
uint32_t CensusCount(const CensusDraw& d);
void CensusReport();
