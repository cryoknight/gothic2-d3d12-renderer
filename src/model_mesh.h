// Phase 1D: skinned (zCMeshSoftSkin) and morph (zCMorphMesh) meshes as records for g2render's mesh ring.
// Formats: docs/logs/phase1d-model-findings.md (rulings b, c, e).
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

// Wedges become SkinVertex (weights of the wedge's position, its normal and uv), triangles indices, one MeshSub per
// drawn submesh (blended submeshes stay on the stream). More than 4 weights: the 4 largest kept, renormalised
// (logged once per mesh). False when the mesh or its weight stream is unreadable or nothing is drawn.
// The meshes of one zCModel in g2render's mesh ring. Ids are the engine's mesh pointers; 0 = not sent (yet).
struct ModelMeshSet {
    uint32_t skin[16];                                  // soft skins (MESH_SKINNED)
    uint32_t skinCount;
    struct { uint32_t meshId; uint16_t node; } rigid[24];   // ProgMesh visuals on nodes, drawn with that node's matrix
    uint32_t rigidCount;
    uint32_t morph;                                     // the head's current ProgMesh (MESH_MORPH_BASE); 0 = none
    uint16_t morphNode;
    const void* morphMesh;                              // the head's zCMorphMesh (texAniState at +0x40)
    uint32_t extraMorph[3];                             // Phase 1E: other zCMorphMeshes' current ProgMeshes (kG2MaxModelExtraMorphs)
    uint16_t extraMorphNode[3];
    const void* extraMorphMesh[3];
    uint32_t extraMorphCount;
    uint32_t texRemap[8][2];                            // {prototype texture, texture shown}: kG2MaxModelTexRemap
    uint32_t texRemapCount;
};
// Fills out with the model's meshes, queueing any not sent yet (and again after MeshFeedReset or when the engine
// swapped one, e.g. new armour). True when every mesh of the model is in the ring, for the current world.
bool ModelFeedEnsure(const void* model, uint32_t worldSeq, ModelMeshSet* out);

// Fills set->texRemap with {base, shown} for each distinct nonzero base texture the resolver maps to another one
// (at most kG2MaxModelTexRemap); returns the count.
uint32_t ModelTextureSwaps(const std::vector<uint32_t>& bases, uint32_t (*resolve)(uint32_t), ModelMeshSet* set);
// The head (zCMorphMesh): its current ProgMesh at +0x38 (findings c) as a MESH_MORPH_BASE mesh. False when the
// object is not a zCMorphMesh (RTTI) or its mesh is unreadable.
const void* MorphProgMesh(const void* morphMesh);
bool BuildMorphBase(const void* morphMesh, std::vector<MeshVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs);
// The prototype textures of the model's sent soft skins and head, for ModelTextureSwaps.
void ModelSwapBases(const ModelMeshSet& set, std::vector<uint32_t>* bases);
bool BuildSkinMesh(const void* softSkin, std::vector<SkinVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs);
