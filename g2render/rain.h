#pragma once
// Phase 1G: rain streaks and splashes around the camera, stopped by whatever the level has above.
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"
namespace g2r {
struct RainWorld { D3D12_VERTEX_BUFFER_VIEW vb; D3D12_INDEX_BUFFER_VIEW ib; uint32_t indices, seq;  D3D12_VERTEX_BUFFER_VIEW waterVb; D3D12_INDEX_BUFFER_VIEW waterIb; uint32_t waterIndices; };
bool RainSetup(DXGI_FORMAT scene);
// Before the frame's targets are set: draws the level from above when it rains and the camera has moved on.
void RainMap(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const RainWorld& w);
// Into the bound scene and reactive targets, after everything else; replaces heap, root signature and pipeline.
void RainDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const float viewProj[16], const float fog[3], float height);
void RainReset();
}  // namespace g2r
