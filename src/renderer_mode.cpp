#include "renderer_mode.h"
#include "common.h"
#include <string.h>

RendererMode ChooseRenderer(ExeBuild build, const char* iniMode) {
    if (build == ExeBuild::Unknown || !iniMode) return RendererMode::Gog;
    return _stricmp(iniMode, "d3d12") == 0 ? RendererMode::D3D12 : RendererMode::Gog;
}

RendererMode ReadRendererMode(ExeBuild build) {
    char mode[32];
    IniStr("Renderer", "Mode", "gog", mode, sizeof(mode));
    RendererMode m = ChooseRenderer(build, mode);
    if (build == ExeBuild::Unknown && _stricmp(mode, "d3d12") == 0) Log("renderer: Mode=d3d12 ignored on an unsupported exe");
    return m;
}

const char* ModeName(RendererMode m) { return m == RendererMode::D3D12 ? "d3d12" : "gog"; }
