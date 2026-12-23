// Phase 1E grass clutter: grass scattered on the world's ground triangles around the camera (visual only). The points
// depend only on the world and the density, never on the camera, so grass stays where it is while the player moves.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

namespace g2r {
constexpr uint32_t kClutterMax = 200000;      // instances gathered (and at most drawn) at once
constexpr float kClutterHeight = 38.0f;       // cm: a prototype mesh is scaled to this height, then by instance.scale
// Grass thins out with distance: a clump with rank r (0..1) stands where ClutterKeep(distance) > r, so every clump grows
// in by itself, far away and a few pixels high. Full density up to about 17 m. world.hlsl VSClutter mirrors this.
constexpr float kClutterFull = 2000.0f;       // cm
inline float ClutterKeep(float dist) { return dist <= 1.0f ? 1e6f : (kClutterFull / dist) * (kClutterFull / dist); }

struct ClutterInstance {                      // world.hlsl VSClutter
    float pos[3];                             // world space, on the ground
    float yaw;                                // radians
    float scale;                              // 0.44 - 1.8: 0.8 - 1.2 per clump, times 0.55 - 1.5 by patch of ground
    uint32_t color;                           // the ground's static light there (D3DCOLOR)
    uint32_t proto;                           // which prototype mesh
    float rank;                               // 0..1: which clumps stay when the grass thins out
};
static_assert(sizeof(ClutterInstance) == 32, "clutter instance layout");

// Indexes the triangles grass grows on (materials with clutter = 1, no lightmap, normal.y >= 0.7) of world worldSeq;
// replaces the previous world's.
void ClutterBuild(const WorldVertex* v, uint32_t vtxCount, const uint32_t* idx, uint32_t idxCount, const WorldGroup* groups,
                  uint32_t groupCount, const WorldMaterial* mats, uint32_t worldSeq);
uint32_t ClutterWorld();                      // the world ClutterBuild indexed, 0 = none
uint32_t ClutterTriangles();
// The grass within radius (cm, horizontal) of camPos at density per square metre; at most cap. Sorted by proto;
// protoStart[0..protoCount] are the prototypes' ranges in out (protoCount 1..4). slack: how far (cm) the camera may move
// before the next gather; clumps that would appear within that distance are included.
uint32_t ClutterGather(const float camPos[3], float radius, float slack, float density, uint32_t protoCount, ClutterInstance* out,
                       uint32_t cap, uint32_t protoStart[5]);
// The gathered grass that can be in view, copied to out in order (start/outStart as protoStart); returns the count.
uint32_t ClutterVisible(const ClutterInstance* in, const uint32_t start[5], const float view[16], const float proj[16],
                        ClutterInstance* out, uint32_t outStart[5]);
}  // namespace g2r
