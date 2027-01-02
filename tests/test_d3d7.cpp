// Tests for our DirectDraw 7 / Direct3D 7 objects on the rd backend (hidden window, nothing is shown or focused).
#include <windows.h>
#include <psapi.h>
#include "common.h"
#include "d3d7/ddraw7.h"
#include "d3d7/d3d7.h"
#include "d3d7/fvf.h"
#include "d3d7/exports7.h"
#include "snapshot.h"
#include "gog_snapshot.h"
#include "d3d7/video_scale.h"
#include "iat.h"
#include "focus_guard.h"
#include <string>
#include "rd/renderer.h"
#include <stdio.h>
#include <string.h>
#include <vector>

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_failed; } } while (0)
// The back buffer is X8R8G8B8: alpha is undefined, compare colour only.
#define CHECKPX(x, y, v) do { uint32_t _p = Pixel(x, y); if ((_p & 0xFFFFFF) != ((v) & 0xFFFFFF)) { printf("  FAIL %s:%d: Pixel(%d,%d) = %08X, want %08X\n", __FILE__, __LINE__, x, y, _p, (uint32_t)(v)); ++g_failed; } } while (0)
#define RUN(t) do { printf("%s\n", #t); t(); } while (0)

static HWND g_hwnd;
static IDirectDraw7* g_dd;
static IDirectDrawSurface7* g_primary;
static IDirectDrawSurface7* g_back;
static const DWORD W = 64, H = 64;

static HWND MakeWindow() {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "d3d7_test";
    RegisterClassA(&wc);
    return CreateWindowA("d3d7_test", "d3d7_test", WS_OVERLAPPEDWINDOW, 0, 0, W, H, nullptr, nullptr, wc.hInstance, nullptr);
}

static uint32_t Pixel(int x, int y) {
    std::vector<uint32_t> px;
    RECT r = {(LONG)x, (LONG)y, (LONG)x + 1, (LONG)y + 1};
    return rd::ReadRT(r, px) && !px.empty() ? px[0] : 0xDEADBEEF;
}

static IDirectDrawSurface7* MakeSurface(DWORD caps, DWORD w, DWORD h, DWORD bpp, DWORD r, DWORD g, DWORD b, DWORD a,
                                        DWORD fourcc = 0, DWORD mips = 0) {
    DDSURFACEDESC2 d = {};
    d.dwSize = sizeof(d);
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | (mips ? DDSD_MIPMAPCOUNT : 0);
    d.dwWidth = w; d.dwHeight = h; d.dwMipMapCount = mips;
    d.ddsCaps.dwCaps = caps;
    d.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
    if (fourcc) { d.ddpfPixelFormat.dwFlags = DDPF_FOURCC; d.ddpfPixelFormat.dwFourCC = fourcc; }
    else {
        d.ddpfPixelFormat.dwFlags = DDPF_RGB | (a ? DDPF_ALPHAPIXELS : 0);
        d.ddpfPixelFormat.dwRGBBitCount = bpp;
        d.ddpfPixelFormat.dwRBitMask = r; d.ddpfPixelFormat.dwGBitMask = g; d.ddpfPixelFormat.dwBBitMask = b;
        d.ddpfPixelFormat.dwRGBAlphaBitMask = a;
    }
    IDirectDrawSurface7* s = nullptr;
    HRESULT hr = g_dd->CreateSurface(&d, &s, nullptr);
    if (FAILED(hr)) printf("  CreateSurface failed %08lX\n", hr);
    return s;
}

static HRESULT WINAPI FindBack(IDirectDrawSurface7* s, DDSURFACEDESC2* d, void* ctx) {
    if (d->ddsCaps.dwCaps & DDSCAPS_BACKBUFFER) { *(IDirectDrawSurface7**)ctx = s; return DDENUMRET_CANCEL; }
    s->Release();
    return DDENUMRET_OK;
}

static void test_flip_chain() {
    CHECK(SUCCEEDED(CreateDDraw7(&g_dd)) && g_dd);
    CHECK(g_dd->SetCooperativeLevel(g_hwnd, DDSCL_NORMAL) == DD_OK);
    CHECK(g_dd->SetDisplayMode(W, H, 32, 0, 0) == DD_OK);
    DDSURFACEDESC2 d = {};
    d.dwSize = sizeof(d);
    d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    d.dwBackBufferCount = 1;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
    CHECK(g_dd->CreateSurface(&d, &g_primary, nullptr) == DD_OK && g_primary);
    // Gothic finds the back buffer through EnumAttachedSurfaces
    CHECK(g_primary->EnumAttachedSurfaces(&g_back, FindBack) == DD_OK && g_back);
    IDirectDrawSurface7* b2 = nullptr;
    DDSCAPS2 caps = {DDSCAPS_BACKBUFFER};
    CHECK(g_primary->GetAttachedSurface(&caps, &b2) == DD_OK && b2 == g_back);
    if (b2) b2->Release();
    DDSURFACEDESC2 bd = {}; bd.dwSize = sizeof(bd);
    CHECK(g_back->GetSurfaceDesc(&bd) == DD_OK && bd.dwWidth == W && bd.dwHeight == H && bd.ddpfPixelFormat.dwRGBBitCount == 32);
    CHECK(g_primary->Flip(nullptr, DDFLIP_WAIT) == DD_OK);
    CHECK(g_primary->IsLost() == DD_OK);
    // depth buffer attaches to the back buffer
    DDSURFACEDESC2 zd = {};
    zd.dwSize = sizeof(zd);
    zd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    zd.dwWidth = W; zd.dwHeight = H;
    zd.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    zd.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
    zd.ddpfPixelFormat.dwFlags = DDPF_ZBUFFER; zd.ddpfPixelFormat.dwZBufferBitDepth = 24; zd.ddpfPixelFormat.dwZBitMask = 0xFFFFFF;
    IDirectDrawSurface7* z = nullptr;
    CHECK(g_dd->CreateSurface(&zd, &z, nullptr) == DD_OK && z);
    CHECK(z && g_back->AddAttachedSurface(z) == DD_OK);
}

static void test_offscreen_lock_unlock_roundtrip() {
    IDirectDrawSurface7* s = MakeSurface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 16, 16, 32, 0xFF0000, 0xFF00, 0xFF, 0);
    CHECK(s != nullptr);
    if (!s) return;
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    CHECK(s->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr) == DD_OK);
    CHECK(d.lpSurface && d.lPitch >= 64);
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) ((uint32_t*)((uint8_t*)d.lpSurface + y * d.lPitch))[x] = y * 16 + x;
    CHECK(s->Unlock(nullptr) == DD_OK);
    DDSURFACEDESC2 r = {}; r.dwSize = sizeof(r);
    CHECK(s->Lock(nullptr, &r, DDLOCK_WAIT | DDLOCK_READONLY, nullptr) == DD_OK);
    bool same = true;
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) same &= ((uint32_t*)((uint8_t*)r.lpSurface + y * r.lPitch))[x] == (uint32_t)(y * 16 + x);
    CHECK(same);
    s->Unlock(nullptr);
    CHECK(s->Unlock(nullptr) == DDERR_NOTLOCKED);
    s->Release();
}

static void test_mip_chain_and_dxt_desc() {
    const DWORD dxt1 = MAKEFOURCC('D', 'X', 'T', '1');
    IDirectDrawSurface7* t = MakeSurface(DDSCAPS_TEXTURE | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX, 256, 256, 0, 0, 0, 0, 0, dxt1, 9);
    CHECK(t != nullptr);
    if (!t) return;
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    CHECK(t->GetSurfaceDesc(&d) == DD_OK && d.dwMipMapCount == 9 && d.ddpfPixelFormat.dwFourCC == dxt1);
    DDSURFACEDESC2 l = {}; l.dwSize = sizeof(l);
    CHECK(t->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr) == DD_OK);
    CHECK(l.lPitch == 64 * 8);   // one row of 4x4 blocks
    t->Unlock(nullptr);
    // walk the chain the way Gothic does: GetAttachedSurface(TEXTURE | MIPMAP)
    IDirectDrawSurface7* cur = t;
    cur->AddRef();
    DWORD expect = 128;
    int levels = 1;
    for (;;) {
        DDSCAPS2 c = {DDSCAPS_TEXTURE | DDSCAPS_MIPMAP};
        IDirectDrawSurface7* next = nullptr;
        if (cur->GetAttachedSurface(&c, &next) != DD_OK) break;
        DDSURFACEDESC2 nd = {}; nd.dwSize = sizeof(nd);
        next->GetSurfaceDesc(&nd);
        CHECK(nd.dwWidth == expect && nd.dwHeight == expect);
        expect = expect > 1 ? expect / 2 : 1;
        cur->Release();
        cur = next;
        ++levels;
    }
    cur->Release();
    CHECK(levels == 9);
    t->Release();
}

static void test_color_key_blt() {
    IDirectDrawSurface7* src = MakeSurface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 2, 1, 32, 0xFF0000, 0xFF00, 0xFF, 0);
    IDirectDrawSurface7* dst = MakeSurface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 2, 1, 32, 0xFF0000, 0xFF00, 0xFF, 0);
    if (!src || !dst) { CHECK(false); return; }
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    src->Lock(nullptr, &d, DDLOCK_WAIT, nullptr);
    ((uint32_t*)d.lpSurface)[0] = 0x00FF00FF; ((uint32_t*)d.lpSurface)[1] = 0x00112233;   // magenta = key
    src->Unlock(nullptr);
    dst->Lock(nullptr, &d, DDLOCK_WAIT, nullptr);
    ((uint32_t*)d.lpSurface)[0] = 0x00ABCDEF; ((uint32_t*)d.lpSurface)[1] = 0x00ABCDEF;
    dst->Unlock(nullptr);
    DDCOLORKEY ck = {0x00FF00FF, 0x00FF00FF};
    CHECK(src->SetColorKey(DDCKEY_SRCBLT, &ck) == DD_OK);
    CHECK(dst->BltFast(0, 0, src, nullptr, DDBLTFAST_SRCCOLORKEY | DDBLTFAST_WAIT) == DD_OK);
    dst->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_READONLY, nullptr);
    CHECK((((uint32_t*)d.lpSurface)[0] & 0xFFFFFF) == 0xABCDEF);   // keyed texel kept the destination
    CHECK((((uint32_t*)d.lpSurface)[1] & 0xFFFFFF) == 0x112233);
    dst->Unlock(nullptr);
    src->Release(); dst->Release();
}

// Review Focus 2: videos / loading screens: CPU-written surface, then Blt to the back buffer.
static void test_lock_write_blt_to_backbuffer() {
    IDirectDrawSurface7* s = MakeSurface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, W, H, 16, 0xF800, 0x07E0, 0x001F, 0);
    if (!s || !g_back) { CHECK(false); return; }
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    CHECK(s->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr) == DD_OK);
    for (DWORD y = 0; y < H; ++y) for (DWORD x = 0; x < W; ++x)
        ((uint16_t*)((uint8_t*)d.lpSurface + y * d.lPitch))[x] = x < W / 2 ? 0xF800 : 0x001F;   // red | blue
    s->Unlock(nullptr);
    CHECK(g_back->Blt(nullptr, s, nullptr, DDBLT_WAIT, nullptr) == DD_OK);
    CHECKPX(5, 30, 0xFFFF0000);
    CHECKPX(60, 30, 0xFF0000FF);
    // and a texture as the source (Gothic creates no offscreen surfaces)
    IDirectDrawSurface7* t = MakeSurface(DDSCAPS_TEXTURE, 4, 4, 16, 0xF800, 0x07E0, 0x001F, 0);
    if (!t) { CHECK(false); return; }
    t->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr);
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) ((uint16_t*)((uint8_t*)d.lpSurface + y * d.lPitch))[x] = 0x07E0;
    t->Unlock(nullptr);
    RECT dr = {0, 0, 32, 32};
    CHECK(g_back->Blt(&dr, t, nullptr, DDBLT_WAIT, nullptr) == DD_OK);
    CHECKPX(10, 10, 0xFF00FF00);
    CHECKPX(60, 30, 0xFF0000FF);
    s->Release(); t->Release();
}

// A DXT texture written through Lock reaches the GPU with the right colour.
static void test_dxt_texture_upload() {
    IDirectDrawSurface7* t = MakeSurface(DDSCAPS_TEXTURE, 4, 4, 0, 0, 0, 0, 0, MAKEFOURCC('D', 'X', 'T', '1'));
    if (!t) { CHECK(false); return; }
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    t->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr);
    const uint8_t block[8] = {0x1F, 0x00, 0x00, 0x00, 0, 0, 0, 0};   // colour0 = blue (565 0x001F)
    memcpy(d.lpSurface, block, 8);
    t->Unlock(nullptr);
    RECT dr = {0, 0, (LONG)W, (LONG)H};
    CHECK(g_back->Blt(&dr, t, nullptr, DDBLT_WAIT, nullptr) == DD_OK);
    CHECKPX(30, 30, 0xFF0000FF);
    t->Release();
}

static void test_colorfill_backbuffer() {
    DDBLTFX fx = {}; fx.dwSize = sizeof(fx); fx.dwFillColor = 0x00336699;
    CHECK(g_back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx) == DD_OK);
    CHECKPX(1, 1, 0xFF336699);
}

static HRESULT WINAPI CountModes(DDSURFACEDESC2* d, void* ctx) {
    auto* v = (std::vector<std::pair<DWORD, DWORD>>*)ctx;
    if (d->ddpfPixelFormat.dwRGBBitCount == 32) v->push_back({d->dwWidth, d->dwHeight});
    return DDENUMRET_OK;
}
static void test_enum_display_modes_includes_desktop() {
    std::vector<std::pair<DWORD, DWORD>> modes;
    CHECK(g_dd->EnumDisplayModes(0, nullptr, &modes, CountModes) == DD_OK);
    DEVMODEA dm = {}; dm.dmSize = sizeof(dm);
    EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm);
    bool desktop = false;
    for (auto& m : modes) { desktop |= m.first == dm.dmPelsWidth && m.second == dm.dmPelsHeight; }
    CHECK(desktop);
    CHECK(modes.size() >= 2);
}

static HRESULT WINAPI CollectModes(LPDDSURFACEDESC2 d, LPVOID ctx) {
    ((std::vector<DDSURFACEDESC2>*)ctx)->push_back(*d);
    return DDENUMRET_OK;
}
// Gothic keeps only the first few dozen modes it is offered: the 32-bit modes it renders in come first, so the
// largest (widescreen) sizes are not cut off behind the 16-bit list.
static void test_enum_display_modes_lists_32bit_first() {
    std::vector<DDSURFACEDESC2> modes;
    CHECK(g_dd->EnumDisplayModes(0, nullptr, &modes, CollectModes) == DD_OK);
    CHECK(!modes.empty() && modes[0].ddpfPixelFormat.dwRGBBitCount == 32);
    bool seen16 = false, bad = false;
    for (auto& m : modes) {
        if (m.ddpfPixelFormat.dwRGBBitCount == 16) seen16 = true;
        else if (seen16) bad = true;
    }
    CHECK(!bad);
}

// Diagnostics for draws whose arguments change rarely (videos, full-screen blits): each distinct line logs once.
static void test_log_distinct_logs_each_line_once() {
    CHECK(LogDistinct("diag test %d", 1));
    CHECK(!LogDistinct("diag test %d", 1));
    CHECK(LogDistinct("diag test %d", 2));
}

static void test_gamma_control_face() {
    IDirectDrawGammaControl* g = nullptr;
    CHECK(g_primary->QueryInterface(IID_IDirectDrawGammaControl, (void**)&g) == DD_OK && g);
    if (!g) return;
    DDGAMMARAMP r;
    for (int i = 0; i < 256; ++i) r.red[i] = r.green[i] = r.blue[i] = (WORD)(i * 257);
    CHECK(g->SetGammaRamp(0, &r) == DD_OK);
    DDGAMMARAMP back = {};
    CHECK(g->GetGammaRamp(0, &back) == DD_OK && back.red[255] == 0xFFFF);
    g->Release();
}

static void test_device_identifier() {
    DDDEVICEIDENTIFIER2 id = {};
    CHECK(g_dd->GetDeviceIdentifier(&id, 0) == DD_OK && id.szDescription[0] != 0);
    DDCAPS caps = {}; caps.dwSize = sizeof(caps);
    CHECK(g_dd->GetCaps(&caps, nullptr) == DD_OK && (caps.dwCaps & DDCAPS_3D));
}

// ================================================================= Direct3D 7 (Task 4)
static IDirect3D7* g_d3d;
static IDirect3DDevice7* g_dev;

static bool NearC(uint32_t a, uint32_t b, int tol) {
    for (int s = 0; s < 24; s += 8) {
        int d = (int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF);
        if (d < -tol || d > tol) return false;
    }
    return true;
}
#define CHECKNEAR(x, y, v, tol) do { uint32_t _p = Pixel(x, y); if (!NearC(_p, v, tol)) { printf("  FAIL %s:%d: Pixel(%d,%d) = %08X, want ~%08X\n", __FILE__, __LINE__, x, y, _p, (uint32_t)(v)); ++g_failed; } } while (0)

static DWORD FBits(float f) { DWORD d; memcpy(&d, &f, 4); return d; }
static void Identity(D3DMATRIX& m) { memset(&m, 0, sizeof(m)); m._11 = m._22 = m._33 = m._44 = 1; }

// Known state: no lighting, no z, no culling, stage 0 = diffuse, full-target viewport, identity transforms.
static void ResetState() {
    g_dev->SetRenderState(D3DRENDERSTATE_LIGHTING, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_ZENABLE, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_FOGENABLE, FALSE);
    g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    g_dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    g_dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    g_dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    g_dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    g_dev->SetTexture(0, nullptr);
    D3DVIEWPORT7 vp = {0, 0, W, H, 0, 1};
    g_dev->SetViewport(&vp);
    D3DMATRIX m; Identity(m);
    g_dev->SetTransform(D3DTRANSFORMSTATE_WORLD, &m);
    g_dev->SetTransform(D3DTRANSFORMSTATE_VIEW, &m);
    g_dev->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &m);
    g_dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000, 1.0f, 0);
}

struct TLV { float x, y, z, rhw; DWORD dif, spec; float u, v; };   // FVF 0x1C4
struct LV { float x, y, z; DWORD dif; float u, v; };                // FVF 0x142

static HRESULT WINAPI FindTnl(LPSTR, LPSTR, LPD3DDEVICEDESC7 d, LPVOID ctx) {
    if (d->deviceGUID == IID_IDirect3DTnLHalDevice && (d->dwDevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT)) *(bool*)ctx = true;
    return D3DENUMRET_OK;
}
static void test_enum_devices_offers_tnl_hal() {
    CHECK(g_dd->QueryInterface(IID_IDirect3D7, (void**)&g_d3d) == DD_OK && g_d3d);
    if (!g_d3d) return;
    bool tnl = false;
    CHECK(g_d3d->EnumDevices(FindTnl, &tnl) == D3D_OK);
    CHECK(tnl);
    CHECK(g_d3d->CreateDevice(IID_IDirect3DTnLHalDevice, g_back, &g_dev) == D3D_OK && g_dev);
    if (!g_dev) return;
    D3DDEVICEDESC7 caps = {};
    CHECK(g_dev->GetCaps(&caps) == D3D_OK && caps.dwMaxActiveLights >= 8 && caps.wMaxSimultaneousTextures >= 2);
}

static HRESULT WINAPI CollectFormats(LPDDPIXELFORMAT pf, LPVOID ctx) { ((std::vector<DDPIXELFORMAT>*)ctx)->push_back(*pf); return D3DENUMRET_OK; }
static void test_enum_texture_formats_includes_dxt() {
    if (!g_dev) { CHECK(false); return; }
    std::vector<DDPIXELFORMAT> f;
    CHECK(g_dev->EnumTextureFormats(CollectFormats, &f) == D3D_OK);
    bool dxt1 = false, dxt3 = false, r565 = false, a4444 = false;
    for (auto& p : f) {
        dxt1 |= (p.dwFlags & DDPF_FOURCC) && p.dwFourCC == MAKEFOURCC('D', 'X', 'T', '1');
        dxt3 |= (p.dwFlags & DDPF_FOURCC) && p.dwFourCC == MAKEFOURCC('D', 'X', 'T', '3');
        r565 |= (p.dwFlags & DDPF_RGB) && p.dwRGBBitCount == 16 && p.dwRBitMask == 0xF800;
        a4444 |= (p.dwFlags & DDPF_RGB) && p.dwRGBBitCount == 16 && p.dwRGBAlphaBitMask == 0xF000;
    }
    CHECK(dxt1 && dxt3 && r565 && a4444);
}

// Every FVF the trace saw (docs/logs/d3d7-trace-summary.md).
static void test_fvf_decode() {
    struct Case { DWORD fvf, stride; bool rhw; int nrm, dif, spec; DWORD ntex, t0, t1; } cases[] = {
        {0x1C4, 32, true, -1, 16, 20, 1, 24, 0},
        {0x112, 32, false, 12, -1, -1, 1, 24, 0},
        {0x242, 32, false, -1, 12, -1, 2, 16, 24},
        {0x144, 28, true, -1, 16, -1, 1, 20, 0},
        {0x252, 44, false, 12, 24, -1, 2, 28, 36},
        {0x142, 24, false, -1, 12, -1, 1, 16, 0},
    };
    for (auto& c : cases) {
        FvfLayout l;
        bool ok = DecodeFvf(c.fvf, l);
        bool good = ok && l.stride == c.stride && l.rhw == c.rhw && l.oNormal == c.nrm && l.oDiffuse == c.dif && l.oSpecular == c.spec &&
                    l.nTex == c.ntex && l.oTex[0] == c.t0 && (c.ntex < 2 || l.oTex[1] == c.t1);
        if (!good) printf("  FVF 0x%lX decoded wrong (stride %lu)\n", c.fvf, l.stride);
        CHECK(good);
    }
    FvfLayout l;
    DecodeFvf(0x252, l);
    float raw[11] = {1, 2, 3, 0, 0, -1, 0, 0.25f, 0.5f, 0.75f, 1.0f};
    DWORD c = 0xFF112233; memcpy(&raw[6], &c, 4);
    rd::Vtx v;
    FetchVertex(l, (const uint8_t*)raw, v);
    CHECK(v.x == 1 && v.y == 2 && v.z == 3 && v.nz == -1 && v.dif == 0xFF112233 && v.u0 == 0.25f && v.v0 == 0.5f && v.u1 == 0.75f && v.v1 == 1.0f);
    CHECK(!DecodeFvf(0x40, l));   // no position
}

static void test_draw_indexed_xyzrhw() {
    if (!g_dev) { CHECK(false); return; }
    ResetState();
    CHECK(g_dev->BeginScene() == D3D_OK);
    TLV q[4] = {{0, 0, 0.5f, 1, 0xFF0000FF}, {W, 0, 0.5f, 1, 0xFF0000FF}, {0, H, 0.5f, 1, 0xFF0000FF}, {W, H, 0.5f, 1, 0xFF0000FF}};
    WORD idx[6] = {0, 1, 2, 2, 1, 3};
    CHECK(g_dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0x1C4, q, 4, idx, 6, 0) == D3D_OK);
    CHECKPX(60, 60, 0xFF0000FF);
    // a fan over the left half (Gothic's most common draw)
    TLV f[4] = {{0, 0, 0.5f, 1, 0xFFFF0000}, {W / 2, 0, 0.5f, 1, 0xFFFF0000}, {W / 2, H, 0.5f, 1, 0xFFFF0000}, {0, H, 0.5f, 1, 0xFFFF0000}};
    CHECK(g_dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0x1C4, f, 4, 0) == D3D_OK);
    CHECKPX(10, 50, 0xFFFF0000);
    CHECKPX(50, 50, 0xFF0000FF);
    // a strip: both triangles drawn whatever their winding when culling is off
    TLV s[4] = {{0, 0, 0.5f, 1, 0xFF00FF00}, {W, 0, 0.5f, 1, 0xFF00FF00}, {0, 8, 0.5f, 1, 0xFF00FF00}, {W, 8, 0.5f, 1, 0xFF00FF00}};
    CHECK(g_dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0x1C4, s, 4, 0) == D3D_OK);
    CHECKPX(2, 6, 0xFF00FF00);
    CHECKPX(60, 2, 0xFF00FF00);
    CHECK(g_dev->EndScene() == D3D_OK);
}

static void test_draw_xyz_with_transforms() {
    if (!g_dev) { CHECK(false); return; }
    ResetState();
    // a quad over the left half in clip space, moved right by the WORLD matrix
    LV v[6] = {{-1, 1, 0.5f, 0xFF00FF00}, {0, 1, 0.5f, 0xFF00FF00}, {-1, -1, 0.5f, 0xFF00FF00},
               {-1, -1, 0.5f, 0xFF00FF00}, {0, 1, 0.5f, 0xFF00FF00}, {0, -1, 0.5f, 0xFF00FF00}};
    D3DMATRIX m; Identity(m); m._41 = 1;
    g_dev->SetTransform(D3DTRANSFORMSTATE_WORLD, &m);
    CHECK(g_dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0x142, v, 6, 0) == D3D_OK);
    CHECKPX(48, 32, 0xFF00FF00);
    CHECKPX(16, 32, 0xFF000000);
    // GetTransform returns what was set; a viewport over the top-left quarter scales the draw
    D3DMATRIX g;
    CHECK(g_dev->GetTransform(D3DTRANSFORMSTATE_WORLD, &g) == D3D_OK && g._41 == 1);
    g_dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
    D3DVIEWPORT7 vp = {0, 0, W / 2, H / 2, 0, 1};
    g_dev->SetViewport(&vp);
    g_dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0x142, v, 6, 0);
    CHECKPX(24, 16, 0xFF00FF00);
    CHECKPX(8, 16, 0xFF000000);
    CHECKPX(48, 48, 0xFF000000);
}

static void test_vertex_buffer_lock_draw() {
    if (!g_d3d || !g_dev) { CHECK(false); return; }
    ResetState();
    D3DVERTEXBUFFERDESC d = {sizeof(d), D3DVBCAPS_WRITEONLY, 0x142, 9};
    IDirect3DVertexBuffer7* vb = nullptr;
    CHECK(g_d3d->CreateVertexBuffer(&d, &vb, 0) == D3D_OK && vb);
    if (!vb) return;
    LV* p = nullptr; DWORD size = 0;
    CHECK(vb->Lock(DDLOCK_WAIT | DDLOCK_WRITEONLY | DDLOCK_DISCARDCONTENTS, (void**)&p, &size) == D3D_OK && p && size == 9 * sizeof(LV));
    if (!p) return;
    // vertices 0-1 are junk; the quad starts at vertex 2
    LV q[6] = {{99, 99, 0, 0}, {99, 99, 0, 0}, {-1, 1, 0.5f, 0xFFFFFF00}, {1, 1, 0.5f, 0xFFFFFF00}, {-1, -1, 0.5f, 0xFFFFFF00}, {1, -1, 0.5f, 0xFFFFFF00}};
    memcpy(p, q, sizeof(q));
    CHECK(vb->Unlock() == D3D_OK);
    WORD idx[6] = {0, 1, 2, 2, 1, 3};
    CHECK(g_dev->DrawIndexedPrimitiveVB(D3DPT_TRIANGLELIST, vb, 2, 4, idx, 6, 0) == D3D_OK);
    CHECKPX(32, 32, 0xFFFFFF00);
    D3DVERTEXBUFFERDESC back = {sizeof(back)};
    CHECK(vb->GetVertexBufferDesc(&back) == D3D_OK && back.dwFVF == 0x142 && back.dwNumVertices == 9);
    CHECK(vb->Optimize(g_dev, 0) == D3D_OK);
    // NOOVERWRITE: append a red triangle after the quad and draw only it
    CHECK(vb->Lock(DDLOCK_WAIT | DDLOCK_NOOVERWRITE, (void**)&p, &size) == D3D_OK);
    LV t[3] = {{-1, 1, 0.5f, 0xFFFF0000}, {1, 1, 0.5f, 0xFFFF0000}, {1, -1, 0.5f, 0xFFFF0000}};   // upper-right half
    memcpy(p + 6, t, sizeof(t));
    vb->Unlock();
    g_dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
    CHECK(g_dev->DrawPrimitiveVB(D3DPT_TRIANGLELIST, vb, 6, 3, 0) == D3D_OK);   // vertices 6-8
    CHECKPX(60, 4, 0xFFFF0000);
    CHECKPX(2, 62, 0xFF000000);
    vb->Release();
}

static void Quad(DWORD color, float z = 0.5f) {
    TLV q[4] = {{0, 0, z, 1, color}, {W, 0, z, 1, color}, {W, H, z, 1, color}, {0, H, z, 1, color}};
    g_dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0x1C4, q, 4, 0);
}

static void test_alpha_test_and_blend_states() {
    if (!g_dev) { CHECK(false); return; }
    ResetState();
    Quad(0xFFFFFFFF);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    g_dev->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    Quad(0x80FF0000);
    CHECKNEAR(10, 10, 0xFFFF7F7F, 2);
    // alpha test GREATER 0x90 rejects alpha 0x80
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHAREF, 0x90);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATER);
    Quad(0x800000FF);
    CHECKNEAR(10, 10, 0xFFFF7F7F, 2);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHAREF, 0x70);
    Quad(0x800000FF);
    CHECKPX(10, 10, 0xFF0000FF);
    // additive (ONE, ONE)
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    g_dev->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
    g_dev->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE);
    Quad(0xFF00FF00);
    CHECKPX(10, 10, 0xFF00FFFF);
    // depth: a farther quad behind a nearer one is rejected (Z buffer attached to the back buffer)
    ResetState();
    g_dev->SetRenderState(D3DRENDERSTATE_ZENABLE, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
    Quad(0xFF00FF00, 0.3f);
    Quad(0xFFFF0000, 0.6f);
    CHECKPX(10, 10, 0xFF00FF00);
}

static void test_fog_table_and_vertex() {
    if (!g_dev) { CHECK(false); return; }
    LV v[3] = {{-1, 1, 0.5f, 0xFFFFFFFF}, {1, 1, 0.5f, 0xFFFFFFFF}, {-1, -1, 0.5f, 0xFFFFFFFF}};
    for (int mode = 0; mode < 2; ++mode) {
        ResetState();
        g_dev->SetRenderState(D3DRENDERSTATE_FOGENABLE, TRUE);
        g_dev->SetRenderState(D3DRENDERSTATE_FOGCOLOR, 0xFF0000FF);
        g_dev->SetRenderState(D3DRENDERSTATE_FOGTABLEMODE, mode == 0 ? D3DFOG_LINEAR : D3DFOG_NONE);
        g_dev->SetRenderState(D3DRENDERSTATE_FOGVERTEXMODE, mode == 1 ? D3DFOG_LINEAR : D3DFOG_NONE);
        g_dev->SetRenderState(D3DRENDERSTATE_FOGSTART, FBits(0.0f));
        g_dev->SetRenderState(D3DRENDERSTATE_FOGEND, FBits(1.0f));
        g_dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0x142, v, 3, 0);
        printf("  fog mode %s\n", mode == 0 ? "table" : "vertex");
        CHECKNEAR(5, 5, 0xFF8080FF, 3);
    }
}

// SetLight / LightEnable / SetMaterial reach the vertex shader (FVF 0x112: position, normal, texcoord).
static void test_fixed_function_light() {
    if (!g_dev) { CHECK(false); return; }
    ResetState();
    g_dev->SetRenderState(D3DRENDERSTATE_LIGHTING, TRUE);
    g_dev->SetRenderState(D3DRENDERSTATE_AMBIENT, 0);
    D3DMATERIAL7 mat = {};
    mat.diffuse.r = mat.diffuse.g = mat.diffuse.b = 0.5f; mat.diffuse.a = 1;
    CHECK(g_dev->SetMaterial(&mat) == D3D_OK);
    D3DLIGHT7 l = {};
    l.dltType = D3DLIGHT_DIRECTIONAL;
    l.dcvDiffuse.r = l.dcvDiffuse.g = l.dcvDiffuse.b = 1; l.dcvDiffuse.a = 1;
    l.dvDirection.z = 1;
    CHECK(g_dev->SetLight(3, &l) == D3D_OK);
    CHECK(g_dev->LightEnable(3, TRUE) == D3D_OK);
    BOOL on = FALSE;
    CHECK(g_dev->GetLightEnable(3, &on) == D3D_OK && on);
    struct NV { float x, y, z, nx, ny, nz, u, v; } v[3] = {{-1, 1, 0.5f, 0, 0, -1}, {1, 1, 0.5f, 0, 0, -1}, {-1, -1, 0.5f, 0, 0, -1}};
    g_dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0x112, v, 3, 0);
    CHECKNEAR(5, 5, 0xFF808080, 2);
    g_dev->LightEnable(3, FALSE);
    g_dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
    g_dev->SetRenderState(D3DRENDERSTATE_AMBIENT, 0xFF404040);
    mat.ambient.r = mat.ambient.g = mat.ambient.b = 1;
    g_dev->SetMaterial(&mat);
    g_dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0x112, v, 3, 0);
    CHECKNEAR(5, 5, 0xFF404040, 2);
}

// Stage 0 MODULATE(texture, diffuse) with a 16-bit texture and its sampler states.
static void test_textured_draw_uses_stage_state() {
    if (!g_dev) { CHECK(false); return; }
    ResetState();
    IDirectDrawSurface7* t = MakeSurface(DDSCAPS_TEXTURE, 2, 2, 16, 0xF800, 0x07E0, 0x001F, 0);
    if (!t) { CHECK(false); return; }
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    t->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr);
    uint16_t* row0 = (uint16_t*)d.lpSurface; uint16_t* row1 = (uint16_t*)((uint8_t*)d.lpSurface + d.lPitch);
    row0[0] = 0xF800; row0[1] = 0x07E0; row1[0] = 0x001F; row1[1] = 0xFFFF;
    t->Unlock(nullptr);
    CHECK(g_dev->SetTexture(0, t) == D3D_OK);
    g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    g_dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    g_dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    g_dev->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTFG_POINT);
    g_dev->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTFN_POINT);
    TLV q[4] = {{0, 0, 0.5f, 1, 0xFF808080, 0, 0, 0}, {W, 0, 0.5f, 1, 0xFF808080, 0, 1, 0},
                {W, H, 0.5f, 1, 0xFF808080, 0, 1, 1}, {0, H, 0.5f, 1, 0xFF808080, 0, 0, 1}};
    g_dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0x1C4, q, 4, 0);
    CHECKNEAR(10, 10, 0xFF800000, 2);
    CHECKNEAR(50, 10, 0xFF008000, 2);
    CHECKNEAR(10, 50, 0xFF000080, 2);
    CHECKNEAR(50, 50, 0xFF808080, 2);
    // re-filling the texture through Lock is visible on the next draw (Gothic reuses surfaces)
    t->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr);
    ((uint16_t*)d.lpSurface)[0] = 0xFFFF;
    t->Unlock(nullptr);
    g_dev->DrawPrimitive(D3DPT_TRIANGLEFAN, 0x1C4, q, 4, 0);
    CHECKNEAR(10, 10, 0xFF808080, 2);
    IDirectDrawSurface7* got = nullptr;
    CHECK(g_dev->GetTexture(0, &got) == D3D_OK && got == t);
    if (got) got->Release();
    g_dev->SetTexture(0, nullptr);
    t->Release();
}

// Review Focus 5: methods we do not implement return an error and log once, without crashing.
static void test_unimplemented_methods_return_safely() {
    if (!g_dev || !g_d3d) { CHECK(false); return; }
    uint32_t before = UnimplCount();
    DWORD h = 0;
    CHECK(FAILED(g_dev->CreateStateBlock(D3DSBT_ALL, &h)));
    CHECK(FAILED(g_dev->ComputeSphereVisibility(nullptr, nullptr, 0, 0, nullptr)));
    CHECK(FAILED(g_dev->DrawPrimitiveStrided(D3DPT_TRIANGLELIST, 0x142, nullptr, 0, 0)));
    uint32_t after = UnimplCount();
    CHECK(after >= before + 3);
    CHECK(FAILED(g_dev->CreateStateBlock(D3DSBT_ALL, &h)));
    CHECK(UnimplCount() == after);   // logged once per method
}

static int g_enumCount = 0;
static BOOL WINAPI CountEnumEx(GUID* g, LPSTR desc, LPSTR name, LPVOID, HMONITOR) { ++g_enumCount; return desc && name && !g ? TRUE : FALSE; }

// Mode d3d12: the factory exports are ours (objects whose vtables live in this module); the rest still forward.
static void test_mode_d3d12_creates_ours() {
    void* fn[14] = {};
    InstallOwnExports(fn);
    CHECK(fn[7] && fn[8] && fn[9] && fn[10] && fn[11]);
    CHECK(fn[0] == nullptr && fn[5] == nullptr && fn[12] == nullptr);   // AcquireDDThreadLock, DirectDrawCreate, DllGetClassObject forward
    if (!fn[7] || !fn[9]) return;
    auto create = (HRESULT(WINAPI*)(GUID*, LPVOID*, REFIID, IUnknown*))fn[7];
    IUnknown* dd = nullptr;
    CHECK(create(nullptr, (void**)&dd, IID_IDirectDraw7, nullptr) == DD_OK && dd);
    if (dd) {
        HMODULE owner = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) * (void**)dd, &owner);
        CHECK(owner == GetModuleHandleW(nullptr));
        dd->Release();
    }
    IUnknown* bad = nullptr;
    CHECK(create(nullptr, (void**)&bad, IID_IDirectDraw4, nullptr) == DDERR_INVALIDPARAMS && !bad);
    auto en = (HRESULT(WINAPI*)(LPDDENUMCALLBACKEXA, LPVOID, DWORD))fn[9];
    CHECK(en(CountEnumEx, nullptr, 0) == DD_OK && g_enumCount == 1);
}

// ================================================================= window, gamma, snapshot (Task 6)
static void FillBack(DWORD c) {
    DDBLTFX fx = {}; fx.dwSize = sizeof(fx); fx.dwFillColor = c;
    g_back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
}

// Exclusive fullscreen is emulated: a borderless window at the mode size; SetDisplayMode resizes the back buffer only.
static void test_set_display_mode_resizes_backbuffer() {
    CHECK(g_dd->SetCooperativeLevel(g_hwnd, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE | DDSCL_ALLOWREBOOT) == DD_OK);
    CHECK(g_dd->SetDisplayMode(96, 80, 32, 0, 0) == DD_OK);
    UINT w = 0, h = 0;
    rd::GetRTSize(w, h);
    CHECK(w == 96 && h == 80);
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    CHECK(g_back->GetSurfaceDesc(&d) == DD_OK && d.dwWidth == 96 && d.dwHeight == 80);
    DDSURFACEDESC2 m = {}; m.dwSize = sizeof(m);
    CHECK(g_dd->GetDisplayMode(&m) == DD_OK && m.dwWidth == 96 && m.dwHeight == 80);
    RECT wr = {};
    GetWindowRect(g_hwnd, &wr);
    CHECK(wr.right - wr.left == 96 && wr.bottom - wr.top == 80);
    LONG style = GetWindowLongA(g_hwnd, GWL_STYLE);
    CHECK((style & WS_POPUP) && !(style & WS_CAPTION) && !(style & WS_THICKFRAME));
    CHECK(!IsWindowVisible(g_hwnd));   // we never show or activate the game's window
    FillBack(0x00204060);
    CHECKPX(94, 78, 0xFF204060);
    CHECK(g_dd->SetDisplayMode(W, H, 32, 0, 0) == DD_OK);
    rd::GetRTSize(w, h);
    CHECK(w == W && h == H);
}

// Review Focus 1: alt-tab. Deactivation must not lose surfaces or stop rendering.
static void test_window_survives_focus_loss() {
    SendMessageA(g_hwnd, WM_ACTIVATEAPP, FALSE, 0);
    SendMessageA(g_hwnd, WM_ACTIVATE, WA_INACTIVE, 0);
    CHECK(g_primary->IsLost() == DD_OK && g_back->IsLost() == DD_OK);
    CHECK(g_dd->TestCooperativeLevel() == DD_OK);
    CHECK(g_primary->Flip(nullptr, DDFLIP_WAIT) == DD_OK);
    SendMessageA(g_hwnd, WM_ACTIVATEAPP, TRUE, 0);
    SendMessageA(g_hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
    FillBack(0x00112233);
    CHECK(g_primary->Flip(nullptr, DDFLIP_WAIT) == DD_OK);
    CHECKPX(10, 10, 0xFF112233);
}

static uint32_t PresentedCentre() {
    rd::CaptureNextPresent();
    g_primary->Flip(nullptr, DDFLIP_WAIT);
    std::vector<uint32_t> px;
    UINT w = 0, h = 0;
    if (!rd::GetCapture(px, w, h) || px.empty() || !w || !h) return 0xDEADBEEF;
    return px[(size_t)(h / 2) * w + w / 2];
}

// Review Focus 4: the game's gamma ramp reaches the presented image.
static void test_gamma_ramp_applies() {
    IDirectDrawGammaControl* g = nullptr;
    g_primary->QueryInterface(IID_IDirectDrawGammaControl, (void**)&g);
    if (!g) { CHECK(false); return; }
    DDGAMMARAMP r;
    for (int i = 0; i < 256; ++i) r.red[i] = r.green[i] = r.blue[i] = (WORD)(i * 257);
    g->SetGammaRamp(0, &r);
    FillBack(0x00808080);
    uint32_t a = PresentedCentre();
    if (!NearC(a, 0x808080, 1)) printf("  identity: %08X\n", a);
    CHECK(NearC(a, 0x808080, 1));
    for (int i = 0; i < 256; ++i) r.red[i] = r.green[i] = r.blue[i] = (WORD)(i * 257 / 2);
    g->SetGammaRamp(0, &r);
    FillBack(0x00808080);
    uint32_t b = PresentedCentre();
    if (!NearC(b, 0x404040, 1)) printf("  halved: %08X\n", b);
    CHECK(NearC(b, 0x404040, 1));
    CHECKPX(10, 10, 0xFF808080);   // the scene itself is unchanged; gamma applies at present
    g->SetGammaRamp(0, nullptr);
    g->Release();
}

static bool FileThere(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static void test_launch_clears_old_snapshots() {
    const uint32_t px[1] = {0xFF102030};
    const std::wstring bmp = SaveSnapshot(px, 1, 1, L"20260102-030405-678-engine");
    CHECK(FileThere(bmp));
    const std::wstring dir = bmp.substr(0, bmp.rfind(L'\\') + 1), csv = dir + L"20260102-030405-678-camera.csv", bin = dir + L"20260102-030405-678-hero.bin";
    const std::wstring notes = dir + L"notes.txt", sub = dir + L"reference", inSub = sub + L"\\20260102-030405-678.bmp";
    CreateDirectoryW(sub.c_str(), nullptr);
    for (const std::wstring& p : {csv, bin, notes, inSub}) { FILE* f = _wfopen(p.c_str(), L"wb"); CHECK(f != nullptr); if (f) fclose(f); }
    CHECK(ClearSnapshots() >= 3);
    CHECK(!FileThere(bmp) && !FileThere(csv) && !FileThere(bin));
    CHECK(FileThere(notes) && FileThere(inSub));   // not snapshots of a session
    CHECK(ClearSnapshots() == 0);
    DeleteFileW(notes.c_str()); DeleteFileW(inSub.c_str()); RemoveDirectoryW(sub.c_str());
}

static void test_snapshot_writes_bmp() {
    const uint32_t px[6] = {0xFF102030, 0xFF405060, 0xFF708090, 0xFFA0B0C0, 0xFFD0E0F0, 0xFF000000};   // 3x2, top row first
    std::wstring path = SaveSnapshot(px, 3, 2);
    CHECK(!path.empty() && path.find(L"gothic_d3d12_snapshots\\") != std::wstring::npos && path.size() > 4 &&
          path.compare(path.size() - 4, 4, L".bmp") == 0);
    FILE* f = path.empty() ? nullptr : _wfopen(path.c_str(), L"rb");
    CHECK(f != nullptr);
    if (!f) return;
    std::vector<uint8_t> b(4096);
    b.resize(fread(b.data(), 1, b.size(), f));
    fclose(f);
    DeleteFileW(path.c_str());
    CHECK(b.size() >= 54 && b[0] == 'B' && b[1] == 'M');
    if (b.size() < 54) return;
    int32_t bw, bh; uint16_t bpp; uint32_t off;
    memcpy(&off, &b[10], 4); memcpy(&bw, &b[18], 4); memcpy(&bh, &b[22], 4); memcpy(&bpp, &b[28], 2);
    CHECK(bw == 3 && bh == 2 && bpp == 24);
    size_t row = (3 * 3 + 3) & ~3u;
    CHECK(b.size() >= off + row * 2);
    if (b.size() < off + row * 2) return;
    auto at = [&](int x, int y) { const uint8_t* q = &b[off + (size_t)(1 - y) * row + x * 3]; return (uint32_t)(q[2] << 16 | q[1] << 8 | q[0]); };
    CHECK(at(0, 0) == 0x102030 && at(2, 0) == 0x708090 && at(0, 1) == 0xA0B0C0 && at(2, 1) == 0x000000);
}

// Mode=gog snapshots: the frame is read from the flip chain's back buffer at Flip (GDI sees black for D3D9).
static void test_capture_back_buffer_through_d3d7() {
    FillBack(0x00336699);
    std::vector<uint32_t> px;
    UINT w = 0, h = 0;
    CHECK(CaptureBackBuffer(g_primary, px, w, h));
    CHECK(w == W && h == H && px.size() == (size_t)W * H);
    if (px.size() == (size_t)W * H) CHECK((px[(H / 2) * W + W / 2] & 0xFFFFFF) == 0x336699);
}

static int g_fakeCalls = 0;
static HRESULT WINAPI FakeFlip(void*, void*, DWORD) { ++g_fakeCalls; return 7; }
static HRESULT WINAPI HookFlip(void* self, void* t, DWORD f) {
    extern void* g_testOrigFlip;
    return ((HRESULT(WINAPI*)(void*, void*, DWORD))g_testOrigFlip)(self, t, f) + 1;
}
void* g_testOrigFlip = nullptr;
// The vtable patch keeps the original callable and leaves the page protection as it was.
static void test_patch_vtable_slot() {
    void** vt = (void**)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!vt) { CHECK(false); return; }
    vt[11] = (void*)&FakeFlip;
    DWORD old;
    VirtualProtect(vt, 4096, PAGE_READONLY, &old);
    void* obj = &vt;
    CHECK(PatchVtableSlot(obj, 11, (void*)&HookFlip, &g_testOrigFlip));
    CHECK(g_testOrigFlip == (void*)&FakeFlip);
    HRESULT r = ((HRESULT(WINAPI*)(void*, void*, DWORD))vt[11])(obj, nullptr, 0);
    CHECK(r == 8 && g_fakeCalls == 1);
    MEMORY_BASIC_INFORMATION mi = {};
    VirtualQuery(vt, &mi, sizeof(mi));
    CHECK(mi.Protect == PAGE_READONLY);
    void* again = nullptr;
    CHECK(!PatchVtableSlot(obj, 11, (void*)&HookFlip, &again));   // already patched: no double hook
    VirtualFree(vt, 0, MEM_RELEASE);
}

// Gothic skips SetDisplayMode when the chosen mode equals the desktop's: exclusive fullscreen without a mode change
// still means a borderless window covering the monitor.
static void test_fullscreen_without_mode_change_is_borderless() {
    HWND hw = CreateWindowA("d3d7_test", "fs_test", WS_OVERLAPPEDWINDOW, 10, 10, 200, 150, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    IDirectDraw7* dd = nullptr;
    CHECK(CreateDDraw7(&dd) == DD_OK && dd);
    if (!dd || !hw) return;
    CHECK(dd->SetCooperativeLevel(hw, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE | DDSCL_ALLOWREBOOT) == DD_OK);
    LONG style = GetWindowLongA(hw, GWL_STYLE);
    CHECK((style & WS_POPUP) && !(style & WS_CAPTION) && !(style & WS_THICKFRAME));
    DEVMODEA dm = {}; dm.dmSize = sizeof(dm);
    EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm);
    RECT wr = {};
    GetWindowRect(hw, &wr);
    CHECK((DWORD)(wr.right - wr.left) == dm.dmPelsWidth && (DWORD)(wr.bottom - wr.top) == dm.dmPelsHeight);
    dd->Release();
    g_dd->SetCooperativeLevel(g_hwnd, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE | DDSCL_ALLOWREBOOT);   // presents go to the test window again
    DestroyWindow(hw);
}

// Intro videos: Bink writes each frame at its native size into a screen-sized render target (top-left); with
// scaleVideos the frame must fill the screen, aspect kept.
static void test_fit_rect_keeps_aspect() {
    RECT r = FitRect(640, 480, 1920, 1080);
    CHECK(r.left == 240 && r.top == 0 && r.right == 1680 && r.bottom == 1080);
    r = FitRect(1920, 800, 1280, 800);
    CHECK(r.left == 0 && r.right == 1280 && r.top == 133 && r.bottom == 666);
}

static void test_video_frame_is_stretched_on_unlock() {
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    CHECK(g_back->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr) == DD_OK);
    if (!d.lpSurface) return;
    for (DWORD y = 0; y < H; y++) memset((uint8_t*)d.lpSurface + (size_t)y * d.lPitch, 0, W * 4);
    for (DWORD y = 0; y < 16; y++)   // a 16x16 frame as BinkCopyToBuffer writes it, at 0,0
        for (DWORD x = 0; x < 16; x++) ((uint32_t*)((uint8_t*)d.lpSurface + (size_t)y * d.lPitch))[x] = 0x00C02010;
    RecordVideoCopy(d.lpSurface, d.lPitch, 0, 0, 16, 16, 0);
    CHECK(g_back->Unlock(nullptr) == D3D_OK);
    CHECKPX(2, 2, 0xFFC02010);
    CHECKPX(60, 60, 0xFFC02010);   // the frame now fills the 64x64 target
    // a copy into some other buffer does not affect this surface's unlock
    char other[64];
    RecordVideoCopy(other, 16, 0, 0, 4, 4, 0);
    RECT r;
    CHECK(!TakeVideoRect(d.lpSurface, (size_t)d.lPitch * H, 4, r));
}

static UINT WINAPI FakeDoubleClickTime() { return 4242; }
// Import patching (used for Bink and the focus guard): calls through the module's import table reach the replacement.
static void test_patch_import_redirects_calls() {
    HMODULE self = GetModuleHandleA(nullptr);
    void* orig = nullptr;
    CHECK(PatchImport(self, "USER32.dll", "GetDoubleClickTime", (void*)&FakeDoubleClickTime, &orig));
    CHECK(GetDoubleClickTime() == 4242);
    void* again = nullptr;
    CHECK(orig && PatchImport(self, "user32.dll", "GetDoubleClickTime", orig, &again));
    CHECK(GetDoubleClickTime() != 4242);
    CHECK(!PatchImport(self, "user32.dll", "NoSuchFunction", (void*)&FakeDoubleClickTime, &again));
}

// Alt-tab: Gothic pulls focus back with SetForegroundWindow/AttachThreadInput. Allowed at startup (the launcher is in
// front) and while the game is in front; refused once the user has switched to another program.
static void test_focus_grab_policy() {
    CHECK(AllowFocusGrab(false, false));
    CHECK(AllowFocusGrab(true, true));
    CHECK(AllowFocusGrab(false, true));
    CHECK(!AllowFocusGrab(true, false));
}
// 2026-12-22: alt-tabbed, the event loop left fullscreen (GetForegroundWindow: another program) and re-entered it
// (GetActiveWindow: still the game) every 3 s, rebuilding the renderer each time until the game died.
static void test_event_loop_never_sees_another_program_in_front() {
    HWND game = (HWND)0x1234, other = (HWND)0x5678;
    CHECK(ForegroundForGame(other, game, true) == game);     // the event loop's check: stay in fullscreen
    CHECK(ForegroundForGame(nullptr, game, true) == game);   // nothing in front, mid-switch
    CHECK(ForegroundForGame(game, game, true) == game);
    CHECK(ForegroundForGame(other, nullptr, true) == other); // no game window yet
    CHECK(ForegroundForGame(other, game, false) == other);   // every other caller gets the truth
}
static void test_focus_guard_show_window_does_not_activate_when_refused() {
    CHECK(GuardedShowCmd(SW_RESTORE, false) == SW_SHOWNOACTIVATE);
    CHECK(GuardedShowCmd(SW_SHOW, false) == SW_SHOWNA);
    CHECK(GuardedShowCmd(SW_SHOWNORMAL, false) == SW_SHOWNOACTIVATE);
    CHECK(GuardedShowCmd(SW_RESTORE, true) == SW_RESTORE);
    CHECK(GuardedShowCmd(SW_HIDE, false) == SW_HIDE);
}

// Final review: on alt-tab Gothic creates another DirectDraw with SetCooperativeLevel(NULL, NORMAL) and a primary on
// it. With the game kept in the background GetActiveWindow() is NULL: the swap chain must stay on the game window.
static void test_primary_without_window_keeps_presenting() {
    IDirectDraw7* dd = nullptr;
    CHECK(CreateDDraw7(&dd) == DD_OK && dd);
    if (!dd) return;
    CHECK(dd->SetCooperativeLevel(nullptr, DDSCL_NORMAL) == DD_OK);
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    d.dwFlags = DDSD_CAPS; d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    IDirectDrawSurface7* p = nullptr;
    CHECK(dd->CreateSurface(&d, &p, nullptr) == DD_OK && p);
    CHECK(rd::Window() == g_hwnd);   // whatever window is active, presents stay on the game's window
    rd::SetWindow(nullptr);          // what GetActiveWindow() gives while the game is behind another program
    CHECK(rd::Window() == g_hwnd);
    CHECK(g_dd->SetDisplayMode(W, H, 32, 0, 0) == DD_OK);
    FillBack(0x00445566);
    CHECK(PresentedCentre() != 0xDEADBEEF);   // presenting still works (no swap chain torn down)
    if (p) p->Release();
    dd->Release();
}

// Session 1C-7: while alt-tabbed, Gothic recreated its whole renderer ~44 times; Windows flagged a memory leak and
// the game died. One cycle as the game does it, repeated: memory must not keep growing.
static SIZE_T PrivateBytes() {
    PROCESS_MEMORY_COUNTERS_EX pmc = {}; pmc.cb = sizeof(pmc);
    K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc));
    return pmc.PrivateUsage;
}
static void RecreateCycle() {
    IDirectDraw7* dd = nullptr;
    if (CreateDDraw7(&dd) != DD_OK || !dd) { CHECK(false); return; }
    dd->SetCooperativeLevel(g_hwnd, DDSCL_NORMAL);
    DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
    d.dwFlags = DDSD_CAPS; d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    IDirectDrawSurface7* p = nullptr;
    dd->CreateSurface(&d, &p, nullptr);
    DDSURFACEDESC2 o = {}; o.dwSize = sizeof(o);
    o.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT; o.dwWidth = 640; o.dwHeight = 480;
    o.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    IDirectDrawSurface7* rt = nullptr;
    dd->CreateSurface(&o, &rt, nullptr);
    IDirect3D7* d3d = nullptr; IDirect3DDevice7* dev = nullptr;
    dd->QueryInterface(IID_IDirect3D7, (void**)&d3d);
    if (d3d && rt) d3d->CreateDevice(IID_IDirect3DTnLHalDevice, rt, &dev);
    IDirectDrawSurface7* tex[20] = {};
    for (int i = 0; i < 20; ++i) {
        DDSURFACEDESC2 t = {}; t.dwSize = sizeof(t);
        t.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT; t.dwWidth = 256; t.dwHeight = 256;
        t.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        t.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT); t.ddpfPixelFormat.dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
        t.ddpfPixelFormat.dwRGBBitCount = 32; t.ddpfPixelFormat.dwRBitMask = 0xFF0000; t.ddpfPixelFormat.dwGBitMask = 0xFF00;
        t.ddpfPixelFormat.dwBBitMask = 0xFF; t.ddpfPixelFormat.dwRGBAlphaBitMask = 0xFF000000;
        if (dd->CreateSurface(&t, &tex[i], nullptr) != DD_OK) continue;
        DDSURFACEDESC2 l = {}; l.dwSize = sizeof(l);
        if (tex[i]->Lock(nullptr, &l, DDLOCK_WAIT, nullptr) == DD_OK) { memset(l.lpSurface, i, 256 * 256 * 4); tex[i]->Unlock(nullptr); }
        if (dev) { dev->SetTexture(0, tex[i]); dev->SetTexture(0, nullptr); }
    }
    for (IDirectDrawSurface7* t : tex) if (t) t->Release();
    if (dev) dev->Release();
    if (d3d) d3d->Release();
    if (rt) rt->Release();
    if (p) p->Release();
    dd->Release();
}
static void test_renderer_recreate_does_not_leak() {
    for (int i = 0; i < 5; ++i) RecreateCycle();
    SIZE_T before = PrivateBytes();
    for (int i = 0; i < 30; ++i) RecreateCycle();
    SIZE_T grown = PrivateBytes() > before ? PrivateBytes() - before : 0;
    printf("  private bytes grew %.1f MB over 30 cycles\n", grown / 1048576.0);
    CHECK(grown < 8u * 1048576u);
}

// Final review: per-draw diagnostics filled LogDistinct's budget in half a minute, hiding later "focus:" and
// "video:" lines. Ordinary blits and draws must not use it up.
static void test_blits_do_not_use_up_the_log_budget() {
    IDirectDrawSurface7* src = MakeSurface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 2, 2, 32, 0xFF0000, 0xFF00, 0xFF, 0);
    if (!src) { CHECK(false); return; }
    for (LONG i = 0; i < 600; i++) {
        RECT dr = {0, 0, 256 + i, 256};
        g_back->Blt(&dr, src, nullptr, DDBLT_WAIT, nullptr);
    }
    src->Release();
    CHECK(LogDistinct("log budget test line"));
}

// 2026-12-24: at its start Gothic sends a message to every window and waits for all answers; one frozen program kept it from starting.
static int g_sent, g_sentTimed; static UINT g_timedFlags, g_timedMs;
static LRESULT WINAPI FakeSend(HWND, UINT, WPARAM, LPARAM) { ++g_sent; return 7; }
static LRESULT WINAPI FakeSendTimed(HWND, UINT, WPARAM, LPARAM, UINT flags, UINT ms, PDWORD_PTR) { ++g_sentTimed; g_timedFlags = flags; g_timedMs = ms; return 0; }
static void test_broadcast_does_not_wait_for_frozen_windows() {
    g_sent = g_sentTimed = 0;
    CHECK(SendWithoutHanging(HWND_BROADCAST, 0xC123, 0, 5, FakeSend, FakeSendTimed) == 0);
    CHECK(g_sent == 0 && g_sentTimed == 1);
    CHECK((g_timedFlags & SMTO_ABORTIFHUNG) && g_timedMs > 0 && g_timedMs <= 250);
    CHECK(SendWithoutHanging((HWND)0x1234, WM_USER, 1, 2, FakeSend, FakeSendTimed) == 7);   // to one window: as the game meant it
    CHECK(g_sent == 1 && g_sentTimed == 1);
}

// Final review: the focus guard patches Gothic's imports in both modes, so it has an off switch ([Window] FocusGuard).
static void test_focus_guard_switch() {
    CHECK(WantFocusGuard(true, 1));
    CHECK(!WantFocusGuard(true, 0));
    CHECK(!WantFocusGuard(false, 1));   // unknown exe: nothing is patched
}

// Alt-tab, part 2: in the background Gothic keeps running, re-centres the cursor (SetCursorPos, mouse look) and reads
// the mouse. Its frame waits while another program is in front; messages keep flowing; WM_QUIT ends the wait.
static int g_frontCalls = 0;
static bool FrontAfterThree() { return ++g_frontCalls > 3; }
static bool NeverFront() { ++g_frontCalls; return false; }
static void test_background_wait_returns_when_in_front() {
    g_frontCalls = 0;
    CHECK(WaitWhileInBackground(FrontAfterThree, 1));
    CHECK(g_frontCalls == 4);
}
static void test_background_wait_ends_on_quit_and_keeps_it() {
    g_frontCalls = 0;
    PostQuitMessage(7);
    CHECK(!WaitWhileInBackground(NeverFront, 1));   // false: ended by WM_QUIT, not by coming to the front
    MSG m = {};
    bool quit = false;   // WM_QUIT comes only once the queue is otherwise empty: read until it shows up
    while (!quit && PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) quit = m.message == WM_QUIT && m.wParam == 7;
    CHECK(quit);
}
// Phase 1D Task 7: a model draw's screen box for the snapshot's #model rows
static void test_draw_screen_box() {
    // 2 vertices (fvf XYZ|NORMAL|TEX1 = 32 bytes) at view x = -1 and +1, y 0, z 2; proj: x' = x, y' = y, w = z
    float vb[2][8] = {{-1, 0, 2}, {1, 1, 2}};
    const float wvp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0};
    const float vp[4] = {0, 0, 100, 50};
    float box[4] = {};
    CHECK(DrawScreenBox((const uint8_t*)vb, 0x112, 2, wvp, vp, box));
    CHECK(box[0] == 25 && box[2] == 75);                 // x/w = -0.5 .. 0.5 -> 25 .. 75
    CHECK(box[1] == 12.5f && box[3] == 25);             // y/w = 0.5 .. 0 -> 12.5 .. 25 (screen y down)
    vb[0][2] = vb[1][2] = -2;                            // behind the camera
    CHECK(!DrawScreenBox((const uint8_t*)vb, 0x112, 2, wvp, vp, box));
    float wide[2][8] = {{-100, 0, 1}, {100, 0, 1}};      // spills off screen: clamped to the viewport
    CHECK(DrawScreenBox((const uint8_t*)wide, 0x112, 2, wvp, vp, box));
    CHECK(box[0] == 0 && box[2] == 100);
}

static void test_pause_policy() {
    CHECK(ShouldPauseInBackground(true, true, false));    // was in front, another program is now
    CHECK(!ShouldPauseInBackground(true, false, false));  // startup: the launcher is in front
    CHECK(!ShouldPauseInBackground(true, true, true));
    CHECK(!ShouldPauseInBackground(false, true, false));  // [Window] PauseInBackground=0
}

// Session 6: paused, the mouse froze. DirectInput routes mouse input through the game thread (sent messages / hook
// calls); the wait must handle them as they arrive, not once per sleep step.
static volatile LONG g_sentAt = 0, g_handledAt = 0;
static LRESULT CALLBACK SentProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP + 7) { InterlockedExchange(&g_handledAt, (LONG)GetTickCount()); return 1; }
    return DefWindowProcA(h, m, w, l);
}
static HWND g_sentWnd = nullptr;
static DWORD WINAPI SendLater(LPVOID) {
    Sleep(30);
    InterlockedExchange(&g_sentAt, (LONG)GetTickCount());
    SendMessageA(g_sentWnd, WM_APP + 7, 0, 0);
    return 0;
}
static bool HandledYet() { return g_handledAt != 0; }
static void test_background_wait_handles_sent_messages_promptly() {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = SentProc; wc.hInstance = GetModuleHandleA(nullptr); wc.lpszClassName = "sent_test";
    RegisterClassA(&wc);
    g_sentWnd = CreateWindowA("sent_test", "", 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    g_sentAt = g_handledAt = 0;
    HANDLE th = CreateThread(nullptr, 0, SendLater, nullptr, 0, nullptr);
    CHECK(WaitWhileInBackground(HandledYet, 250));   // a long step: only a prompt wake-up handles it in time
    WaitForSingleObject(th, 2000);
    CloseHandle(th);
    LONG lag = g_handledAt - g_sentAt;
    printf("  sent-message lag %ld ms\n", lag);
    CHECK(g_handledAt != 0 && lag < 100);
    DestroyWindow(g_sentWnd);
}

static void test_snapshot_keys() {
    CHECK(SnapshotChordDown(true, false, false, false));    // Keypad minus alone
    CHECK(SnapshotChordDown(true, false, false, true));     // also while running with Shift held
    CHECK(SnapshotChordDown(false, true, true, true));      // Ctrl+Shift+F12 still works
    CHECK(!SnapshotChordDown(false, true, false, true));
    CHECK(!SnapshotChordDown(false, false, false, false));
}
int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    g_hwnd = MakeWindow();
    RUN(test_snapshot_keys);
    RUN(test_flip_chain);
    if (!g_back) { printf("no back buffer - stopping\nFAILED\n"); return 1; }
    RUN(test_offscreen_lock_unlock_roundtrip);
    RUN(test_mip_chain_and_dxt_desc);
    RUN(test_color_key_blt);
    RUN(test_lock_write_blt_to_backbuffer);
    RUN(test_dxt_texture_upload);
    RUN(test_colorfill_backbuffer);
    RUN(test_enum_display_modes_includes_desktop);
    RUN(test_enum_display_modes_lists_32bit_first);
    RUN(test_log_distinct_logs_each_line_once);
    RUN(test_gamma_control_face);
    RUN(test_device_identifier);
    RUN(test_enum_devices_offers_tnl_hal);
    RUN(test_enum_texture_formats_includes_dxt);
    RUN(test_fvf_decode);
    RUN(test_draw_indexed_xyzrhw);
    RUN(test_draw_xyz_with_transforms);
    RUN(test_vertex_buffer_lock_draw);
    RUN(test_alpha_test_and_blend_states);
    RUN(test_fog_table_and_vertex);
    RUN(test_fixed_function_light);
    RUN(test_textured_draw_uses_stage_state);
    RUN(test_unimplemented_methods_return_safely);
    RUN(test_mode_d3d12_creates_ours);
    RUN(test_set_display_mode_resizes_backbuffer);
    RUN(test_window_survives_focus_loss);
    RUN(test_gamma_ramp_applies);
    RUN(test_launch_clears_old_snapshots);
    RUN(test_snapshot_writes_bmp);
    RUN(test_capture_back_buffer_through_d3d7);
    RUN(test_patch_vtable_slot);
    RUN(test_fullscreen_without_mode_change_is_borderless);
    RUN(test_fit_rect_keeps_aspect);
    RUN(test_video_frame_is_stretched_on_unlock);
    RUN(test_patch_import_redirects_calls);
    RUN(test_focus_grab_policy);
    RUN(test_event_loop_never_sees_another_program_in_front);
    RUN(test_focus_guard_show_window_does_not_activate_when_refused);
    RUN(test_primary_without_window_keeps_presenting);
    RUN(test_renderer_recreate_does_not_leak);
    RUN(test_blits_do_not_use_up_the_log_budget);
    RUN(test_broadcast_does_not_wait_for_frozen_windows);
    RUN(test_focus_guard_switch);
    RUN(test_background_wait_returns_when_in_front);
    RUN(test_background_wait_ends_on_quit_and_keeps_it);
    RUN(test_pause_policy);
    RUN(test_draw_screen_box);
    RUN(test_background_wait_handles_sent_messages_promptly);
    printf(g_failed ? "FAILED (%d)\n" : "ALL PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
