// Phase 3: smooths the ray-traced light (rt_denoise.hlsl).
#pragma once
#include "rt_probes.h"

namespace g2r {
constexpr uint32_t kDenoisedTable = 7;   // the pass table the picture is made with
// The pictures it reads and makes, w x h; light: what the rays found. false: the light stays as it is.
bool DenoiseTargets(uint32_t w, uint32_t h, ID3D12Resource* depth, ID3D12Resource* normal, ID3D12Resource* albedo, ID3D12Resource* light, ID3D12Resource* motion);
void DenoiseReset();
void DenoiseForget();                           // the next frame follows no other
// c: this frame's constants; returns the pass table whose light is the smooth one. All pictures are readable before and after.
uint32_t Denoise(ID3D12GraphicsCommandList* cl, RtConstants c, const float viewZ[4], bool follows, PutConstants constants);
ID3D12Resource* DenoisedLight();                // RGBA16F, PIXEL | NON_PIXEL_SHADER_RESOURCE; null: none
}  // namespace g2r
