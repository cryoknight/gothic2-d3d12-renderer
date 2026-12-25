// Phase 4D: which edges of a mesh are bent so that round things look round. Each edge becomes a curve with two control
// points; both triangles at an edge get the same curve, so nothing opens. Sharp edges stay sharp, but a sharp rim that goes
// round (a barrel's lid) is bent along itself. The graphics card divides the triangles (shape.hlsli); rays meet the original.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
struct ShapeTri { float c[6][3]; };   // edges 0-1, 1-2, 2-0: how far the points at 1/3 and 2/3 move (object space, cm)
// Empty: nothing on it is round. Triangles in the order of the indices; `flat`: per triangle, left as it is (leaves, glass).
std::vector<ShapeTri> RoundShape(const MeshVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat);
// In a triangle's own frame, so that it can be drawn turned, scaled and moved: along its first edge, across it, along its normal,
// all in lengths of the first edge. most: the farthest a point moves, cm.
void ToFrame(std::vector<ShapeTri>& s, const MeshVertex* v, const uint32_t* ix, float* most);
// For what moves its points every frame (characters, heads): bits 0-2: that edge may be bent by the normals at its ends.
std::vector<uint32_t> SoftEdges(const SkinVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat);
// The same for a body, and its hard rims (a hem, a boot's top): bent along themselves, by what is given here. In the space of a
// bone that the rim's points share, so that both triangles at an edge get the same in every pose.
struct SkinTri { uint32_t soft; int16_t c[6][4]; };   // as ShapeTri, 1/256 cm; [3]: the bone
std::vector<SkinTri> RoundSkin(const SkinVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat);
std::vector<uint32_t> SoftEdges(const MeshVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<bool>& flat);
}  // namespace g2r
