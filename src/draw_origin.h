// Draw-origin trace ([Debug] DrawOrigins=1): for each D3D7 draw, which Gothic2.exe code issued it.
// Phase 1B Task 1 uses it to rule which stream draws are static-world polygons.
#pragma once
#include <stdint.h>
#include <stddef.h>

// Scans stack dwords from the lowest address up and returns in out[0..1] the first two values that lie in
// [lo, hi) and pass isCallSite (a return address right after a call). Returns how many were found (0..2).
int ScanCallers(const uint32_t* stack, size_t n, uintptr_t lo, uintptr_t hi, bool (*isCallSite)(uintptr_t), uintptr_t out[2]);
// True if the bytes before ra encode a call (E8 rel32, FF /2 with any addressing form).
bool IsCallSite(uintptr_t ra);

void DrawOriginInstall();                       // reads [Debug] DrawOrigins; finds the exe's code section
bool DrawOriginsOn();
void NoteDrawOrigin(uint32_t fvf, int prim);    // called from every D3D7 draw
void NoteDrawOriginFor(uint32_t fvf, int prim, uintptr_t c1, uintptr_t c2);   // the counting part (tests)
void SetInBspRender(bool on);
uint32_t DrawOriginCount(uint32_t fvf, uintptr_t c1, bool inBsp);   // tests
void DrawOriginReset();
void DrawOriginDump(const char* why);           // logs the 40 most frequent origins
void DrawOriginOnFrame();                       // dumps every 3000 frames
