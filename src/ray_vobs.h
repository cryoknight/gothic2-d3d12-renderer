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
// Trees and objects farther away than the game draws them ([Vegetation] Distance); objects as far as they are more than a few pixels tall. reach: cm, kTreesAsTheGame or less: none.
constexpr float kTreesAsTheGame = 7500.0f;
// lut: lightStat -> colour (LightLut(0)). rooms: near objects and people too that the game leaves out: it draws a room's only while the
// room's door is in view, and does not know that our windows can be looked through. hero: the player, whom it hides in first person
struct FarView { float cam[3]; const float *view, *proj; const uint32_t* lut; bool rooms = false; const void* hero = nullptr; };
// slot[0, n): what the game draws itself; they stay solid within their reach. From slot[have], up to slot[cap]: what it leaves out and is in view.
uint32_t RayVobFar(VobInstance* slot, uint32_t n, uint32_t have, uint32_t cap, float reach, const FarView& v);
// After RayVobFar: creatures and people as far as reach (cm, 0: none) that the game leaves out: to the packet's models (ModelFrameAddFar). Returns how many
uint32_t RayVobCreatures(float reach, const FarView& v);
// After RayVobsCommit: the trees out of view beyond kRayVobReach, for their shadows
uint32_t RayVobFarBehind(VobInstance* slot, uint32_t cap, float reach, const FarView& v);
// The level's window models, all of them at once: when the level is sent
uint32_t RayVobWindows(WorldWindow* out, uint32_t max);
void RayVobWindowModels();   // once a frame: has the window models of the level RayVobWindows looked through last sent, whether one is near or not
// The flames found so far within the reach, as lights
uint32_t RayFlames(WorldLight* out, uint32_t max, const float cam[3]);
// All objects of the level, or those within some 110 m of the camera; visual may be null
void RayVobEach(void (*look)(void* ctx, void* vob, const void* visual), void* ctx, bool nearOnly);
bool RayIsFlame(const void* particleFx);
// The class name of a visual's vtable (RTTI); tests put their own
using VisualClassReader = bool (*)(const void* visual, char* name, size_t cap);
void RayVobsSetClassReader(VisualClassReader r);
struct ModelFar;
using FarModelReader = bool (*)(const void* model, ModelFar* out);   // ModelReadFar; tests put their own
void RayVobsSetModelReader(FarModelReader r);
