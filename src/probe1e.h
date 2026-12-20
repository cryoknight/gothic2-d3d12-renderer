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
