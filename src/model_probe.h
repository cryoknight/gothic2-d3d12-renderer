// Phase 1D probe ([Debug] ModelProbe): how a skeletal model (zCModel) looks in memory at Render time. Read-only.
#pragma once
#include <stdint.h>
#include <vector>

struct ModelHeaderInfo {
    const void* homeVob;
    uint32_t nodeCount, softSkinCount, attachedCount;
    float fatness, scale;
    uintptr_t nodes, softSkins;   // zCModelNodeInst** / zCMeshSoftSkin** arrays
};
// Fault-safe read of a zCModel (reference offsets, verified by the probe). False for null or unreadable memory.
bool ReadModelHeader(const void* model, ModelHeaderInfo* out);
// The engine draws this vob see-through (visual alpha on and below 1): its model stays on the stream.
bool VobFaded(const void* vob);
struct ModelFar;
// Everything of a model but its lights, without the game drawing it. False: not all of it is in g2render yet
bool ModelReadFar(const void* model, ModelFar* out);
// 4E9: an object whose own visual is a morph mesh (fish, flags, water plants) goes to g2render as a model of one still
// node that carries it; its key is the object, so two that share a visual stay apart. FreeMorphSet asks for its mesh:
// false until that is sent, while it fades, and for a visual the object does not own (a character's head).
bool FreeMorphSet(const void* vob, const void* morphMesh, uint32_t worldSeq, struct ModelMeshSet* set);
bool FreeMorphPose(const void* vob, float world[16], std::vector<float>* nodes);
void ModelProtoName(const void* model, char* name, size_t cap);   // the file it was made from; empty: unreadable
// Hooks zCModel::Render (vtable slot 4) after checking the vtable's RTTI name; diagnostics: log and dump models.
bool ModelProbeInstall(bool diagnostics);
