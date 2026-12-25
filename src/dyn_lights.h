// The level's moving light: every zCVobLight that is not baked into the static light (lamps, torches, fires, spells).
// The engine adds these to the level's vertices itself; g2render lights each pixel with them (Phase 1H), later by
// ray tracing (Phase 3). The vob hooks tell this list which lights exist; their values are read fresh every frame.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

void DynLightsWantStatic(bool on);   // ray-traced light: also the lights baked into the static light (Phase 3)
constexpr float kDynLightReach = 15000.0f;   // cm: farther lights are not sent; they fade out over the last third

void DynLightAdded(void* world, void* vob);     // game thread only, as the vob hooks
void DynLightRemoved(void* world, void* vob);
void DynLightWorldGone(void* world);
// The lights of the loaded level nearest to the camera, at most max. No light switches: strength goes smoothly to 0
// towards the reach, or towards the distance of the first one that had no room.
// Flames for the next commit: they give what the game's own warm lights within 2 m lack.
void DynLightsFlames(const WorldLight* flames, uint32_t count);
uint32_t DynLightsCommit(WorldLight* out, uint32_t max, const float cam[3]);
void DynLightsDump();   // snapshot: one "#light" row per light of the last packet
