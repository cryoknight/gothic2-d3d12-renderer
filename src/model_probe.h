// Phase 1D probe ([Debug] ModelProbe): how a skeletal model (zCModel) looks in memory at Render time. Read-only.
#pragma once
#include <stdint.h>

struct ModelHeaderInfo {
    const void* homeVob;
    uint32_t nodeCount, softSkinCount, attachedCount;
    float fatness, scale;
    uintptr_t nodes, softSkins;   // zCModelNodeInst** / zCMeshSoftSkin** arrays
};
// Fault-safe read of a zCModel (reference offsets, verified by the probe). False for null or unreadable memory.
bool ReadModelHeader(const void* model, ModelHeaderInfo* out);
// Hooks zCModel::Render (vtable slot 4) after checking the vtable's RTTI name; diagnostics: log and dump models.
bool ModelProbeInstall(bool diagnostics);
