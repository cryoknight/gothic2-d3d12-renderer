#include "d3d7/fvf.h"
#include <string.h>

static DWORD TexCoordBytes(DWORD fvf, DWORD set) {
    switch ((fvf >> (16 + set * 2)) & 3) {
    case D3DFVF_TEXTUREFORMAT1: return 4;
    case D3DFVF_TEXTUREFORMAT3: return 12;
    case D3DFVF_TEXTUREFORMAT4: return 16;
    default: return 8;   // D3DFVF_TEXTUREFORMAT2
    }
}

bool DecodeFvf(DWORD fvf, FvfLayout& l) {
    l = FvfLayout();
    l.fvf = fvf;
    DWORD off;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ: off = 12; break;
    case D3DFVF_XYZRHW: off = 16; l.rhw = true; break;
    case D3DFVF_XYZB1: off = 16; break;
    case D3DFVF_XYZB2: off = 20; break;
    case D3DFVF_XYZB3: off = 24; break;
    case D3DFVF_XYZB4: off = 28; break;
    case D3DFVF_XYZB5: off = 32; break;
    default: return false;
    }
    if (fvf & D3DFVF_NORMAL) { l.oNormal = (int)off; off += 12; }
    if (fvf & D3DFVF_RESERVED1) off += 4;
    if (fvf & D3DFVF_DIFFUSE) { l.oDiffuse = (int)off; off += 4; }
    if (fvf & D3DFVF_SPECULAR) { l.oSpecular = (int)off; off += 4; }
    l.nTex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    if (l.nTex > 8) l.nTex = 8;
    for (DWORD i = 0; i < l.nTex; ++i) { l.oTex[i] = off; off += TexCoordBytes(fvf, i); }
    l.stride = off;
    return true;
}

void FetchVertex(const FvfLayout& l, const uint8_t* p, rd::Vtx& o) {
    const float* f = (const float*)p;
    o.x = f[0]; o.y = f[1]; o.z = f[2]; o.w = l.rhw ? f[3] : 1.0f;
    if (l.oNormal >= 0) { const float* n = (const float*)(p + l.oNormal); o.nx = n[0]; o.ny = n[1]; o.nz = n[2]; }
    else o.nx = o.ny = o.nz = 0;
    if (l.oDiffuse >= 0) memcpy(&o.dif, p + l.oDiffuse, 4); else o.dif = 0xFFFFFFFF;
    if (l.oSpecular >= 0) memcpy(&o.spec, p + l.oSpecular, 4); else o.spec = 0;
    o.u0 = o.v0 = o.u1 = o.v1 = 0;
    // 1-component sets fill u only; 3/4-component sets keep the first two (the shader uses (u, v, 1, 0))
    auto tc = [&](DWORD set, float& u, float& v) {
        if (set >= l.nTex) return;
        const float* t = (const float*)(p + l.oTex[set]);
        u = t[0];
        if (((l.fvf >> (16 + set * 2)) & 3) != D3DFVF_TEXTUREFORMAT1) v = t[1];
    };
    tc(0, o.u0, o.v0);
    tc(1, o.u1, o.v1);
}
