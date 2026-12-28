// Phase 3: bounced light: three nested grids of probes around the camera (rt_probes.hlsli).
#pragma once
#include "rt_light.h"

namespace g2r {
struct RtConstants {                    // rt_light.hlsli
    float cam[3]; uint32_t frame;
    float dirX[3], alphaRef, dirY[3], skyOn, dir0[3], roomFog, viewport[4], jitterNdc[2], depthToZ[2];
    float sunDir[3], discSize, sunCol[3], shineOn, moonDir[3], historyOn, moonCol[3], passStep, ambient[3], picks, fogColor[4], fogRange[2];
    uint32_t size[2];
    float skyCol[3], mirrors, skyGlow[3], gather;   // gather: rays per pixel for bounced light; 0: the probes alone
    int32_t probeNow[3][4];             // first cell of each grid; w: it holds light
    int32_t probeOld[4], probeNext[4];  // where the grid being updated was, and goes
    float probeStep[3]; uint32_t probeLevel;
    float probeTurn[4];
    float prevViewZ[4];                 // place -> how far it was from the camera a frame ago (rt_denoise.hlsl)
    float bounces, shineRays, seep, pad6;  // how often such a ray goes on by itself; rays per pixel of polished metal
    float airBack[16], airMap[3], airTime, airHaze, airMist, airWater, airGold;   // air.h
};
static_assert(sizeof(RtConstants) == 30 * 16, "rt_light.hlsli packs it so");
bool ProbesTargets();                   // the grids and their views in pass table 0
void ProbesShare(uint32_t table);       // the same views in another pass table
void ProbesReset();
void ProbesNewLevel();
// Brings this frame's share of the grids up to date and leaves where they are in c. Root signature and scene are bound.
// constants: puts them where shaders read them and binds them.
using PutConstants = void (*)(ID3D12GraphicsCommandList* cl, const RtConstants& c);
void ProbesUpdate(ID3D12GraphicsCommandList* cl, RtConstants* c, PutConstants constants, uint32_t quality);   // RayQuality
}  // namespace g2r
