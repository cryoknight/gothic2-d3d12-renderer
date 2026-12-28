#pragma once
// Phase 1F: the level's water (WaterBody of the world blob) and the spray where the sea meets the shore. See water.hlsl.
#include <d3d12.h>
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"
namespace g2r {
struct ShorePoint { float pos[3]; float dir[2]; float steep; float seed; };   // dir: from the land to the water; steep 0 beach .. 1 wall
struct SprayBurst { float pos[3]; float age; float dir[2]; float power; float seed; };   // as in water.hlsl
constexpr uint32_t kMaxBursts = 96;
constexpr float kShoreStep = 150, kSprayReach = 7000;   // cm

// Where the solid level cuts the surface of water that has waves, a point every kShoreStep.
void FindShore(const WaterVertex* wv, uint32_t wvCount, const uint32_t* wi, const WaterBody* bodies, uint32_t bodyCount,
               const WorldVertex* v, uint32_t vCount, const uint32_t* idx, uint32_t idxCount, std::vector<ShorePoint>* out);
// The bursts in the air at this time near the camera; each point throws one every 7 to 17 seconds.
uint32_t ShoreBursts(const std::vector<ShorePoint>& shore, const float cam[3], double time, SprayBurst* out, uint32_t max);

struct WaterFrame {
    ID3D12DescriptorHeap* heap;                // shader-visible: textures, and four views in a row at "views":
    D3D12_GPU_DESCRIPTOR_HANDLE views;         // the noise (WaterSetup), the sky's map, the picture's copy (WaterTargets), the depth
    ID3D12Resource* sceneRes;                  // the picture, RENDER_TARGET before and after
    D3D12_CPU_DESCRIPTOR_HANDLE scene, reactive, dsv;
    bool (*texture)(uint32_t id, D3D12_GPU_DESCRIPTOR_HANDLE* srv);
    const float *viewProj, *viewZ, *fogColor, *cam;   // [16], [4], [4], [3]
    D3D12_GPU_VIRTUAL_ADDRESS lightCB, pointLights;
    D3D12_VIEWPORT vp;
    float sprayLight[3];
    double time;
    uint32_t slot;                             // the frame's upload slot (0..2)
    bool under;                                // the camera is under water
};
bool WaterSetup(DXGI_FORMAT scene, D3D12_CPU_DESCRIPTOR_HANDLE noiseView);
bool WaterTargets(uint32_t w, uint32_t h, D3D12_CPU_DESCRIPTOR_HANDLE copyView);
bool WaterLoad(const uint8_t* region, size_t cap);   // the GPU must be idle. False: this world's water is unusable
D3D12_VERTEX_BUFFER_VIEW WaterVertices();
D3D12_INDEX_BUFFER_VIEW WaterIndices();
uint32_t WaterShorePoints();
bool WaterDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const WaterFrame& f);
float WaterAbove(const float cam[3]);           // the height of the surface over this place, 2 m up if there is none
// Seen from under water: the finished picture through it. After WaterDraw; surfaceZ: the depth with the water in it; hue: the water's, brightest 1.
void WaterUnder(ID3D12GraphicsCommandList* cl, const FramePacket& p, const WaterFrame& f, D3D12_GPU_DESCRIPTOR_HANDLE surfaceZ, const float hue[3]);
void WaterReset();
bool WaterHasFalls();                           // this level's, drawn by WaterDraw; the level's own solid sheets of them are not needed then
}  // namespace g2r
