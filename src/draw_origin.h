// Draw-origin trace ([Debug] DrawOrigins=1): counts D3D7 draws by FVF and engine phase, and (Ctrl+Shift+F11)
// cycles drop modes that hide one class of draws, so snapshots show which class is the static world.
// Phase 1B Task 1 uses it to rule which stream draws are static-world polygons.
#pragma once
#include <stdint.h>

enum class DrawPhase { Outside = 0, World = 1, Bsp = 2, Flush = 3 };   // innermost active phase wins (Flush > Bsp > World)
constexpr int kDropModes = 7;

// Hooks zCBspTree::Render, the poly flush and (unless [Debug] EngineProbe owns it) zCWorld::Render when
// [Debug] DrawOrigins, engineWorld or cameraSmooth ([Camera] SmoothVertical) asks for them.
void DrawOriginInstall(bool engineWorld, bool cameraSmooth, bool diagonal = false);
// Whether the camera smoothing can run: some detour of zCWorld::Render calls WorldRenderCameraBegin/End -
// the engine probe's when it owns the hook, ours when our hooks installed.
bool CameraSmoothUsable(bool want, bool probeOwnsWorldRender, bool ownHooksOk);
// Called around the original zCWorld::Render by whichever detour owns it: camera trace + smoothing.
// Whether world is the hero's home world (the game world, not an inventory / chest item preview); SEH-guarded.
bool WorldIsHeroWorld(const void* world, const void* hero);
void WorldRenderCameraBegin(void* world, void* camera);
void WorldRenderCameraEnd();
bool DrawOriginsOn();
bool NoteDrawOrigin(uint32_t fvf, int prim);     // counts the draw; true = drop it (current drop mode)
void NoteDrawOriginFor(uint32_t fvf, int prim);  // the counting part (tests)
void SetDrawPhaseFlag(DrawPhase p, bool on);
DrawPhase CurrentDrawPhase();
bool ShouldDropDraw(int mode, uint32_t fvf, DrawPhase phase);
uint32_t DrawOriginCount(uint32_t fvf, DrawPhase phase);
void DrawOriginReset();
void DrawOriginDump(const char* why);            // logs the 40 most frequent (fvf, prim, phase)
void DrawOriginOnFrame();                        // hotkey, and a dump every 3000 frames
// Diagonal running ([Movement] Diagonal): reads the strafe/forward/back bindings from Gothic.ini and turns the
// filter on. Runs each hero-world render from WorldRenderCameraBegin.
void DiagonalRunEnable(bool on);
void WindowsHandEnable();                // the player opens and closes windows with the action key
