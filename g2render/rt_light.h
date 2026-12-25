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
    float viewZ[4];                             // place -> distance along the view
    bool follows;                               // the frame before showed the same place
    float prevViewProj[16];                     // of the frame before, without jitter
    double time;
    bool water;                                 // the depth with the water in it will be there for the air (air.h)
};
// The pictures it reads, of w x h pixels; false: no ray-traced light.
bool RtLightTargets(uint32_t w, uint32_t h, ID3D12Resource* depth, ID3D12Resource* normal, ID3D12Resource* albedo, ID3D12Resource* motion, ID3D12Resource* bump, ID3D12Resource* waterZ);   // motion: motion.h, of solid things
void RtLightReset();                            // the graphics card is idle
void RtLightNewLevel();                         // nothing of the old place in the new one
void RtLightSkipped();                          // a frame without it: the next one follows no other
// Between RtBuild and the sky. depth, normal, albedo and motion are readable from every shader; leaves other bindings set.
bool RtLightDraw(ID3D12GraphicsCommandList* cl, const RtFrame& f);
// The air over what is drawn so far, water too: rgb over scene; the depths readable from pixel shaders. Changes heap, root signature and target. False: no air.
bool RtAirDraw(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE scene);
// For what is drawn after it: binds rt_draw.hlsli's parameters from "first" on. False: no ray-traced light in this frame.
bool RtLit();
void RtBindDraw(ID3D12GraphicsCommandList* cl, uint32_t first);
void RtLightOver();                             // the frame is drawn
ID3D12Resource* RtDirectLight();                // RGBA16F, PIXEL | NON_PIXEL_SHADER_RESOURCE between frames
ID3D12Resource* RtSmoothLight();                // the same as the picture uses it
// The colours of sun, moon and sky light (linear) for an hour and weather.
struct SkyLight { float sun[3], moon[3], sky[3], glow[3]; };
SkyLight SkyLightAt(const SkyState& s);
}  // namespace g2r
