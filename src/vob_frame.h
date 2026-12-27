// Phase 1C: the static-mesh vobs the engine draws, collected per frame and sent as instances with the next packet.
// The engine folds the camera into WORLD (VIEW is identity) and gives D3D7 its lights in that camera space, so a draw
// is noted in camera space and moved to world space with the frame's world->camera view at the end of the frame.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

struct VobDraw {
    const void* vob;
    const void* visual;
    float world[16];              // the draw's WORLD: object -> camera
    bool worldPass;               // drawn inside the published world's zCBspTree::Render (not an inventory preview)
    uint32_t ambient;             // D3DCOLOR
    uint32_t numLights;
    VobLight lights[kG2MaxVobLights];   // camera space
    bool blended;                 // the engine blends this draw: a fading object's solid part, or a glass part
    const void* surface;          // its texture's IDirectDrawSurface7 (blended draws)
    float transparency;           // 1 - the draw's opacity (blended draws)
};

void VobFrameReset();                       // forget everything (tests, a new world)
void VobFrameEnableVegetation(bool on);     // [Vegetation] Source=engine: wind vobs (WORLD = identity) too
void VobFrameSetWindScale(float scale);     // [Wind] Amplitude: sent wind = sqrt(engine strength) * scale (Task 1 ruling b)
void VobFrameEnable(bool on);               // [Vobs] Source=engine (default on; off: the stream draws every vob)
bool VobFrameEnabled();
bool VobFrameVegetation();
void VobFrameSetView(const float view[16]); // world -> camera of the current frame (from its world draws)
// A non-blended draw of a static-mesh visual: one instance per (vob, visual) per frame, if the vob's own visual is
// this mesh (not an item a model holds: that moves with the model's animation) and the mesh is in g2render's ring.
void VobFrameNote(const VobDraw& d);
void VobFrameEndFrame();                    // Present: this frame's notes become the next packet's instances
// Writes the ready instances to slot (at most cap); returns the count, or UINT32_MAX on overflow (nothing covered then).
// Instances whose mesh is no longer sent (a new world) are left out. Coverage (VobFrameCovered) follows the commit.
uint32_t VobFrameCommit(VobInstance* slot, uint32_t cap);
void VobFrameUncover();                     // this frame is not composited: g2render's vobs are not on screen
// Whether this draw's pixels come from g2render this frame: its (vob, visual) was committed and the mesh has a
// submesh with this texture.
bool VobFrameCovered(const void* vob, const void* visual, uint32_t texId);
bool VobFrameCoveredVob(const void* vob, const void* visual);   // g2render drew this object this frame
bool VobFrameCoveredSurface(const void* vob, const void* visual, const void* surface);   // by the bound surface
constexpr size_t kVobVisualOffset = 0xC8;   // zCVob::visual (zCVob::GetVisual at 0x616B20: mov eax, [ecx+0C8h])
// zCVob wind animation (reference values: windAniMode +0xD4, windAniModeStrength +0xD8); fault-safe, null -> false.
bool ReadVobWind(const void* vob, uint32_t* mode, float* strength);
// Phase 1E: a wind strength (engine units, as windAniModeStrength) for a vegetation visual the level gave no wind, by
// its name (trees and firs more than bushes, ferns and plants); 0 for anything else, stumps, trunks and logs included.
float DefaultVegetationWind(const char* visualName);
bool IsTreeName(const char* visualName);    // a standing tree, dead ones too; no stumps, logs, roots
float VobWind(const void* vob, const void* visual);   // as the instances of VobFrameNote get it
// Phase 1E grass clutter: the first 4 visuals named *GRASS* that g2render was sent in this world, as mesh ids (0: none).
void VobFrameClutterMeshes(uint32_t out[4]);
