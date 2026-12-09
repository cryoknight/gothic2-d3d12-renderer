// Mode=gog snapshots: GOG's wrapper presents through Direct3D 9, which GDI window copies see as black. Instead the
// primary surface's Flip is hooked (one vtable slot); when Ctrl+Shift+F12 was pressed, the back buffer is read
// through IDirectDrawSurface7::Lock just before it is flipped. Like the d3d12 snapshot, this is before gamma.
#pragma once
#include "common.h"
#include <ddraw.h>
#include <vector>

// Wraps DirectDrawCreateEx (fn[7] of the forwarding table) so the primary surface's Flip gets hooked.
void InstallGogSnapshot(void** fn);
// Reads the back buffer attached to `primary` as D3DCOLOR rows (top first).
bool CaptureBackBuffer(IDirectDrawSurface7* primary, std::vector<uint32_t>& px, UINT& w, UINT& h);
// Replaces slot `slot` of obj's vtable with fn; *orig receives the previous entry. False if fn is already there.
bool PatchVtableSlot(void* obj, int slot, void* fn, void** orig);
