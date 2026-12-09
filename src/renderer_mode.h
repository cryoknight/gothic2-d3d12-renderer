// [Renderer] Mode: which renderer serves the game's DirectDraw calls.
#pragma once
#include "build_id.h"

enum class RendererMode { Gog, D3D12 };

// D3D12 only for iniMode "d3d12" (any case) on a supported exe; everything else is GOG's wrapper.
RendererMode ChooseRenderer(ExeBuild build, const char* iniMode);
// Reads [Renderer] Mode (default "gog") and applies ChooseRenderer.
RendererMode ReadRendererMode(ExeBuild build);
const char* ModeName(RendererMode m);
