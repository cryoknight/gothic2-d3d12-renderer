#pragma once
// Phase 1H: the engine's effects (particles, decals, trails, lightning) and the glow around the bright ones.
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"
#include "webs.h"
namespace g2r {
struct EffectsFrame {
    ID3D12DescriptorHeap* heap;               // shader-visible, holds the textures and the depth view
    D3D12_GPU_DESCRIPTOR_HANDLE depth;        // the frame's depth, readable
    D3D12_CPU_DESCRIPTOR_HANDLE scene, reactive, dsv;   // drawn into, tested against
    bool (*texture)(uint32_t id, D3D12_GPU_DESCRIPTOR_HANDLE* srv);   // false: not here yet
    bool (*web)(uint32_t id, float away, WebDraw* out);       // true: a cobweb, and the pack's threads for it are here
    const float *viewProj, *fogColor, *eye;   // [16], [4], [3]
    uint32_t slot;                            // the frame's upload slot (0..2)
    bool traced;                              // the light is ray traced: the game's round shadows are left out
};
bool EffectsSetup(DXGI_FORMAT scene);
bool EffectsTargets(uint32_t w, uint32_t h, D3D12_CPU_DESCRIPTOR_HANDLE glowView, D3D12_CPU_DESCRIPTOR_HANDLE glowView2);   // both get the finished glow's view
// Draws the packet's effects and blurs their glow. True: there is light to add (glowView, readable by pixel shaders).
bool EffectsDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const uint8_t* effectSlot, const EffectsFrame& f);
void EffectsReset();
}  // namespace g2r
