// Phase 4C: the pack's enlarged textures (textures\<NAME>.g2t) and their relief (<NAME>#R.g2t), by the name of the game's
// texture. Read and created on a thread of their own once something with that texture is drawn; copied a few a frame; they
// come in and go by a level limit in the shaders (detail.hlsli), never at once. Rays keep the game's textures.
#pragma once
#include <d3d12.h>
#include <stdint.h>

namespace g2r {
struct HdTex;
struct HdTexDraw { UINT slot; uint32_t bits; };          // slot 0: draw the game's own
constexpr uint32_t kTexFour = 1u << 1, kTexRelief = 1u << 2, kTexShareAt = 27;   // in the shaders' alphaTest; the share: 5 bits

struct HdTexHeap { UINT (*pair)(); D3D12_CPU_DESCRIPTOR_HANDLE (*at)(UINT slot); };   // two slots side by side; 0: none left
void HdTexOpen(const wchar_t* folder);                   // lists the files; no thread without any
int HdTexFiles();
HdTex* HdTexFor(const char* name);                       // stays valid; null: no name
// Being drawn, `away` cm from the camera: asks for it, tells what to draw. When there is not room for all, the nearest get it.
HdTexDraw HdTexUse(HdTex* t, uint32_t originalWidth, float away);
// Once a frame, inside its commands. dt: seconds since the last one.
void HdTexFrame(ID3D12GraphicsCommandList* cl, bool on, float dt, const HdTexHeap& heap);
void HdTexLimit(uint64_t bytes);                         // of video memory; 0: up to 4 GB, less where the card has less (tests)
void HdTexStats(uint32_t* there, uint64_t* bytes, bool* busy);
void HdTexClose();                                       // the graphics card is idle
void HdTexForgetSlots();                                 // the heap is gone
}  // namespace g2r
