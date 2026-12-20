// g2render models (Phase 1D): soft-skinned meshes skinned on the GPU, rigid node meshes and morph (head) meshes,
// lit like vobs (Classic). CPU twin of the skinning for tests.
#pragma once
#include "ipc/g2ipc.h"

namespace g2r {
struct Float3 { float x, y, z; };
// Body fatness pushes skinned vertices along their normal by fatness x this many units (ruling: Task 5, checked
// against fat NPCs in Task 8).
constexpr float kFatnessScale = 1.0f;
// Model-space position of a skinned vertex: sum weight[k] * nodes[node[k]] * local[k], then fatness along the
// skinned normal. nodes: engine 3x4 rows (translation in column 3).
Float3 SkinPosRef(const SkinVertex& v, const float (*nodes)[12], float fatness);
}  // namespace g2r
