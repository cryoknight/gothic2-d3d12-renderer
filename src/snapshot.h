// Ctrl+Shift+F12 snapshots: <ModuleDir>\gothic_d3d12_snapshots\<date>-<time>.bmp of the frame (before gamma).
#pragma once
#include "common.h"
#include <string>

// Writes a 24-bit BMP of D3DCOLOR pixels (rows top first). Returns the file's path, or empty on failure.
// stem: the file name without ".bmp" (empty: SnapshotStem()).
std::wstring SaveSnapshot(const uint32_t* px, UINT w, UINT h, const std::wstring& stem = L"");
std::wstring SnapshotStem();   // <date>-<time>-<ms>
// True once per press of Ctrl+Shift+F12 while a window of this process is in the foreground (polled; no hook).
bool SnapshotKeyPressed();
// The snapshot keys: Keypad minus alone (easy to hit while moving), or Ctrl+Shift+F12.
bool SnapshotChordDown(bool keypadMinus, bool f12, bool ctrl, bool shift);
