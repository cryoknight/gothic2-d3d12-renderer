// Phase 1E grass clutter: grass scattered on the world's ground triangles around the camera (visual only). The points
// depend only on the world and the density, never on the camera, so grass stays where it is while the player moves.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

namespace g2r {
constexpr uint32_t kClutterMax = 60000;       // instances drawn at once
constexpr float kClutterHeight = 38.0f;       // cm: a prototype mesh is scaled to this height, then by instance.scale
constexpr float kClutterFade = 0.8f;          // grass shrinks to nothing between this part of the radius and its end

struct ClutterInstance {                      // world.hlsl VSClutter
    float pos[3];                             // world space, on the ground
    float yaw;                                // radians
    float scale;                              // 0.8 - 1.2
    uint32_t color;                           // the ground's static light there (D3DCOLOR)
    uint32_t proto;                           // which prototype mesh
    uint32_t pad;
};
static_assert(sizeof(ClutterInstance) == 32, "clutter instance layout");

// Indexes the triangles grass grows on (materials with clutter = 1, no lightmap, normal.y >= 0.7) of world worldSeq;
// replaces the previous world's.
void ClutterBuild(const WorldVertex* v, uint32_t vtxCount, const uint32_t* idx, uint32_t idxCount, const WorldGroup* groups,
                  uint32_t groupCount, const WorldMaterial* mats, uint32_t worldSeq);
uint32_t ClutterWorld();                      // the world ClutterBuild indexed, 0 = none
uint32_t ClutterTriangles();
// The grass within radius (cm, horizontal) of camPos at density per square metre; at most cap. Sorted by proto;
// protoStart[0..protoCount] are the prototypes' ranges in out (protoCount 1..4).
uint32_t ClutterGather(const float camPos[3], float radius, float density, uint32_t protoCount, ClutterInstance* out,
                       uint32_t cap, uint32_t protoStart[5]);
}  // namespace g2r
