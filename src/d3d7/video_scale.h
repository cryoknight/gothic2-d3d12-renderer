// Intro/cutscene videos: Gothic's player writes each Bink frame at its native size into a screen-sized render
// target (BinkCopyToBuffer cannot scale) and copies that target 1:1 to the window, so the video sits in the top-left
// corner. With Gothic.ini [GAME] scaleVideos=1 (default) our render target unlock stretches the frame to fill the
// screen, keeping its aspect ratio. Where the frame landed is learned by hooking Gothic's BinkCopyToBuffer import.
#pragma once
#include "common.h"

// Patches Gothic2.exe's import of binkw32.dll!_BinkCopyToBuffer@28. False (nothing changed) if there is none.
bool InstallBinkCopyHook(HMODULE exe);
// Records one frame copy (the hook calls this; tests call it directly). w,h: the frame's size before Bink's 2x flags.
void RecordVideoCopy(const void* dest, UINT pitch, UINT x, UINT y, UINT w, UINT h, UINT flags);
// If the last recorded copy wrote into [mem, mem + size), gives its rectangle in pixels of that memory (rows of the
// recorded pitch, bpp bytes per pixel) and forgets it.
bool TakeVideoRect(const void* mem, size_t size, UINT bpp, RECT& r);
// The largest rectangle with the aspect ratio of sw x sh, centred in dw x dh.
RECT FitRect(UINT sw, UINT sh, UINT dw, UINT dh);
// Gothic.ini [GAME] scaleVideos (next to the module), default 1; read once.
bool ScaleVideos();
