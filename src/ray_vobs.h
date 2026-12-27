// Phase 3: what the rays need and the engine's own drawing does not tell: objects near the camera that are out of view
// (they still cast shadows), and flames that have no light of their own. Fed by the vob hooks, game thread only.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

constexpr float kRayVobReach = 10000.0f;   // cm around the camera

void RayVobAdded(void* world, void* vob);
void RayVobRemoved(void* world, void* vob);
void RayVobWorldGone(void* world);
// Once a frame, after VobFrameCommit: instances for the rays only, of the near objects g2render does not draw anyway.
uint32_t RayVobsCommit(VobInstance* slot, uint32_t cap, const float cam[3]);
// Trees farther away than the game draws them ([Vegetation] Distance). reach: cm, kTreesAsTheGame or less: none.
constexpr float kTreesAsTheGame = 7500.0f;
struct TreeView { float cam[3]; const float *view, *proj; const uint32_t* lut; };   // lut: lightStat -> colour (LightLut(0))
// slot[0, n): what the game draws itself; its trees stay solid within the reach. Behind it, from slot[n]: the trees it leaves out that are in view.
uint32_t RayVobTrees(VobInstance* slot, uint32_t n, uint32_t have, uint32_t cap, float reach, const TreeView& v);
// After RayVobsCommit: those out of view beyond kRayVobReach, for their shadows
uint32_t RayVobTreesBehind(VobInstance* slot, uint32_t cap, float reach, const TreeView& v);
// The level's window models, all of them at once: when the level is sent
uint32_t RayVobWindows(WorldWindow* out, uint32_t max);
void RayVobWindowModels();   // once a frame: has the window models of the level RayVobWindows looked through last sent, whether one is near or not
// The flames found so far within the reach, as lights
uint32_t RayFlames(WorldLight* out, uint32_t max, const float cam[3]);
// The class name of a visual's vtable (RTTI); tests put their own
using VisualClassReader = bool (*)(const void* visual, char* name, size_t cap);
void RayVobsSetClassReader(VisualClassReader r);
