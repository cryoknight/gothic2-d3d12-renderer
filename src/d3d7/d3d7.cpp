#define NOMINMAX
#include "../world_dump.h"
#include "../crash_log.h"
#include "draw_origin.h"
#include "world_frame.h"
#include "world_extract.h"
#include "world_light.h"
#include "vob_probe.h"
#include "probe1e.h"
#include "vob_frame.h"
#include "vob_mesh.h"
#include "preview_frame.h"
#include <set>
#include "model_frame.h"
#include "snapshot.h"
#include "frame_profile.h"
#include "d3d7/d3d7.h"
#include "d3d7/pixfmt.h"
#include <algorithm>
#include <string.h>

// ================================================================= caps
static void FillPrimCaps(D3DPRIMCAPS& p) {
    memset(&p, 0, sizeof(p));
    p.dwSize = sizeof(p);
    p.dwMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    p.dwRasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGTABLE |
                     D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_ZBIAS | D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_FOGRANGE |
                     D3DPRASTERCAPS_ZFOG;
    p.dwZCmpCaps = p.dwAlphaCmpCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL | D3DPCMPCAPS_LESSEQUAL | D3DPCMPCAPS_GREATER |
                                      D3DPCMPCAPS_NOTEQUAL | D3DPCMPCAPS_GREATEREQUAL | D3DPCMPCAPS_ALWAYS;
    p.dwSrcBlendCaps = p.dwDestBlendCaps = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCCOLOR | D3DPBLENDCAPS_INVSRCCOLOR |
        D3DPBLENDCAPS_SRCALPHA | D3DPBLENDCAPS_INVSRCALPHA | D3DPBLENDCAPS_DESTALPHA | D3DPBLENDCAPS_INVDESTALPHA | D3DPBLENDCAPS_DESTCOLOR |
        D3DPBLENDCAPS_INVDESTCOLOR | D3DPBLENDCAPS_SRCALPHASAT | D3DPBLENDCAPS_BOTHSRCALPHA | D3DPBLENDCAPS_BOTHINVSRCALPHA;
    p.dwShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD |
                    D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_SPECULARFLATRGB | D3DPSHADECAPS_ALPHAFLATBLEND | D3DPSHADECAPS_FOGFLAT;
    p.dwTextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TRANSPARENCY | D3DPTEXTURECAPS_PROJECTED;
    p.dwTextureFilterCaps = D3DPTFILTERCAPS_NEAREST | D3DPTFILTERCAPS_LINEAR | D3DPTFILTERCAPS_MIPNEAREST | D3DPTFILTERCAPS_MIPLINEAR |
                            D3DPTFILTERCAPS_LINEARMIPNEAREST | D3DPTFILTERCAPS_LINEARMIPLINEAR | D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                            D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT |
                            D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    p.dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_DECALALPHA | D3DPTBLENDCAPS_MODULATEALPHA |
                           D3DPTBLENDCAPS_COPY | D3DPTBLENDCAPS_ADD;
    p.dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_INDEPENDENTUV;
}

static void FillDeviceDesc(D3DDEVICEDESC7* x, REFCLSID guid) {
    memset(x, 0, sizeof(*x));
    x->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY |
                   D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_TEXTURENONLOCALVIDMEM | D3DDEVCAPS_DRAWPRIMITIVES2 |
                   D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_CANBLTSYSTONONLOCAL;
    if (guid == IID_IDirect3DTnLHalDevice) x->dwDevCaps |= D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    FillPrimCaps(x->dpcLineCaps);
    FillPrimCaps(x->dpcTriCaps);
    x->dwDeviceRenderBitDepth = DDBD_16 | DDBD_32;
    x->dwDeviceZBufferBitDepth = DDBD_16 | DDBD_24 | DDBD_32;
    x->dwMinTextureWidth = x->dwMinTextureHeight = 1;
    x->dwMaxTextureWidth = x->dwMaxTextureHeight = 4096;
    x->dwMaxTextureRepeat = 8192; x->dwMaxTextureAspectRatio = 4096; x->dwMaxAnisotropy = 16;
    x->dvGuardBandLeft = -16384; x->dvGuardBandTop = -16384; x->dvGuardBandRight = 16383; x->dvGuardBandBottom = 16383;
    x->dwFVFCaps = D3DFVFCAPS_DONOTSTRIPELEMENTS | 8;
    x->dwTextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 | D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X |
        D3DTEXOPCAPS_MODULATE4X | D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_ADDSIGNED2X | D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH |
        D3DTEXOPCAPS_BLENDDIFFUSEALPHA | D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA | D3DTEXOPCAPS_BLENDTEXTUREALPHAPM |
        D3DTEXOPCAPS_BLENDCURRENTALPHA | D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA |
        D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR | D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA | D3DTEXOPCAPS_DOTPRODUCT3;
    x->wMaxTextureBlendStages = 2;
    x->wMaxSimultaneousTextures = 2;
    x->dwMaxActiveLights = rd::kMaxLights;
    x->dvMaxVertexW = 1e10f;
    x->deviceGUID = guid;
    x->wMaxUserClipPlanes = 0;
    x->wMaxVertexBlendMatrices = 0;
    x->dwVertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
}

// ================================================================= Direct3D7
IUnknown* CreateD3D7(DDraw* dd) {
    D3D7* d = new D3D7();
    d->dd = dd;
    return static_cast<IDirect3D7*>(d);
}

HRESULT D3D7::EnumDevices(LPD3DENUMDEVICESCALLBACK7 cb, LPVOID ctx) {
    if (!cb) return DDERR_INVALIDPARAMS;
    struct Dev { const GUID* g; char desc[48], name[32]; } devs[] = {
        {&IID_IDirect3DHALDevice, "Direct3D 12 HAL", "Direct3D HAL"},
        {&IID_IDirect3DTnLHalDevice, "Direct3D 12 T&L HAL", "Direct3D T&L HAL"},
    };
    for (auto& d : devs) {
        D3DDEVICEDESC7 desc;
        FillDeviceDesc(&desc, *d.g);
        if (cb(d.desc, d.name, &desc, ctx) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}

HRESULT D3D7::EnumZBufferFormats(REFCLSID, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) {
    if (!cb) return DDERR_INVALIDPARAMS;
    struct Z { DWORD bits, zmask, stencilBits, smask; } zs[] = {
        {16, 0xFFFF, 0, 0}, {32, 0xFFFFFF, 0, 0}, {32, 0xFFFFFF, 8, 0xFF000000}, {32, 0xFFFFFFFF, 0, 0}};
    for (auto& z : zs) {
        DDPIXELFORMAT pf = {};
        pf.dwSize = sizeof(pf);
        pf.dwFlags = DDPF_ZBUFFER | (z.stencilBits ? DDPF_STENCILBUFFER : 0);
        pf.dwZBufferBitDepth = z.bits; pf.dwStencilBitDepth = z.stencilBits; pf.dwZBitMask = z.zmask; pf.dwStencilBitMask = z.smask;
        if (cb(&pf, ctx) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}

HRESULT D3D7::CreateDevice(REFCLSID c, LPDIRECTDRAWSURFACE7 s, LPDIRECT3DDEVICE7* out) {
    if (!out) return DDERR_INVALIDPARAMS;
    Surface* rt = Surface::From(s);
    Log("CreateDevice %08lX rt=%p %lux%lu", c.Data1, rt, rt ? rt->w : 0, rt ? rt->h : 0);
    Device7* d = new Device7();
    d->d3d = this;
    d->rt = rt;
    if (rt) rt->AddRef();
    d->rs[D3DRENDERSTATE_ZENABLE] = rt && rt->zbuffer ? D3DZB_TRUE : D3DZB_FALSE;
    dd->AddRef();
    *out = d;
    return D3D_OK;
}

HRESULT D3D7::CreateVertexBuffer(LPD3DVERTEXBUFFERDESC d, LPDIRECT3DVERTEXBUFFER7* out, DWORD) {
    if (!d || !out) return DDERR_INVALIDPARAMS;
    *out = nullptr;
    VertexBuffer7* vb = new VertexBuffer7();
    vb->desc = *d;
    vb->desc.dwSize = sizeof(vb->desc);
    if (!DecodeFvf(d->dwFVF, vb->layout)) { Log("CreateVertexBuffer: FVF 0x%lX has no position", d->dwFVF); delete vb; return DDERR_INVALIDPARAMS; }
    vb->mem.assign((size_t)vb->layout.stride * d->dwNumVertices, 0);
    *out = vb;
    return D3D_OK;
}

// ================================================================= VertexBuffer7
HRESULT VertexBuffer7::QueryInterface(REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirect3DVertexBuffer7) { *ppv = this; AddRef(); return D3D_OK; }
    *ppv = nullptr;
    return E_NOINTERFACE;
}
ULONG VertexBuffer7::Release() { LONG r = InterlockedDecrement(&ref); if (r == 0) { delete this; return 0; } return r; }
HRESULT VertexBuffer7::Lock(DWORD, LPVOID* p, LPDWORD size) {
    if (!p) return DDERR_INVALIDPARAMS;
    *p = mem.data();
    if (size) *size = (DWORD)mem.size();
    locked = true;
    return D3D_OK;
}
HRESULT VertexBuffer7::Unlock() {
    if (!locked) return D3DERR_VERTEXBUFFERUNLOCKFAILED;
    locked = false;
    return D3D_OK;
}
HRESULT VertexBuffer7::GetVertexBufferDesc(LPD3DVERTEXBUFFERDESC d) {
    if (!d) return DDERR_INVALIDPARAMS;
    *d = desc;
    return D3D_OK;
}

// ================================================================= Device7
static void IdentityM(D3DMATRIX& m) { memset(&m, 0, sizeof(m)); m._11 = m._22 = m._33 = m._44 = 1; }
static inline float F(DWORD v) { float f; memcpy(&f, &v, 4); return f; }
static inline DWORD FB(float f) { DWORD d; memcpy(&d, &f, 4); return d; }
static void Col(const D3DCOLORVALUE& c, float* o) { o[0] = c.r; o[1] = c.g; o[2] = c.b; o[3] = c.a; }

Device7::Device7() {
    IdentityM(world); IdentityM(view); IdentityM(proj);
    for (auto& m : texm) IdentityM(m);
    // D3D7 defaults
    rs[D3DRENDERSTATE_TEXTUREPERSPECTIVE] = TRUE;
    rs[D3DRENDERSTATE_FILLMODE] = D3DFILL_SOLID; rs[D3DRENDERSTATE_SHADEMODE] = D3DSHADE_GOURAUD;
    rs[D3DRENDERSTATE_ZWRITEENABLE] = TRUE; rs[D3DRENDERSTATE_LASTPIXEL] = TRUE;
    rs[D3DRENDERSTATE_SRCBLEND] = D3DBLEND_ONE; rs[D3DRENDERSTATE_DESTBLEND] = D3DBLEND_ZERO;
    rs[D3DRENDERSTATE_CULLMODE] = D3DCULL_CCW; rs[D3DRENDERSTATE_ZFUNC] = D3DCMP_LESSEQUAL; rs[D3DRENDERSTATE_ALPHAFUNC] = D3DCMP_ALWAYS;
    rs[D3DRENDERSTATE_FOGEND] = FB(1.0f); rs[D3DRENDERSTATE_FOGDENSITY] = FB(1.0f);
    rs[D3DRENDERSTATE_TEXTUREFACTOR] = 0xFFFFFFFF; rs[D3DRENDERSTATE_CLIPPING] = TRUE; rs[D3DRENDERSTATE_LIGHTING] = TRUE;
    rs[D3DRENDERSTATE_COLORVERTEX] = TRUE; rs[D3DRENDERSTATE_LOCALVIEWER] = TRUE;
    rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1; rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
    rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL; rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
    for (int s = 0; s < 8; s++) {
        tss[s][D3DTSS_COLOROP] = s == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        tss[s][D3DTSS_COLORARG1] = D3DTA_TEXTURE; tss[s][D3DTSS_COLORARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_ALPHAOP] = s == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        tss[s][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE; tss[s][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_TEXCOORDINDEX] = s;
        tss[s][D3DTSS_ADDRESS] = tss[s][D3DTSS_ADDRESSU] = tss[s][D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
        tss[s][D3DTSS_MAGFILTER] = D3DTFG_POINT; tss[s][D3DTSS_MINFILTER] = D3DTFN_POINT; tss[s][D3DTSS_MIPFILTER] = D3DTFP_NONE;
        tss[s][D3DTSS_MAXANISOTROPY] = 1;
    }
    material.diffuse.r = material.diffuse.g = material.diffuse.b = material.diffuse.a = 1;
}

Device7::~Device7() {
    for (Surface*& t : tex) if (t) { t->Release(); t = nullptr; }
    if (rt) rt->Release();
    if (d3d) d3d->dd->Release();
}

HRESULT Device7::QueryInterface(REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirect3DDevice7) { *ppv = this; AddRef(); return D3D_OK; }
    Log("Device7::QueryInterface %08lX-%04X not supported", riid.Data1, riid.Data2);
    *ppv = nullptr;
    return E_NOINTERFACE;
}
ULONG Device7::Release() { LONG r = InterlockedDecrement(&ref); if (r == 0) { delete this; return 0; } return r; }

HRESULT Device7::GetCaps(LPD3DDEVICEDESC7 d) {
    if (!d) return DDERR_INVALIDPARAMS;
    FillDeviceDesc(d, IID_IDirect3DTnLHalDevice);
    return D3D_OK;
}

HRESULT Device7::EnumTextureFormats(LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) {
    if (!cb) return DDERR_INVALIDPARAMS;
    std::vector<DDPIXELFORMAT> list;
    DDPIXELFORMAT pf;
    MakePixelFormat(pf, 16, 0xF800, 0x07E0, 0x001F, 0); list.push_back(pf);
    MakePixelFormat(pf, 16, 0x7C00, 0x03E0, 0x001F, 0x8000); list.push_back(pf);
    MakePixelFormat(pf, 16, 0x0F00, 0x00F0, 0x000F, 0xF000); list.push_back(pf);
    MakePixelFormat(pf, 16, 0x7C00, 0x03E0, 0x001F, 0); list.push_back(pf);
    MakePixelFormat(pf, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000); list.push_back(pf);
    MakePixelFormat(pf, 32, 0xFF0000, 0xFF00, 0xFF, 0); list.push_back(pf);
    for (char c : {'1', '2', '3', '4', '5'}) {
        memset(&pf, 0, sizeof(pf));
        pf.dwSize = sizeof(pf); pf.dwFlags = DDPF_FOURCC; pf.dwFourCC = MAKEFOURCC('D', 'X', 'T', c);
        list.push_back(pf);
    }
    for (auto& f : list) if (cb(&f, ctx) == D3DENUMRET_CANCEL) break;
    return D3D_OK;
}

HRESULT Device7::GetDirect3D(LPDIRECT3D7* p) {
    if (!p) return DDERR_INVALIDPARAMS;
    *p = d3d;
    d3d->AddRef();
    return D3D_OK;
}

HRESULT Device7::SetRenderTarget(LPDIRECTDRAWSURFACE7 s, DWORD) {
    Surface* n = Surface::From(s);
    if (!n || !n->IsRT()) { Unimpl("Device7::SetRenderTarget(not the back buffer)"); return DDERR_INVALIDPARAMS; }
    n->AddRef();
    if (rt) rt->Release();
    rt = n;
    return D3D_OK;
}
HRESULT Device7::GetRenderTarget(LPDIRECTDRAWSURFACE7* s) {
    if (!s) return DDERR_INVALIDPARAMS;
    *s = rt ? rt->S7() : nullptr;
    if (rt) rt->AddRef();
    return D3D_OK;
}

HRESULT Device7::Clear(DWORD n, LPD3DRECT r, DWORD f, D3DCOLOR c, D3DVALUE z, DWORD) {
    RECT local[16];
    std::vector<RECT> many;
    RECT* rects = local;
    UINT count = 0;
    if (n && r) {
        if (n > 16) { many.resize(n); rects = many.data(); }
        for (DWORD i = 0; i < n; i++) rects[i] = RECT{r[i].x1, r[i].y1, r[i].x2, r[i].y2};
        count = n;
    } else if (vp.dwWidth && vp.dwHeight) {
        local[0] = RECT{(LONG)vp.dwX, (LONG)vp.dwY, (LONG)(vp.dwX + vp.dwWidth), (LONG)(vp.dwY + vp.dwHeight)};
        count = 1;
    }
    rd::Clear(count ? rects : nullptr, count, (f & D3DCLEAR_TARGET) != 0, c, (f & D3DCLEAR_ZBUFFER) != 0, z);
    return D3D_OK;
}

static D3DMATRIX* XfSlot(Device7* d, D3DTRANSFORMSTATETYPE t) {
    switch ((DWORD)t) {
    case D3DTRANSFORMSTATE_WORLD: return &d->world;
    case D3DTRANSFORMSTATE_VIEW: return &d->view;
    case D3DTRANSFORMSTATE_PROJECTION: return &d->proj;
    default:
        if ((DWORD)t >= D3DTRANSFORMSTATE_TEXTURE0 && (DWORD)t <= D3DTRANSFORMSTATE_TEXTURE7) return &d->texm[(DWORD)t - D3DTRANSFORMSTATE_TEXTURE0];
        return nullptr;
    }
}
HRESULT Device7::SetTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) {
    D3DMATRIX* s = XfSlot(this, t);
    if (!m || !s) return DDERR_INVALIDPARAMS;
    *s = *m;
    return D3D_OK;
}
HRESULT Device7::GetTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) {
    D3DMATRIX* s = XfSlot(this, t);
    if (!m || !s) return DDERR_INVALIDPARAMS;
    *m = *s;
    return D3D_OK;
}
HRESULT Device7::MultiplyTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) {
    D3DMATRIX* s = XfSlot(this, t);
    if (!m || !s) return DDERR_INVALIDPARAMS;
    D3DMATRIX r;   // D3D: new = m * current (row vectors)
    const float* a = &m->_11; const float* b = &s->_11; float* o = &r._11;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) o[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
    *s = r;
    return D3D_OK;
}

HRESULT Device7::SetViewport(LPD3DVIEWPORT7 v) { if (!v) return DDERR_INVALIDPARAMS; vp = *v; return D3D_OK; }
HRESULT Device7::GetViewport(LPD3DVIEWPORT7 v) {
    if (!v) return DDERR_INVALIDPARAMS;
    *v = vp;
    if (!v->dwWidth) { UINT w, h; rd::GetRTSize(w, h); v->dwWidth = w; v->dwHeight = h; v->dvMaxZ = 1; }
    return D3D_OK;
}
HRESULT Device7::SetMaterial(LPD3DMATERIAL7 m) { if (!m) return DDERR_INVALIDPARAMS; material = *m; return D3D_OK; }
HRESULT Device7::GetMaterial(LPD3DMATERIAL7 m) { if (!m) return DDERR_INVALIDPARAMS; *m = material; return D3D_OK; }

HRESULT Device7::SetLight(DWORD i, LPD3DLIGHT7 l) {
    if (!l || i > 4096) return DDERR_INVALIDPARAMS;
    if (i >= lights.size()) lights.resize(i + 1);
    lights[i].l = *l;
    lights[i].set = true;
    return D3D_OK;
}
HRESULT Device7::GetLight(DWORD i, LPD3DLIGHT7 l) {
    if (!l || i >= lights.size() || !lights[i].set) return DDERR_INVALIDPARAMS;
    *l = lights[i].l;
    return D3D_OK;
}
HRESULT Device7::LightEnable(DWORD i, BOOL on) {
    if (i > 4096) return DDERR_INVALIDPARAMS;
    if (i >= lights.size()) lights.resize(i + 1);
    LightSlot& s = lights[i];
    if (!s.set) {   // D3D7: enabling a light never set gives the default (white directional down +z)
        memset(&s.l, 0, sizeof(s.l));
        s.l.dltType = D3DLIGHT_DIRECTIONAL;
        s.l.dcvDiffuse.r = s.l.dcvDiffuse.g = s.l.dcvDiffuse.b = 1;
        s.l.dvDirection.z = 1;
        s.set = true;
    }
    s.on = on != FALSE;
    return D3D_OK;
}
HRESULT Device7::GetLightEnable(DWORD i, BOOL* on) {
    if (!on || i >= lights.size() || !lights[i].set) return DDERR_INVALIDPARAMS;
    *on = lights[i].on;
    return D3D_OK;
}

HRESULT Device7::SetRenderState(D3DRENDERSTATETYPE s, DWORD v) {
    if ((DWORD)s >= 256) return DDERR_INVALIDPARAMS;
    rs[s] = v;
    switch (s) {
    case D3DRENDERSTATE_STENCILENABLE: if (v) Unimpl("SetRenderState(STENCILENABLE=1)"); break;
    case D3DRENDERSTATE_COLORKEYENABLE: if (v) Unimpl("SetRenderState(COLORKEYENABLE=1)"); break;
    case D3DRENDERSTATE_VERTEXBLEND: if (v) Unimpl("SetRenderState(VERTEXBLEND)"); break;
    default: break;
    }
    return D3D_OK;
}
HRESULT Device7::GetRenderState(D3DRENDERSTATETYPE s, LPDWORD v) {
    if (!v || (DWORD)s >= 256) return DDERR_INVALIDPARAMS;
    *v = rs[s];
    return D3D_OK;
}

HRESULT Device7::PreLoad(LPDIRECTDRAWSURFACE7 s) {
    if (Surface* t = Surface::From(s)) t->GpuTexture();
    return D3D_OK;
}

HRESULT Device7::GetClipStatus(LPD3DCLIPSTATUS c) {
    if (!c) return DDERR_INVALIDPARAMS;
    memset(c, 0, sizeof(*c));
    return D3D_OK;
}

HRESULT Device7::GetTexture(DWORD st, LPDIRECTDRAWSURFACE7* t) {
    if (!t || st >= 8) return DDERR_INVALIDPARAMS;
    *t = tex[st] ? tex[st]->S7() : nullptr;
    if (tex[st]) tex[st]->AddRef();
    return D3D_OK;
}
HRESULT Device7::SetTexture(DWORD st, LPDIRECTDRAWSURFACE7 t) {
    if (st >= 8) return DDERR_INVALIDPARAMS;
    Surface* s = Surface::From(t);
    if (s == tex[st]) return D3D_OK;
    if (s) s->AddRef();
    if (tex[st]) tex[st]->Release();
    tex[st] = s;
    return D3D_OK;
}
HRESULT Device7::GetTextureStageState(DWORD st, D3DTEXTURESTAGESTATETYPE s, LPDWORD v) {
    if (!v || st >= 8 || (DWORD)s >= 32) return DDERR_INVALIDPARAMS;
    *v = tss[st][s];
    return D3D_OK;
}
HRESULT Device7::SetTextureStageState(DWORD st, D3DTEXTURESTAGESTATETYPE s, DWORD v) {
    if (st >= 8 || (DWORD)s >= 32) return DDERR_INVALIDPARAMS;
    tss[st][s] = v;
    if (s == D3DTSS_ADDRESS) { tss[st][D3DTSS_ADDRESSU] = v; tss[st][D3DTSS_ADDRESSV] = v; }
    return D3D_OK;
}

// ---------------------------------------------------------------- state -> rd::DrawState
void Device7::BuildState(rd::DrawState& s, const FvfLayout& l) {
    s.blend = rs[D3DRENDERSTATE_ALPHABLENDENABLE] ? 1 : 0;
    s.srcBlend = s.blend ? (uint8_t)rs[D3DRENDERSTATE_SRCBLEND] : D3DBLEND_ONE;
    s.dstBlend = s.blend ? (uint8_t)rs[D3DRENDERSTATE_DESTBLEND] : D3DBLEND_ZERO;
    Surface* z = rt ? (rt->zbuffer ? rt->zbuffer : (rt->owner ? rt->owner->zbuffer : nullptr)) : nullptr;
    s.zEnable = (rs[D3DRENDERSTATE_ZENABLE] && z) ? 1 : 0;
    s.zWrite = s.zEnable && rs[D3DRENDERSTATE_ZWRITEENABLE] ? 1 : 0;
    s.zFunc = s.zEnable ? (uint8_t)rs[D3DRENDERSTATE_ZFUNC] : (uint8_t)D3DCMP_ALWAYS;
    s.cull = (uint8_t)rs[D3DRENDERSTATE_CULLMODE];
    s.zbias = (int32_t)std::min<DWORD>(rs[D3DRENDERSTATE_ZBIAS], 16);

    s.vmode = l.rhw ? rd::VM_SCREEN : rd::VM_WORLD;
    s.hasNormal = l.oNormal >= 0; s.hasDiffuse = l.oDiffuse >= 0; s.hasSpecular = l.oSpecular >= 0;
    s.lighting = !l.rhw && rs[D3DRENDERSTATE_LIGHTING] ? 1 : 0;
    s.colorVertex = rs[D3DRENDERSTATE_COLORVERTEX] ? 1 : 0;
    s.specularEnable = rs[D3DRENDERSTATE_SPECULARENABLE] ? 1 : 0;
    s.rangeFog = rs[D3DRENDERSTATE_RANGEFOGENABLE] ? 1 : 0;
    s.diffuseSrc = (uint8_t)rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE];
    s.ambientSrc = (uint8_t)rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE];
    s.specularSrc = (uint8_t)rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE];
    s.emissiveSrc = (uint8_t)rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE];
    memcpy(s.world, &world, 64); memcpy(s.view, &view, 64); memcpy(s.proj, &proj, 64);
    memcpy(s.texm[0], &texm[0], 64); memcpy(s.texm[1], &texm[1], 64);
    s.viewport = rd::Viewport{(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight, vp.dvMinZ, vp.dvMaxZ};
    if (!vp.dwWidth || !vp.dwHeight) s.viewport = rd::Viewport{};
    s.ambient = rs[D3DRENDERSTATE_AMBIENT];
    Col(material.diffuse, s.material.diffuse); Col(material.ambient, s.material.ambient);
    Col(material.specular, s.material.specular); Col(material.emissive, s.material.emissive);
    s.material.power = material.power;
    s.numLights = 0;
    if (s.lighting) {
        for (size_t i = 0; i < lights.size() && s.numLights < rd::kMaxLights; i++) {
            const LightSlot& ls = lights[i];
            if (!ls.on) continue;
            const D3DLIGHT7& d = ls.l;
            rd::Light& o = s.lights[s.numLights++];
            o.type = d.dltType;
            Col(d.dcvDiffuse, o.diffuse); Col(d.dcvSpecular, o.specular); Col(d.dcvAmbient, o.ambient);
            o.pos[0] = d.dvPosition.x; o.pos[1] = d.dvPosition.y; o.pos[2] = d.dvPosition.z;
            o.dir[0] = d.dvDirection.x; o.dir[1] = d.dvDirection.y; o.dir[2] = d.dvDirection.z;
            o.range = d.dvRange; o.falloff = d.dvFalloff;
            o.att0 = d.dvAttenuation0; o.att1 = d.dvAttenuation1; o.att2 = d.dvAttenuation2;
            o.theta = d.dvTheta; o.phi = d.dvPhi;
        }
        size_t on = 0;
        for (auto& ls : lights) on += ls.on;
        if (on > (size_t)rd::kMaxLights) LOG_ONCE("more than %d lights enabled (%u); extra lights ignored", rd::kMaxLights, (unsigned)on);
    }
    s.fog = rs[D3DRENDERSTATE_FOGENABLE] ? 1 : 0;
    s.fogTable = (uint8_t)rs[D3DRENDERSTATE_FOGTABLEMODE];
    s.fogVertex = (uint8_t)rs[D3DRENDERSTATE_FOGVERTEXMODE];
    s.fogStart = F(rs[D3DRENDERSTATE_FOGSTART]); s.fogEnd = F(rs[D3DRENDERSTATE_FOGEND]); s.fogDensity = F(rs[D3DRENDERSTATE_FOGDENSITY]);
    s.fogColor = rs[D3DRENDERSTATE_FOGCOLOR];
    if (s.fog) WorldFrameGameFog(&s.fogStart, &s.fogEnd, &s.fogColor);

    bool enabled = true;
    for (int i = 0; i < 2; i++) {
        rd::Stage& st = s.stage[i];
        enabled = enabled && tss[i][D3DTSS_COLOROP] != D3DTOP_DISABLE;
        st.colorOp = enabled ? (uint8_t)tss[i][D3DTSS_COLOROP] : (uint8_t)D3DTOP_DISABLE;
        st.colorArg1 = (uint8_t)tss[i][D3DTSS_COLORARG1]; st.colorArg2 = (uint8_t)tss[i][D3DTSS_COLORARG2];
        st.alphaOp = enabled ? (uint8_t)tss[i][D3DTSS_ALPHAOP] : (uint8_t)D3DTOP_DISABLE;
        st.alphaArg1 = (uint8_t)tss[i][D3DTSS_ALPHAARG1]; st.alphaArg2 = (uint8_t)tss[i][D3DTSS_ALPHAARG2];
        DWORD tci = tss[i][D3DTSS_TEXCOORDINDEX];
        if ((tci & 0xFFFF) > 1) { LOG_ONCE("texture coordinate set %lu used (only sets 0-1 supported)", tci & 0xFFFF); tci &= ~0xFFFFu; }
        st.texCoordIndex = tci;
        st.ttf = tss[i][D3DTSS_TEXTURETRANSFORMFLAGS];
        Surface* t = enabled ? tex[i] : nullptr;
        s.tex[i] = t ? t->GpuTexture() : nullptr;
        rd::Sampler& sm = s.samp[i];
        sm.addrU = (uint8_t)tss[i][D3DTSS_ADDRESSU]; sm.addrV = (uint8_t)tss[i][D3DTSS_ADDRESSV];
        sm.mag = (uint8_t)tss[i][D3DTSS_MAGFILTER]; sm.min = (uint8_t)tss[i][D3DTSS_MINFILTER]; sm.mip = (uint8_t)tss[i][D3DTSS_MIPFILTER];
        sm.maxAniso = (uint8_t)std::min<DWORD>(16, std::max<DWORD>(1, tss[i][D3DTSS_MAXANISOTROPY]));
        if (t && t->root->chain.empty()) sm.mip = D3DTFP_NONE;
    }
    s.alphaFunc = rs[D3DRENDERSTATE_ALPHATESTENABLE] ? (uint8_t)rs[D3DRENDERSTATE_ALPHAFUNC] : 0;
    s.alphaRef = (uint8_t)rs[D3DRENDERSTATE_ALPHAREF];
    s.tfactor = rs[D3DRENDERSTATE_TEXTUREFACTOR];
}

// ---------------------------------------------------------------- draws
HRESULT Device7::DrawImpl(D3DPRIMITIVETYPE pt, DWORD fvf, const uint8_t* v, DWORD nv, const WORD* index, DWORD ni) {
    if (DrawOriginsOn() && NoteDrawOrigin(fvf, (int)pt)) return D3D_OK;   // [Debug] DrawOrigins drop mode
    if (const void* cm = CurrentModel()) {   // Phase 1D: the light state of a model's draws (first unblended one)
        const bool blends = rs[D3DRENDERSTATE_ALPHABLENDENABLE] &&
                            !(rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ZERO);
        if (!blends) {
            VobLight ml[kG2MaxVobLights];
            uint32_t n = 0;
            for (size_t i = 0; i < lights.size() && n < kG2MaxVobLights; ++i) {
                if (!lights[i].on) continue;
                const D3DLIGHT7& l = lights[i].l;
                VobLight& o = ml[n++];
                o.type = (uint32_t)l.dltType;
                o.color[0] = l.dcvDiffuse.r; o.color[1] = l.dcvDiffuse.g; o.color[2] = l.dcvDiffuse.b;
                o.pos[0] = l.dvPosition.x; o.pos[1] = l.dvPosition.y; o.pos[2] = l.dvPosition.z;
                o.dir[0] = l.dvDirection.x; o.dir[1] = l.dvDirection.y; o.dir[2] = l.dvDirection.z;
                o.range = l.dvRange;
                o.att[0] = l.dvAttenuation0; o.att[1] = l.dvAttenuation1; o.att[2] = l.dvAttenuation2;
            }
            ModelFrameNoteLights(cm, rs[D3DRENDERSTATE_AMBIENT], ml, n);
        }
    }
    if (const void* cm = CurrentModel()) {   // Phase 1D: g2render drew this model into this frame - not again
        const bool blends = rs[D3DRENDERSTATE_ALPHABLENDENABLE] &&
                            !(rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ZERO);
        if (blends && tss[0][D3DTSS_TEXCOORDINDEX] == D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR && WorldFrameDropModelShine(cm)) return D3D_OK;
        const bool drop = WorldFrameDropModelDraw(cm, tex[0] ? (const void*)tex[0]->S7() : nullptr, blends);
        if (LightDumpActive()) {   // snapshot: where each model is on screen and who drew it (tools/imgdiff.py --models)
            float wvp[16], box[4];
            const float* a = &world._11; const float* b = &view._11; const float* c = &proj._11;
            float wv[16];
            for (int i = 0; i < 4; i++)
                for (int j = 0; j < 4; j++)
                    wv[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
            for (int i = 0; i < 4; i++)
                for (int j = 0; j < 4; j++)
                    wvp[i * 4 + j] = wv[i * 4] * c[j] + wv[i * 4 + 1] * c[4 + j] + wv[i * 4 + 2] * c[8 + j] + wv[i * 4 + 3] * c[12 + j];
            const float vpf[4] = {(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight};
            if (vp.dwWidth && DrawScreenBox(v, fvf, nv, wvp, vpf, box)) {
                char row[160];
                snprintf(row, sizeof(row), "#model,%p,%s,%s,%.0f,%.0f,%.0f,%.0f", cm, ModelFrameName(cm),
                         drop ? "g2render" : blends ? "game-blend" : "game", box[0], box[1], box[2], box[3]);
                LightDumpLine(row);
            }
        }
        if (!drop && !blends && Probe1EEnabled()) {   // Phase 1E Task 1: which model draws stay with the game
            bool ident = true;
            const float* w = &world._11;
            for (int i = 0; i < 16 && ident; ++i) ident = w[i] == ((i % 5) == 0 ? 1.0f : 0.0f);
            Probe1EModelKept(cm, ModelFrameName(cm), tex[0] ? (const void*)tex[0]->S7() : nullptr, fvf, nv, ident);
        }
        if (drop) return D3D_OK;
    }
    if (CurrentStaticVisual()) {   // Phase 1C Task 1: draws issued by a static-mesh visual's render
        const bool blends = rs[D3DRENDERSTATE_ALPHABLENDENABLE] &&
                            !(rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ZERO);
        VobProbeNoteDraw(fvf, blends);
        if (Probe1EEnabled() && !blends) {   // Phase 1E Task 1
            const float vpf[4] = {(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight};
            Probe1EStaticDraw(CurrentStaticVob(), CurrentStaticVisual(), fvf, v, nv, &world._11,
                              CurrentDrawPhase() == DrawPhase::Bsp && WorldFrameInWorldBsp(), vpf, &proj._11);
        }
        // see-through draws of the usual kind (fading objects, glass): opacity = TFACTOR's alpha
        const bool seeThrough = blends && rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_SRCALPHA && rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_INVSRCALPHA &&
                                tss[0][D3DTSS_ALPHAARG2] == D3DTA_TFACTOR &&
                                (tss[0][D3DTSS_ALPHAOP] == D3DTOP_SELECTARG2 || tss[0][D3DTSS_ALPHAOP] == D3DTOP_MODULATE);
        const bool shine = blends && tss[0][D3DTSS_TEXCOORDINDEX] == D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR;
        if (shine && fvf == 0x112 && VobFrameEnabled() && WorldFrameDropVobShine(CurrentStaticVob(), CurrentStaticVisual())) return D3D_OK;
        if ((!blends || (seeThrough && !shine)) && fvf == 0x112 && WorldFrameEnabled() && VobFrameEnabled()) {   // Phase 1C: an instance for g2render
            ProfileScope prof(kProfVobNote);
            VobDraw vd = {};
            vd.vob = CurrentStaticVob();
            vd.visual = CurrentStaticVisual();
            vd.worldPass = CurrentDrawPhase() == DrawPhase::Bsp && WorldFrameInWorldBsp();
            // Phase 1E: the late poly flush after the world's BSP (fading trees, ferns, bushes) - world vobs too
            UINT screenW = 0, screenH = 0;
            rd::GetRTSize(screenW, screenH);
            if (!vd.worldPass && CurrentDrawPhase() == DrawPhase::Flush && (WorldFrameAfterWorldBsp() || WorldFrameLevelShown()) && PreviewIsWorldView(vp.dwWidth, screenW))
                vd.worldPass = true;
            if (!vd.worldPass && Probe1EEnabled() && PreviewIsWorldView(vp.dwWidth, screenW)) {   // diagnostics: world objects outside the world pass
                static std::set<const void*> seen;
                if (seen.size() < 200 && seen.insert(vd.visual).second)
                    Log("probe1e: outside-pass draw visual %p vob %p phase %d inWorldBsp %d lastComposited %d viewport %lux%lu",
                        vd.visual, vd.vob, (int)CurrentDrawPhase(), WorldFrameInWorldBsp() ? 1 : 0,
                        WorldFrameLastComposited() ? 1 : 0, vp.dwWidth, vp.dwHeight);
            }
            vd.blended = blends;
            vd.surface = tex[0] ? (const void*)tex[0]->S7() : nullptr;
            vd.transparency = blends ? 1.0f - (rs[D3DRENDERSTATE_TEXTUREFACTOR] >> 24) / 255.0f : 0.0f;
            memcpy(vd.world, &world, sizeof(vd.world));
            float place[16];
            if (!vd.worldPass && MeshIsMorph(vd.visual)) {   // an item picture of a bow: its place is in its corners (in the world: VobFrameNote); unknown, the game's drawing stays
                if (MorphPlace(vd.visual, v, 32, nv, place)) memcpy(vd.world, place, sizeof(vd.world));
                else vd.visual = nullptr;
            }
            vd.ambient = rs[D3DRENDERSTATE_AMBIENT];
            for (size_t i = 0; i < lights.size() && vd.numLights < kG2MaxVobLights; ++i) {
                if (!lights[i].on) continue;
                const D3DLIGHT7& l = lights[i].l;
                VobLight& o = vd.lights[vd.numLights++];
                o.type = (uint32_t)l.dltType;
                o.color[0] = l.dcvDiffuse.r; o.color[1] = l.dcvDiffuse.g; o.color[2] = l.dcvDiffuse.b;
                o.pos[0] = l.dvPosition.x; o.pos[1] = l.dvPosition.y; o.pos[2] = l.dvPosition.z;
                o.dir[0] = l.dvDirection.x; o.dir[1] = l.dvDirection.y; o.dir[2] = l.dvDirection.z;
                o.range = l.dvRange;
                o.att[0] = l.dvAttenuation0; o.att[1] = l.dvAttenuation1; o.att[2] = l.dvAttenuation2;
            }
            VobFrameNote(vd);
            if (!blends && PreviewFrameEnabled() && rd::WorldPreview()) {   // Phase 1E: an inventory / chest / trade item g2render drew into its atlas cell
                const float vpf[4] = {(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight};
                PreviewQuad q;
                const PreviewAction a = PreviewFrameNote(vd, &proj._11, vpf, &q);
                if (a == PreviewAction::Quad) {
                    const RECT sr = {q.src[0], q.src[1], q.src[2], q.src[3]}, dr = {q.dst[0], q.dst[1], q.dst[2], q.dst[3]};
                    rd::BlitPremultiplied(rd::WorldPreview(), sr, dr);
                    return D3D_OK;
                }
                if (a == PreviewAction::Drop) return D3D_OK;
            }
            // g2render drew this vob (last frame's instance) into this frame's world: the stream must not draw it again
            if (WorldFrameDropVobDraw(vd.vob, vd.visual, tex[0] ? (const void*)tex[0]->S7() : nullptr)) return D3D_OK;
        }
        if (LightDumpActive()) {
            char row[1024];
            int n = snprintf(row, sizeof(row),
                             "#vob,%p,%p,fvf %lX,verts %lu,blend %d,alphatest %lu ref %lu,lighting %lu,ambient %08lX,"
                             "mat diffuse %.3f %.3f %.3f ambient %.3f %.3f %.3f emissive %.3f %.3f %.3f,world row3 %.1f %.1f %.1f,tex %p",
                             CurrentStaticVob(), CurrentStaticVisual(), fvf, nv, blends ? 1 : 0, rs[D3DRENDERSTATE_ALPHATESTENABLE],
                             rs[D3DRENDERSTATE_ALPHAREF], rs[D3DRENDERSTATE_LIGHTING], rs[D3DRENDERSTATE_AMBIENT], material.diffuse.r,
                             material.diffuse.g, material.diffuse.b, material.ambient.r, material.ambient.g, material.ambient.b,
                             material.emissive.r, material.emissive.g, material.emissive.b, world._41, world._42, world._43, (void*)tex[0]);
            for (size_t i = 0; i < lights.size() && n > 0 && n < (int)sizeof(row) - 160; ++i) {
                if (!lights[i].on) continue;
                const D3DLIGHT7& l = lights[i].l;
                n += snprintf(row + n, sizeof(row) - n, ",light %u type %d diffuse %.3f %.3f %.3f pos %.1f %.1f %.1f dir %.2f %.2f %.2f range %.1f att %.4f %.6f %.8f",
                              (unsigned)i, (int)l.dltType, l.dcvDiffuse.r, l.dcvDiffuse.g, l.dcvDiffuse.b, l.dvPosition.x, l.dvPosition.y,
                              l.dvPosition.z, l.dvDirection.x, l.dvDirection.y, l.dvDirection.z, l.dvRange, l.dvAttenuation0,
                              l.dvAttenuation1, l.dvAttenuation2);
            }
            LightDumpLine(row);
        }
    }
    if (WorldFrameEnabled() && fvf == 0x252 && CurrentDrawPhase() == DrawPhase::Bsp && !CurrentModel() && !CurrentStaticVisual()) {
        WorldDrawInfo wd = {};
        wd.fvf = fvf;
        wd.inBsp = true;
        if (WorldFrameOnDraw(wd)) return D3D_OK;
    }
    if (WorldFrameEnabled() && fvf == 0x252 && CurrentDrawPhase() == DrawPhase::Flush && !CurrentModel() && !CurrentStaticVisual()) {
        WorldDrawInfo wd = {};   // Phase 1F: water, and solid polygons that shine
        wd.fvf = fvf;
        wd.blend = rs[D3DRENDERSTATE_ALPHABLENDENABLE] != 0;
        wd.onTop = rs[D3DRENDERSTATE_ZFUNC] == D3DCMP_LESSEQUAL && !rs[D3DRENDERSTATE_ZWRITEENABLE] && tss[0][D3DTSS_TEXTURETRANSFORMFLAGS];
        wd.srcBlend = rs[D3DRENDERSTATE_SRCBLEND];
        wd.dstBlend = rs[D3DRENDERSTATE_DESTBLEND];
        wd.waterTex = WorldIsWaterSurface(tex[0]);
        if (WorldFrameOnDraw(wd)) return D3D_OK;
        static bool kept = false;
        if (!kept && WorldFrameLastComposited() && wd.blend && !wd.waterTex && wd.srcBlend == 5) { kept = true; Log("world: late see-through polygons that are not water stay with the game"); }
    }
    if (WorldFrameEnabled() && (fvf == 0x142 || fvf == 0x242) && CurrentDrawPhase() == DrawPhase::Bsp) {
        // [World] Source=engine: the static world comes from g2render (composited at the first such draw)
        WorldDrawInfo wd = {};
        wd.fvf = fvf;
        wd.blend = rs[D3DRENDERSTATE_ALPHABLENDENABLE] != 0;
        wd.srcBlend = rs[D3DRENDERSTATE_SRCBLEND];
        wd.dstBlend = rs[D3DRENDERSTATE_DESTBLEND];
        wd.alphaRef = rs[D3DRENDERSTATE_ALPHATESTENABLE] ? rs[D3DRENDERSTATE_ALPHAREF] & 255 : 0;
        const bool blends = wd.blend && !(wd.srcBlend == D3DBLEND_ONE && wd.dstBlend == D3DBLEND_ZERO);
        wd.inBsp = true;
        const float* a = &world._11; const float* b = &view._11;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                wd.worldView[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
        memcpy(wd.proj, &proj, 64);
        if (vp.dwWidth && vp.dwHeight) {
            const float v6[6] = {(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight, vp.dvMinZ, vp.dvMaxZ};
            memcpy(wd.viewport, v6, sizeof(v6));
        }
        wd.fog.enabled = rs[D3DRENDERSTATE_FOGENABLE] &&
                         (rs[D3DRENDERSTATE_FOGTABLEMODE] == D3DFOG_LINEAR || rs[D3DRENDERSTATE_FOGVERTEXMODE] == D3DFOG_LINEAR);
        wd.fog.color = rs[D3DRENDERSTATE_FOGCOLOR];
        wd.fog.start = F(rs[D3DRENDERSTATE_FOGSTART]);
        wd.fog.end = F(rs[D3DRENDERSTATE_FOGEND]);
        wd.colorOp[0] = tss[0][D3DTSS_COLOROP];
        wd.colorOp[1] = tss[1][D3DTSS_COLOROP];
        wd.texCoordIndex[0] = tss[0][D3DTSS_TEXCOORDINDEX] & 0xFFFF;
        wd.texCoordIndex[1] = tss[1][D3DTSS_TEXCOORDINDEX] & 0xFFFF;
        if (!blends)   // what the engine lights these vertices with this frame (Task 6 light tables)
            LightSampleStream(v, fvf == 0x242 ? 32 : 24, nv, 12, fvf == 0x242);
        if (!blends && LightDiagWanted(fvf == 0x242)) {   // Task 7 diagnostics: how the engine draws the world
            char st[400];
            snprintf(st, sizeof(st),
                     "stage0 op %lu a1 %lu a2 %lu tci %lu tex %d aop %lu | stage1 op %lu a1 %lu a2 %lu tci %lu tex %d | lighting %lu "
                     "ambient %08lX colorvertex %lu diffusesrc %lu tfactor %08lX alphatest %lu ref %lu",
                     tss[0][D3DTSS_COLOROP], tss[0][D3DTSS_COLORARG1], tss[0][D3DTSS_COLORARG2], tss[0][D3DTSS_TEXCOORDINDEX], tex[0] != nullptr,
                     tss[0][D3DTSS_ALPHAOP], tss[1][D3DTSS_COLOROP], tss[1][D3DTSS_COLORARG1], tss[1][D3DTSS_COLORARG2],
                     tss[1][D3DTSS_TEXCOORDINDEX], tex[1] != nullptr, rs[D3DRENDERSTATE_LIGHTING], rs[D3DRENDERSTATE_AMBIENT],
                     rs[D3DRENDERSTATE_COLORVERTEX], rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE], rs[D3DRENDERSTATE_TEXTUREFACTOR],
                     rs[D3DRENDERSTATE_ALPHATESTENABLE], rs[D3DRENDERSTATE_ALPHAREF]);
            LightDiagLog(v, fvf == 0x242 ? 32 : 24, nv, fvf == 0x242, st);
        }
        if (LightDumpActive()) {   // Task 7 diagnostics: every world-format draw of the snapshot's stream frame
            char st[200];
            snprintf(st, sizeof(st), "fvf %lX blend %lu src %lu dst %lu alphatest %lu func %lu ref %lu zfunc %lu zwrite %lu tex %p",
                     fvf, rs[D3DRENDERSTATE_ALPHABLENDENABLE], rs[D3DRENDERSTATE_SRCBLEND], rs[D3DRENDERSTATE_DESTBLEND],
                     rs[D3DRENDERSTATE_ALPHATESTENABLE], rs[D3DRENDERSTATE_ALPHAFUNC], rs[D3DRENDERSTATE_ALPHAREF],
                     rs[D3DRENDERSTATE_ZFUNC], rs[D3DRENDERSTATE_ZWRITEENABLE], (void*)tex[0]);
            LightDumpDraw(v, fvf == 0x242 ? 32 : 24, nv, st);
        }
        bool taken;
        { ProfileScope prof(kProfWorldDraw); taken = WorldFrameOnDraw(wd); }
        if (taken) return D3D_OK;
    }
    if (!v || !nv) return D3D_OK;
    const bool fall = fvf == 0x142 && rs[D3DRENDERSTATE_ALPHABLENDENABLE] && tex[0] && CurrentDrawPhase() == DrawPhase::Flush && !CurrentModel() &&
                      !CurrentStaticVisual() && WorldFrameIsFall(fvf, WorldIsWaterSurface(tex[0], true));
    if (fall && WorldFrameLastComposited()) return D3D_OK;
    if (!fall && (fvf == 0x144 || fvf == 0x142) && pt == D3DPT_TRIANGLELIST && EffectFrameEnabled() && CurrentDrawPhase() == DrawPhase::Flush &&
        !CurrentModel() && !CurrentStaticVisual()) {   // Phase 1H: particles, decals, trails, see-through level polygons
        EffectInput e = {v, (uint32_t)fvf, nv, index, ni};
        const float* a = &world._11; const float* b = &view._11;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                e.worldView[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
        if ((tss[0][D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) == D3DTTFF_COUNT2 && fvf == 0x142) e.texMatrix = &texm[0]._11;
        e.texId = tex[0] ? (uint32_t)(uintptr_t)tex[0]->S7() | 1 : 0;
        e.blend = rs[D3DRENDERSTATE_ALPHABLENDENABLE]; e.srcBlend = rs[D3DRENDERSTATE_SRCBLEND]; e.dstBlend = rs[D3DRENDERSTATE_DESTBLEND];
        e.zEnable = rs[D3DRENDERSTATE_ZENABLE]; e.zFunc = rs[D3DRENDERSTATE_ZFUNC]; e.zWrite = rs[D3DRENDERSTATE_ZWRITEENABLE];
        e.alphaTest = rs[D3DRENDERSTATE_ALPHATESTENABLE]; e.fog = rs[D3DRENDERSTATE_FOGENABLE]; e.cull = rs[D3DRENDERSTATE_CULLMODE];
        e.op[0] = tss[0][D3DTSS_COLOROP]; e.arg1[0] = tss[0][D3DTSS_COLORARG1]; e.arg2[0] = tss[0][D3DTSS_COLORARG2];
        e.op[1] = tss[0][D3DTSS_ALPHAOP]; e.arg1[1] = tss[0][D3DTSS_ALPHAARG1]; e.arg2[1] = tss[0][D3DTSS_ALPHAARG2];
        e.nextOp = tss[1][D3DTSS_COLOROP]; e.factor = rs[D3DRENDERSTATE_TEXTUREFACTOR];
        const float vpf[4] = {(float)vp.dwX, (float)vp.dwY, (float)vp.dwWidth, (float)vp.dwHeight};
        if (WorldFrameEffect(e, vpf) || WorldFrameWaterSheet(e, vpf)) return D3D_OK;
    }
    if (Probe1EEnabled() && rs[D3DRENDERSTATE_ZFUNC] != D3DCMP_ALWAYS && !CurrentModel() && !CurrentStaticVisual()) {   // Phase 1H probe: the late pass's effects
        DDSURFACEDESC2 sd = {};
        sd.dwSize = sizeof(sd);
        if (tex[0]) tex[0]->S7()->GetSurfaceDesc(&sd);
        char key[260];
        snprintf(key, sizeof(key), "fvf %lX phase %d after %d prim %d index %d blend %lu %lu/%lu z %lu func %lu write %lu fog %lu tex %lux%lu op %lu %lu %lu a %lu %lu %lu s1 %lu alphatest %lu ttf %lu cull %lu light %lu tfactor %d",
                 fvf, (int)CurrentDrawPhase(), WorldFrameAfterWorldBsp(), (int)pt, index != nullptr, rs[D3DRENDERSTATE_ALPHABLENDENABLE], rs[D3DRENDERSTATE_SRCBLEND],
                 rs[D3DRENDERSTATE_DESTBLEND], rs[D3DRENDERSTATE_ZENABLE], rs[D3DRENDERSTATE_ZFUNC], rs[D3DRENDERSTATE_ZWRITEENABLE], rs[D3DRENDERSTATE_FOGENABLE],
                 tex[0] ? sd.dwWidth : 0, tex[0] ? sd.dwHeight : 0, tss[0][D3DTSS_COLOROP], tss[0][D3DTSS_COLORARG1], tss[0][D3DTSS_COLORARG2],
                 tss[0][D3DTSS_ALPHAOP], tss[0][D3DTSS_ALPHAARG1], tss[0][D3DTSS_ALPHAARG2], tss[1][D3DTSS_COLOROP], rs[D3DRENDERSTATE_ALPHATESTENABLE],
                 tss[0][D3DTSS_TEXTURETRANSFORMFLAGS], rs[D3DRENDERSTATE_CULLMODE], rs[D3DRENDERSTATE_LIGHTING], tss[0][D3DTSS_ALPHAARG1] == 3 || tss[0][D3DTSS_COLORARG1] == 3);
        Probe1EEffect(key, v, nv, &world._11, &view._11);
    }
    if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW) {   // Phase 1E census: a 3D draw the stream still makes
        const bool blends = rs[D3DRENDERSTATE_ALPHABLENDENABLE] &&
                            !(rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ZERO);
        const GameDraw kind = CurrentModel() ? GameDraw::Model
                              : CurrentStaticVisual() ? (blends ? GameDraw::ObjectBlend : GameDraw::Object)
                              : (fvf == 0x142 || fvf == 0x242) && CurrentDrawPhase() == DrawPhase::Bsp ? (blends ? GameDraw::WorldBlend : GameDraw::World)
                              : GameDraw::Other3D;
        if (WorldFrameNoteGameDraw(kind) && Probe1EEnabled()) {
            char name[96] = {};
            if (CurrentModel()) snprintf(name, sizeof(name), "%s", ModelFrameName(CurrentModel()));
            else if (CurrentStaticVisual()) ReadZString((const uint8_t*)CurrentStaticVisual() + 0x10, name, sizeof(name));
            CensusDraw cd = {kind == GameDraw::Model ? "model" : CurrentStaticVisual() ? "object"
                             : kind == GameDraw::Other3D ? "other" : "world", name, (uint32_t)fvf, (uint32_t)pt, nv,
                             blends ? rs[D3DRENDERSTATE_SRCBLEND] : 0, blends ? rs[D3DRENDERSTATE_DESTBLEND] : 0,
                             rs[D3DRENDERSTATE_ZWRITEENABLE], (uint32_t)CurrentDrawPhase(), 0, 0, material.diffuse.a};
            if (tex[0]) {
                DDSURFACEDESC2 sd = {};
                sd.dwSize = sizeof(sd);
                if (SUCCEEDED(tex[0]->S7()->GetSurfaceDesc(&sd))) { cd.texW = sd.dwWidth; cd.texH = sd.dwHeight; }
            }
            if (CensusNote(cd)) {
                char what[200];
                if (CurrentStaticVisual() && (tss[0][D3DTSS_TEXCOORDINDEX] >> 16)) {   // a shine pass: which material asks for it
                    ProgMeshView pv;
                    if (ReadProgMesh(CurrentStaticVisual(), &pv))
                        for (uint32_t s = 0; s < pv.numSub; ++s) {
                            uint32_t w[16] = {};
                            char mn[64] = {};
                            Probe1ECopy(w, (const uint8_t*)pv.sub[s].material + 0x68, sizeof(w));
                            ReadZString((const uint8_t*)pv.sub[s].material + 0x10, mn, sizeof(mn));
                            Log("census shine %s part %u material %s, +68: %08X %08X flags %08X func %08X | %08X %08X %08X %08X | %08X %08X %08X %08X", name,
                                s, mn, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
                        }
                }
                Log("census state %s %s tci %08lX, transform %lu, blend %u/%u: alpha op %lu a1 %lu a2 %lu, stage1 color %lu alpha %lu, tfactor %08lX, alphatest %lu func %lu ref %lu, lighting %lu, zfunc %lu, cull %lu, zbias %lu",
                    cd.kind, name, tss[0][D3DTSS_TEXCOORDINDEX], tss[0][D3DTSS_TEXTURETRANSFORMFLAGS], cd.srcBlend, cd.dstBlend, tss[0][D3DTSS_ALPHAOP], tss[0][D3DTSS_ALPHAARG1], tss[0][D3DTSS_ALPHAARG2],
                    tss[1][D3DTSS_COLOROP], tss[1][D3DTSS_ALPHAOP], rs[D3DRENDERSTATE_TEXTUREFACTOR], rs[D3DRENDERSTATE_ALPHATESTENABLE],
                    rs[D3DRENDERSTATE_ALPHAFUNC], rs[D3DRENDERSTATE_ALPHAREF], rs[D3DRENDERSTATE_LIGHTING], rs[D3DRENDERSTATE_ZFUNC],
                    rs[D3DRENDERSTATE_CULLMODE], rs[D3DRENDERSTATE_ZBIAS]);
                snprintf(what, sizeof(what), "census draw %s %s fvf %X blend %u/%u tex %ux%u", cd.kind, name, cd.fvf, cd.srcBlend, cd.dstBlend, cd.texW, cd.texH);
                LogGameCallers(what);
            }
        }
    }
    FvfLayout l;
    if (!DecodeFvf(fvf, l)) { LOG_ONCE("draw with FVF 0x%lX (no position) skipped", fvf); return DDERR_INVALIDPARAMS; }
    DWORD count = index ? ni : nv;
    bool list = pt == D3DPT_TRIANGLELIST || pt == D3DPT_LINELIST || pt == D3DPT_POINTLIST;
    if (!list && !index && nv > 65536) { LOG_ONCE("non-list draw with %lu vertices skipped", nv); return D3D_OK; }

    verts.resize(nv);
    for (DWORD i = 0; i < nv; i++) FetchVertex(l, v + (size_t)i * l.stride, verts[i]);

    idx.clear();
    auto at = [&](DWORD k) -> uint16_t { DWORD i = index ? index[k] : k; return (uint16_t)(i < nv ? i : 0); };
    uint8_t topo = rd::TOPO_TRI;
    switch (pt) {
    case D3DPT_TRIANGLELIST:
        if (index) for (DWORD k = 0; k + 2 < count; k += 3) { idx.push_back(at(k)); idx.push_back(at(k + 1)); idx.push_back(at(k + 2)); }
        break;
    case D3DPT_TRIANGLEFAN:
        for (DWORD k = 2; k < count; k++) { idx.push_back(at(0)); idx.push_back(at(k - 1)); idx.push_back(at(k)); }
        break;
    case D3DPT_TRIANGLESTRIP:
        for (DWORD k = 2; k < count; k++) {
            if (k & 1) { idx.push_back(at(k - 1)); idx.push_back(at(k - 2)); idx.push_back(at(k)); }
            else { idx.push_back(at(k - 2)); idx.push_back(at(k - 1)); idx.push_back(at(k)); }
        }
        break;
    case D3DPT_LINELIST:
        topo = rd::TOPO_LINE;
        if (index) for (DWORD k = 0; k + 1 < count; k += 2) { idx.push_back(at(k)); idx.push_back(at(k + 1)); }
        break;
    case D3DPT_LINESTRIP:
        topo = rd::TOPO_LINE;
        for (DWORD k = 1; k < count; k++) { idx.push_back(at(k - 1)); idx.push_back(at(k)); }
        break;
    case D3DPT_POINTLIST:
        topo = rd::TOPO_POINT;
        if (index) for (DWORD k = 0; k < count; k++) idx.push_back(at(k));
        break;
    default:
        return DDERR_INVALIDPARAMS;
    }
    BuildState(state, l);
    state.topo = topo;
    if (idx.empty()) {
        if (!list || index) return D3D_OK;   // fewer vertices than one primitive
        DWORD per = pt == D3DPT_TRIANGLELIST ? 3 : pt == D3DPT_LINELIST ? 2 : 1;
        UINT n = (UINT)(nv - nv % per);
        if (n) rd::Draw(state, verts.data(), n, nullptr, 0);
    } else {
        rd::Draw(state, verts.data(), nv, idx.data(), (UINT)idx.size());
    }
    return D3D_OK;
}

HRESULT Device7::DrawPrimitive(D3DPRIMITIVETYPE pt, DWORD fvf, LPVOID v, DWORD nv, DWORD) {
    return DrawImpl(pt, fvf, (const uint8_t*)v, nv, nullptr, 0);
}
HRESULT Device7::DrawIndexedPrimitive(D3DPRIMITIVETYPE pt, DWORD fvf, LPVOID v, DWORD nv, LPWORD i, DWORD ni, DWORD) {
    if (!i) return DDERR_INVALIDPARAMS;
    return DrawImpl(pt, fvf, (const uint8_t*)v, nv, i, ni);
}
HRESULT Device7::DrawPrimitiveVB(D3DPRIMITIVETYPE pt, LPDIRECT3DVERTEXBUFFER7 vbp, DWORD start, DWORD nv, DWORD) {
    VertexBuffer7* vb = VertexBuffer7::From(vbp);
    if (!vb || (size_t)start + nv > vb->desc.dwNumVertices) return DDERR_INVALIDPARAMS;
    return DrawImpl(pt, vb->desc.dwFVF, vb->mem.data() + (size_t)start * vb->layout.stride, nv, nullptr, 0);
}
HRESULT Device7::DrawIndexedPrimitiveVB(D3DPRIMITIVETYPE pt, LPDIRECT3DVERTEXBUFFER7 vbp, DWORD start, DWORD nv, LPWORD i, DWORD ni, DWORD) {
    VertexBuffer7* vb = VertexBuffer7::From(vbp);
    if (!vb || !i || (size_t)start + nv > vb->desc.dwNumVertices) return DDERR_INVALIDPARAMS;
    return DrawImpl(pt, vb->desc.dwFVF, vb->mem.data() + (size_t)start * vb->layout.stride, nv, i, ni);
}
