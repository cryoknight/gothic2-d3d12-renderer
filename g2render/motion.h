// Phase 2: what moved where since the frame before, for the upscalers and frame generation. Solid objects write their own
// motion; one pass over the depth adds the camera's for everything else (sky, water, what nothing solid wrote).
#pragma once
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"
namespace g2r {
constexpr DXGI_FORMAT kMotionFormat = DXGI_FORMAT_R16G16_FLOAT;    // render pixels, previous minus current place, without jitter
constexpr DXGI_FORMAT kReactiveFormat = DXGI_FORMAT_R8_UNORM;      // 1: do not trust the frames before (particles, rain)
constexpr float kNoMotion = 60000.0f;                              // the solid target's clear value

struct MotionConstants {   // motion.hlsli
    float prevViewProj[16];
    float viewport[4];
    float jitter[2];       // pixels, right and down
    float prevTime, mipBias, cutoutBias, treeWind, dots[2];
    float keyLight[4];
    float landEye[4];      // land.hlsl: the camera; w: how much the ground is rounded
};
// The frames before are of no use to this one: another level, a jump, a turn of more than 45 degrees, a long gap.
bool HistoryCut(const FramePacket& prev, const FramePacket& cur);
void Halton(uint32_t index, float out[2]);   // -0.5 .. 0.5 pixel
void ViewProj(const FramePacket& p, float out[16]);
// clip space of now -> clip space of the frame before
bool Reprojection(const float viewProj[16], const float prevViewProj[16], float out[16]);

bool MotionSetup();
bool MotionTargets(ID3D12Resource* solid, ID3D12Resource* sceneZ, ID3D12Resource* depth);   // R16G16F, R32F, R32_TYPELESS; all readable while it runs
void MotionFill(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE out, uint32_t w, uint32_t h, const float reprojection[16],
                const float viewport[4], const float jitter[2], float infinity);   // infinity: the depth of what is endlessly far (proj[10])
void MotionReset();
}  // namespace g2r
