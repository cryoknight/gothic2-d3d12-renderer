// Phase 2: a picture halfway between the last frame and this one, by DLSS Frame Generation or FSR 3. ddraw.dll shows it itself:
// neither library gets a swap chain.
#pragma once
#include <d3d12.h>
#include <stdint.h>
namespace g2r {
struct BetweenInputs {
    // readable by all shaders; output in UNORDERED_ACCESS. final: what the player sees, with the game's text and bars; world: without.
    ID3D12Resource *final, *world, *motion, *depth, *output;
    uint32_t renderW, renderH, outW, outH;
    float viewToClip[16], clipToView[16], clipToPrevClip[16], prevClipToClip[16];   // row vectors
    float jitter[2];
    float dtMs, nearZ, farZ, fovY;
    bool reset;
    uint64_t frameId;
};
void FrameGenInit(const wchar_t* dir);     // after UpscaleInit
uint32_t FrameGenAvailable();              // bit 0 DLSS, bit 1 FSR
const char* FrameGenNote();                // why DLSS's is missing, for the log and the settings screen; "" when it is there
bool FrameGenNeedsIdle(uint32_t mode, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh);
bool FrameGenRecord(ID3D12GraphicsCommandList* cl, uint32_t mode, const BetweenInputs& in);   // changes heaps and pipelines
void FrameGenRelease();                    // the GPU must be idle
}  // namespace g2r
