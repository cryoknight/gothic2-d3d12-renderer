// Ctrl+Shift+F12 snapshots: <ModuleDir>\gothic_d3d12_snapshots\<date>-<time>.bmp of the frame (before gamma).
#pragma once
#include "common.h"
#include <string>
#include <stdint.h>

// Phase 1D Task 7: the screen box (x0, y0, x1, y1; pixels, clamped to the viewport) of a draw's vertices (position at
// offset 0, untransformed FVF) through world*view*proj (row vectors, D3D7) and the viewport (x, y, w, h). False when no
// vertex is in front of the camera.
bool DrawScreenBox(const uint8_t* v, uint32_t fvf, uint32_t nv, const float wvp[16], const float viewport[4], float box[4]);

// Writes a 24-bit BMP of D3DCOLOR pixels (rows top first). Returns the file's path, or empty on failure.
// stem: the file name without ".bmp" (empty: SnapshotStem()).
std::wstring SaveSnapshot(const uint32_t* px, UINT w, UINT h, const std::wstring& stem = L"");
// Deletes every snapshot of earlier sessions (the files named by time stamp, with their recordings). Called once at each
// launch of the game. Other files and folders in there stay. Returns how many files were deleted.
int ClearSnapshots();
std::wstring SnapshotStem();   // <date>-<time>-<ms>
// True once per press of Ctrl+Shift+F12 while a window of this process is in the foreground (polled; no hook).
bool SnapshotKeyPressed();
// The snapshot keys: Keypad minus alone (easy to hit while moving), or Ctrl+Shift+F12.
bool SnapshotChordDown(bool keypadMinus, bool f12, bool ctrl, bool shift);
