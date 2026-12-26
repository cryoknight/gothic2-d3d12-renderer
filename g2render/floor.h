// The forest floor (visual only): fallen leaves, twigs, ferns, sprouts and tall grass, made here as real geometry, no pictures; and
// where fireflies are at night. As the grass (clutter.h) every plant has its place in the world and grows in by itself far away.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
enum FloorKind : uint32_t { FLOOR_LEAVES, FLOOR_FERN, FLOOR_SPROUT, FLOOR_BLADES, FLOOR_TWIGS, FLOOR_FLIES, FLOOR_KINDS };   // the flies have no mesh
constexpr uint32_t kFloorMax = 60000;
struct FloorInstance {                        // world.hlsl VSFloor, flies.hlsl
    float pos[3], yaw, scale;
    uint32_t nrm, color;                      // the ground's direction (10 bits an axis), its static light (D3DCOLOR)
    float rank;                               // 0..1: which are left when they thin out
};
static_assert(sizeof(FloorInstance) == 32, "world.hlsl, flies.hlsl");
struct FloorRule { float most, full, radius, wind; };   // per m2 in the thickest wood; cm: all of them up to, none from; sway at the tip in metres
const FloorRule& FloorRuleOf(uint32_t kind);

// The ground of a level: materials with clutter 1 (grass; wood where crowns of the level's trees hang above) or 2 (dark forest soil:
// always wood), not lightmapped, not steep. Replaces the previous world's.
void FloorBuild(const WorldVertex* v, uint32_t vtxCount, const uint32_t* idx, uint32_t idxCount, const WorldGroup* groups, uint32_t groupCount,
                const WorldMaterial* mats, uint32_t worldSeq);
uint32_t FloorWorld();                        // the world FloorBuild knows, 0 = none
uint32_t FloorTriangles();
float FloorWood(float x, float z);            // 0 open land .. 1 under crowns (without the dark soil)
// All within reach of cam, sorted by kind: start[k] .. start[k + 1]. amount: times the usual number. slack: how far (cm) the camera may move before the next gather.
uint32_t FloorGather(const float cam[3], float slack, float amount, FloorInstance* out, uint32_t cap, uint32_t start[FLOOR_KINDS + 1]);
uint32_t FloorVisible(const FloorInstance* in, const uint32_t start[FLOOR_KINDS + 1], const float view[16], const float proj[16], FloorInstance* out,
                      uint32_t outStart[FLOOR_KINDS + 1]);
// The plants themselves: cm, standing on 0. uv: x 0 at the ground (or a leaf's stem) .. 1 at the tip, y a number 0..1 per leaf
struct FloorMesh { std::vector<MeshVertex> v; std::vector<uint16_t> i; float height; };
FloorMesh FloorMeshOf(uint32_t kind);
}  // namespace g2r
