// Draw-origin trace ([Debug] DrawOrigins=1): counts D3D7 draws by FVF and engine phase, and (Ctrl+Shift+F11)
// cycles drop modes that hide one class of draws, so snapshots show which class is the static world.
// Phase 1B Task 1 uses it to rule which stream draws are static-world polygons.
#pragma once
#include <stdint.h>

enum class DrawPhase { Outside = 0, World = 1, Bsp = 2, Flush = 3 };   // innermost active phase wins (Flush > Bsp > World)
constexpr int kDropModes = 7;

void DrawOriginInstall(bool engineWorld, bool cameraSmooth);   // hooks the engine phases when [Debug] DrawOrigins or engineWorld                        // reads [Debug] DrawOrigins; hooks zCWorld::Render, zCBspTree::Render, the poly flush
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
