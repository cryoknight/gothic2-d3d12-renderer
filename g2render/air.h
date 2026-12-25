// The air: thin haze and mist in front of the camera, lit by sun, moon, lamps and the light around, with their shadows by
// rays (air.hlsl). Only with ray-traced light. Kept in a grid that follows the view: kAirW x kAirH columns, kAirD deep.
#pragma once
#include "rt_probes.h"
#include <vector>

namespace g2r {
constexpr uint32_t kAirW = 160, kAirH = 90, kAirD = 64;
constexpr uint32_t kAirTable = 8;       // pass tables 8 and 9
struct AirGround {                      // the level's open ground from above: height, and how far it lies below the land around it (cm)
    uint32_t w = 0, h = 0;
    float at[2] = {}, cell = 1;         // x and z of the first cell's corner; cm
    std::vector<float> data;            // w * h pairs
    std::vector<uint8_t> nature;        // w * h: 1 where the highest surface is ground or rock, 0: a roof, paving
};
// Per triangle of idx. ground: whether it counts (no leaves); nature: not built by people (null: nothing is)
AirGround AirGroundOf(const WorldVertex* v, const uint32_t* idx, uint32_t ni, const std::vector<bool>& ground, const std::vector<bool>* nature = nullptr);
bool AirUnderWater(const SkyState& s);   // as SkyLightAt knows it

struct AirFrame {
    const FramePacket* p;
    float prevViewProj[16];             // of the frame before, without jitter
    double time;
    bool follows, water;                // water: the second depth holds something
};
bool AirTargets(ID3D12Resource* depth, ID3D12Resource* waterZ);   // false: no air
void AirReset();                        // the graphics card is idle, both
void AirNewLevel(AirGround&& ground);
void AirForget();                       // the next frame follows no other
// The game's fog colour, as bright, in the brown and gold of its land: haze and mist are of one colour
uint32_t AirWarm(uint32_t color, float air, float rain);   // rain is grey
// First in RtLightDraw: the ground map in the pass tables, and where it lies in c.
void AirGroundBind(ID3D12GraphicsCommandList* cl, RtConstants* c);
// Inside RtLightDraw, everything of it bound: lights the grid. False: none in this frame.
bool AirLight(ID3D12GraphicsCommandList* cl, RtConstants* c, const AirFrame& f, PutConstants constants);
// Over all that is solid or water, and the sky: scene is the render target; both depths readable from pixel shaders.
void AirDraw(ID3D12GraphicsCommandList* cl, D3D12_GPU_VIRTUAL_ADDRESS constants, D3D12_CPU_DESCRIPTOR_HANDLE scene);
}  // namespace g2r
