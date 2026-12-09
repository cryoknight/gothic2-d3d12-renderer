// Direct3D 7 flexible vertex formats: byte layout and conversion to rd::Vtx.
#pragma once
#include "common.h"
#include "rd/renderer.h"
#include <d3d.h>

struct FvfLayout {
    DWORD fvf = 0, stride = 0;
    bool rhw = false;                         // D3DFVF_XYZRHW (pre-transformed screen vertices)
    int oNormal = -1, oDiffuse = -1, oSpecular = -1;
    DWORD nTex = 0;
    DWORD oTex[8] = {};
};

// False when the format has no position (nothing to draw).
bool DecodeFvf(DWORD fvf, FvfLayout& out);
// Missing diffuse is white, missing specular black, missing coordinate sets 0 (as D3D7 does).
void FetchVertex(const FvfLayout& l, const uint8_t* p, rd::Vtx& o);
