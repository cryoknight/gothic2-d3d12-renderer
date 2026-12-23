// Phase 2: DLSS and FSR. Both take the jittered picture at render size with its motion and give one at output size.
// Their libraries lie next to g2render.exe; without them (or built without their headers) UpscaleAvailable() says so.
#pragma once
#include <d3d12.h>
#include <stdint.h>
namespace g2r {
enum class UpscaleMode : uint32_t { Off = 0, Dlss = 1, Fsr = 2 };
struct UpscaleInputs {
    // all in NON_PIXEL_SHADER_RESOURCE, output in UNORDERED_ACCESS
    ID3D12Resource *color, *depth, *motion, *reactive, *output;
    uint32_t renderW, renderH, outW, outH;
    float jitter[2];                      // pixels, right and down
    float dtMs, nearZ, farZ, fovY;
    bool reset;
};
void UpscaleInit(const wchar_t* dir);      // where the libraries are
uint32_t UpscaleAvailable();               // bit 0 DLSS, bit 1 FSR
const char* UpscaleName(UpscaleMode m);    // with its version, for the log and the settings screen
float UpscaleRatio(uint32_t quality);      // 0 native 1.0, 1 quality 1.5, 2 balanced 1.7, 3 performance 2.0, 4 ultra 3.0
// preset: DLSS model letter as NVIDIA numbers them, 0 = its choice. False: not done, the caller scales the picture itself.
// Changes heaps, root signatures and pipelines. May wait for the GPU when the sizes change (idle: the caller's WaitIdle).
bool UpscaleRecord(ID3D12GraphicsCommandList* cl, UpscaleMode m, uint32_t quality, uint32_t preset, const UpscaleInputs& in);
bool UpscaleNeedsIdle(UpscaleMode m, uint32_t quality, uint32_t preset, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh);
void UpscaleRelease();                     // the features; the GPU must be idle
void UpscaleShutdown();                    // the GPU must be idle
}  // namespace g2r
