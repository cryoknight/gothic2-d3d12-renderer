// g2render's world renderer: shared targets opened by name, the static world from the blob, textures from the ring.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ipc/g2ipc.h"

struct ID3D12GraphicsCommandList;
namespace g2r {
// Opens Local\g2r_<pid>_g<gen>_color (R8G8B8A8) and _depth (R32F), both w x h; creates the private D32 buffer.
bool OpenTargets(uint32_t pid, uint32_t gen, uint32_t w, uint32_t h);
bool OpenFence(uint32_t pid);    // Local\g2r_<pid>_fence (ddraw.dll's shared fence)
bool HasFence();
// Diagnostics: the last value RenderFrame signalled and the shared fence's completed value.
uint64_t LastSignal();
uint64_t SharedFenceCompleted();
uint32_t TargetWidth();
uint32_t RenderWidth();    // what the last frame was drawn at (FramePacket::renderScale)
uint32_t RenderHeight();
uint32_t TargetHeight();
// Uploads the world in region[0, cap) unless it is already loaded. False (the previous world stays) when the header is
// being written (worldSeq 0), changes during the copy, or its offsets fall outside the region.
bool LoadWorld(const uint8_t* region, size_t cap);
uint32_t LoadedWorldSeq();
// Creates/replaces textures from the ring's records and advances readPos.
void ConsumeTextures(uint8_t* ringRegion);
bool HasTexture(uint32_t id);
uint32_t TextureSlotsInUse();   // descriptor slots held by textures (diagnostics, tests)
// Creates/replaces meshes from the mesh ring's records (all of them) and advances readPos. LoadWorld drops meshes of
// other worlds and keeps the textures the remaining meshes use.
void ConsumeMeshes(uint8_t* meshRingRegion);
bool HasMesh(uint32_t id);
// Waits for p.fenceWait (if a fence is open and it is non-zero), clears (colour = p.clearColor, depth 1), draws
// the world if it is p.worldSeq, signals p.fenceSignal. False without targets (the fence is still waited and signalled).
// Then the vob instances (p.instanceCount of them at instances; meshes of p.worldSeq only) with Classic lighting.
// Instance constants for a model: first node, first morph position, morph positions (0: the mesh's), node count.
void ModelConstants(const ModelInstance& m, uint32_t morphEnd, uint32_t out[4]);
// Then the models (p.modelCount of them in modelSlot: ModelInstance[kG2MaxModels], node matrices, morph positions).
// Then (Phase 1E) the previews (p.previewCount of them) into their cells of the preview atlas, when it is open.
uint32_t DoorModels();                   // ControlBlock::doorModels
void WindowsBoth(uint8_t* bits);         // ControlBlock::windowBoth, kG2MaxWindows bits
uint32_t OpeningsNow();                  // windows the level is open at in the last frame (tests)
bool RenderFrame(const FramePacket& p, const VobInstance* instances = nullptr, const uint8_t* modelSlot = nullptr,
                 const PreviewInstance* previews = nullptr, const uint8_t* effectSlot = nullptr);
// Phase 2: the picture halfway between the frame before and the one RenderFrame drew last, from ddraw.dll's finished picture
// (Local\\g2r_<pid>_g<gen>_final) into Local\\g2r_<pid>_g<gen>_between. mode: 1 DLSS, 2 FSR. Waits for one fence value and
// signals the other in any case. False: there is none (the first frame, a cut, nothing to make it with).
bool RenderBetween(uint32_t mode, uint64_t fenceWait, uint64_t fenceSignal);
bool HasPreviewAtlas();   // Local\g2r_<pid>_g<gen>_preview was opened with the targets
bool ReadBackPreview(uint32_t x, uint32_t y, uint32_t* rgba);   // tests: one atlas pixel
// Tests: one pixel of the colour target (R8G8B8A8, byte 0 = R) and the depth target. False outside the targets.
bool ReadBack(uint32_t x, uint32_t y, uint32_t* rgba, float* depth);
// Tests (render-size pixels): the motion since the frame before and how little the older frames count.
bool ReadBackMotion(uint32_t x, uint32_t y, float motion[2], float* reactive);
// Tests, with ray tracing: the light at a pixel that sun, moon and lamps throw there directly (linear).
bool ReadBackLight(uint32_t x, uint32_t y, float rgb[3], bool smooth = false);   // smooth: as the picture uses it
// Tests, with ray tracing: the texture colour and flags of the solid thing at a pixel, and its world normal.
bool ReadBackGBuffer(uint32_t x, uint32_t y, uint32_t* albedo, float normal[3]);
bool RaysReady();                     // the light can be ray-traced: the card can, and there was memory for it
void RefuseRayTargets(bool on);       // tests: as if there were no memory for the light from the next size change on
void WantMotion(bool on);             // the motion picture is only made when somebody reads it
void SetJitter(float x, float y);     // of the next frames, in render pixels
void SetClock(double seconds);        // of wind and waves; negative: the real one
void ShutdownWorld();
// Stall diagnosis: graphics-card time of each RenderFrame command list (timestamps, so waiting for ddraw.dll's
// fence is not counted), read back when its frame slot is reused.
enum GpuStep : uint32_t { STEP_RAYSCENE, STEP_SOLID, STEP_PROBES, STEP_LIGHT, STEP_SMOOTH, STEP_REST, kGpuSteps };
struct GpuStats { uint32_t frames; double sumMs, maxMs, stepMs[kGpuSteps]; };
void GpuStepDone(ID3D12GraphicsCommandList* cl, GpuStep step);   // in this order; one left out counts as nothing
GpuStats GpuFrameStats(bool reset);
double LastGpuFrameMs();
}  // namespace g2r
