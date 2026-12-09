// Tests for our DirectDraw 7 / Direct3D 7 objects on the rd backend (hidden window, nothing is shown or focused).
#include "common.h"
#include "d3d7/ddraw7.h"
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

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    g_hwnd = MakeWindow();
    RUN(test_flip_chain);
    if (!g_back) { printf("no back buffer - stopping\nFAILED\n"); return 1; }
    RUN(test_offscreen_lock_unlock_roundtrip);
    RUN(test_mip_chain_and_dxt_desc);
    RUN(test_color_key_blt);
    RUN(test_lock_write_blt_to_backbuffer);
    RUN(test_dxt_texture_upload);
    RUN(test_colorfill_backbuffer);
    RUN(test_enum_display_modes_includes_desktop);
    RUN(test_gamma_control_face);
    RUN(test_device_identifier);
    printf(g_failed ? "FAILED (%d)\n" : "ALL PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
