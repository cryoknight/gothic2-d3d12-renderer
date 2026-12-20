// Phase 1F probe ([Debug] WaterProbe): what the game's water materials hold and how the game knows the camera is under
// water. Read-only.
#pragma once
#include <stdint.h>

struct MaterialWaterInfo {
    uint32_t matGroup, alphaFunc, flags, waveMode;
    float waveSpeed, waveMaxAmp, waveGrid;
    float flow[2];        // texAniMapDelta (uv per ms), meaningful when flags & 0x4
    char texName[64];
};
// Fault-safe read of a zCMaterial (offsets in g2_addresses.h). False for null or unreadable memory.
bool ReadMaterialWaterInfo(const void* mat, MaterialWaterInfo* out);
// [Debug] WaterProbe: log one line per blended material at world extraction (with its polygon count and bounds).
void WaterProbeEnable(bool on);
bool WaterProbeEnabled();
void WaterProbeNoteMaterial(const void* mat, uint32_t polys, const float bmin[3], const float bmax[3]);
