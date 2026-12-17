// Phase 1D: skinned (zCMeshSoftSkin) and morph (zCMorphMesh) meshes as records for g2render's mesh ring.
// Formats: docs/logs/phase1d-model-findings.md (rulings b, c, e).
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

// Wedges become SkinVertex (weights of the wedge's position, its normal and uv), triangles indices, one MeshSub per
// drawn submesh (blended submeshes stay on the stream). More than 4 weights: the 4 largest kept, renormalised
// (logged once per mesh). False when the mesh or its weight stream is unreadable or nothing is drawn.
bool BuildSkinMesh(const void* softSkin, std::vector<SkinVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs);
