// The natural ground of a level rounded off: which edges between its triangles are bent, and how far. As shape.h, but the player walks on it
// and the game's own ground stays as it was: near the camera level ground moves a few cm at most (land.hlsl), farther off and on cliffs more.
// Plain geometry, no graphics card.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
constexpr float kLandWalked = 1, kLandFar = 20, kLandSteep = 35;   // cm: the farthest the ground moves where one can walk, there far off, and on cliffs; what lies flat on it (a bow, bones) must stay in sight
constexpr float kLandSunk = 12;                      // and inwards: rays meet the original, and start only so far out (gbuffer.hlsli)
struct LandTri {
    float c[6][3];                                   // edges 0-1, 1-2, 2-0: how far the points at 1/3 and 2/3 move (world, cm), far off
    float near_[3];                                  // per edge: the most that is left of them near the camera
    uint32_t nrm[3];                                 // per corner: the ground's direction, 10 bits an axis; 0: the game's own
};
static_assert(sizeof(LandTri) == 96, "land.hlsl");
// One entry per triangle of idx. land: per triangle, whether it is natural ground. An edge is bent only where
// exactly two such triangles meet, at less than a right angle: houses, stairs, borders and anything split along the edge stay as they are.
std::vector<LandTri> LandShape(const WorldVertex* v, uint32_t nv, const uint32_t* idx, uint32_t ni, const std::vector<bool>& land, uint32_t* bent);
// The ground in cells, so that only what is in view and near enough is divided
constexpr float kLandRounded = 15000;                // cm: beyond it the ground is as the game's (fading before: land.hlsl)
struct LandCell { uint32_t firstIndex, firstTri, bent, plain; float at[3], radius; };   // bent triangles first, then those that stay as they are
struct LandCells { std::vector<uint32_t> idx; std::vector<LandTri> tris; std::vector<LandCell> cells; };
void LandSplit(const WorldVertex* v, const uint32_t* idx, uint32_t first, uint32_t count, const std::vector<LandTri>& all, float size, LandCells* out);   // appends
bool LandSeen(const LandCell& c, const float viewProj[16]);
}  // namespace g2r
