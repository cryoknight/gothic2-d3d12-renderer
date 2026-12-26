#pragma once
// Fireflies over the forest floor (floor.h) in dry nights: small lights that wander and go on and off.
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"
namespace g2r {
bool FliesSetup(DXGI_FORMAT scene);
float FliesOut(const SkyState& s);            // 0..1: how many are out
// Into the bound scene and reactive targets, tested against the bound depth. at: FloorInstances
void FliesDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const float viewProj[16], float height, D3D12_GPU_VIRTUAL_ADDRESS at, uint32_t count);
void FliesReset();
}  // namespace g2r
