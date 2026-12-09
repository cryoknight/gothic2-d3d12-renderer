// The game's window in d3d12 mode: exclusive fullscreen is emulated with a borderless window.
#pragma once
#include "common.h"

// Makes hwnd a borderless popup of w x h centred on its monitor (covering the monitor when w x h is at least its
// size). Never activates, shows or focuses the window; its visibility is kept.
void MakeBorderless(HWND hwnd, UINT w, UINT h);
