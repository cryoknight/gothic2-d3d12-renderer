// Phase 3: the ray-traced light: from the G-buffer and the scene of rt_scene.h to the lit picture.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"

namespace g2r {
struct RtFrame {
    const FramePacket* p;
    D3D12_GPU_VIRTUAL_ADDRESS lightGrid;        // lights.h
    D3D12_VIEWPORT viewport;
    float jitterNdc[2], fogColor[4], roomFog;
    D3D12_CPU_DESCRIPTOR_HANDLE scene;          // render target
    uint32_t slot;                              // which of the frames on their way
};
// The pictures it reads, of w x h pixels; false: no ray-traced light.
bool RtLightTargets(uint32_t w, uint32_t h, ID3D12Resource* depth, ID3D12Resource* normal, ID3D12Resource* albedo);
void RtLightReset();                            // the graphics card is idle
void RtLightNewLevel();                         // nothing of the old place in the new one
// Between RtBuild and the sky. depth, normal and albedo are readable from every shader; leaves other bindings set.
bool RtLightDraw(ID3D12GraphicsCommandList* cl, const RtFrame& f);
ID3D12Resource* RtDirectLight();                // RGBA16F, PIXEL | NON_PIXEL_SHADER_RESOURCE between frames
// The colours of sun, moon and sky light (linear) for an hour and weather.
struct SkyLight { float sun[3], moon[3], sky[3], glow[3]; };
SkyLight SkyLightAt(const SkyState& s);
}  // namespace g2r
