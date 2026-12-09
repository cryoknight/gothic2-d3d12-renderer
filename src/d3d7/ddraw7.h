// DirectDraw 7 COM objects on the rd backend (ported from the user's Drakan DirectDraw 4 implementation).
// Gothic uses: IDirectDraw7 (CreateSurface, display modes, caps), IDirectDrawSurface7 (flip chain, Z buffer,
// DXT1/DXT3/16-bit mip-mapped textures re-filled through Lock), IDirectDrawGammaControl.
#pragma once
#include "d3d7/com_stubs.h"
#include "rd/renderer.h"
#include <vector>

class DDraw;
class Surface;

class Clipper : public Stub_IDirectDrawClipper {
public:
    LONG ref = 1;
    HWND hwnd = nullptr;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE SetHWnd(DWORD, HWND h) override { hwnd = h; return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetHWnd(HWND* h) override { if (h) *h = hwnd; return DD_OK; }
    HRESULT STDMETHODCALLTYPE IsClipListChanged(BOOL* b) override { if (b) *b = FALSE; return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetClipList(LPRGNDATA, DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE Initialize(LPDIRECTDRAW, DWORD) override { return DD_OK; }
};

class Surface : public Stub_IDirectDrawSurface7, public Stub_IDirectDrawGammaControl {
public:
    LONG ref = 1;
    DDraw* dd = nullptr;
    DWORD caps = 0, caps2 = 0;
    DWORD w = 0, h = 0;
    DDPIXELFORMAT pf = {};
    LONG pitch = 0;
    std::vector<uint8_t> mem;              // CPU copy (textures, offscreen; render targets while locked)
    Surface* root = this;                  // mip-chain root
    int level = 0;
    std::vector<Surface*> chain;           // root only: mip levels 1..n (owned)
    Surface* backBuffer = nullptr;         // primary only (owned)
    Surface* zbuffer = nullptr;            // attached Z (referenced)
    Surface* owner = nullptr;              // primary for its back buffer, root for mip levels
    bool hasCK = false;
    DDCOLORKEY ck = {};
    rd::Tex* gpu = nullptr;                // root only
    std::vector<uint8_t> levelDirty;       // root only, per level
    bool locked = false;
    RECT lockRect = {};
    DWORD lockFlags = 0;
    WORD gamma[3][256];
    Clipper* clipper = nullptr;
    DWORD priority = 0, lod = 0;

    bool IsPrimary() const { return (caps & DDSCAPS_PRIMARYSURFACE) != 0; }
    bool IsZ() const { return (caps & DDSCAPS_ZBUFFER) != 0; }
    bool IsRT() const {
        return (caps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_BACKBUFFER)) != 0 || (owner && owner->IsPrimary()) ||
               ((caps & DDSCAPS_3DDEVICE) && !(caps & (DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER)));
    }
    void AllocMem();
    size_t RowBytes() const;               // bytes per row (DXT: per row of 4x4 blocks)
    DWORD Rows() const;                    // rows of memory (DXT: block rows)
    void MarkDirty();
    rd::Tex* GpuTexture();                 // uploads dirty levels; null for render targets and Z
    void ReleaseGpu();
    void FillDesc(DDSURFACEDESC2* d);
    HRESULT DoBlt(const RECT* dr, Surface* src, const RECT* sr, DWORD flags, const DDBLTFX* fx);
    IDirectDrawSurface7* S7() { return static_cast<IDirectDrawSurface7*>(this); }
    static Surface* From(IDirectDrawSurface7* s) { return s ? static_cast<Surface*>(static_cast<Stub_IDirectDrawSurface7*>(s)) : nullptr; }
    ~Surface();

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override;
    // IDirectDrawSurface7
    HRESULT STDMETHODCALLTYPE AddAttachedSurface(LPDIRECTDRAWSURFACE7 s) override;
    HRESULT STDMETHODCALLTYPE AddOverlayDirtyRect(LPRECT) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE Blt(LPRECT dr, LPDIRECTDRAWSURFACE7 src, LPRECT sr, DWORD flags, LPDDBLTFX fx) override;
    HRESULT STDMETHODCALLTYPE BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 src, LPRECT sr, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE DeleteAttachedSurface(DWORD, LPDIRECTDRAWSURFACE7 s) override;
    HRESULT STDMETHODCALLTYPE EnumAttachedSurfaces(LPVOID ctx, LPDDENUMSURFACESCALLBACK7 cb) override;
    HRESULT STDMETHODCALLTYPE EnumOverlayZOrders(DWORD, LPVOID, LPDDENUMSURFACESCALLBACK7) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE Flip(LPDIRECTDRAWSURFACE7, DWORD) override;
    HRESULT STDMETHODCALLTYPE GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE7* out) override;
    HRESULT STDMETHODCALLTYPE GetBltStatus(DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetCaps(LPDDSCAPS2 c) override;
    HRESULT STDMETHODCALLTYPE GetClipper(LPDIRECTDRAWCLIPPER* c) override;
    HRESULT STDMETHODCALLTYPE GetColorKey(DWORD f, LPDDCOLORKEY c) override;
    HRESULT STDMETHODCALLTYPE GetFlipStatus(DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetOverlayPosition(LPLONG, LPLONG) override { return DDERR_NOTAOVERLAYSURFACE; }
    HRESULT STDMETHODCALLTYPE GetPixelFormat(LPDDPIXELFORMAT p) override;
    HRESULT STDMETHODCALLTYPE GetSurfaceDesc(LPDDSURFACEDESC2 d) override;
    HRESULT STDMETHODCALLTYPE Initialize(LPDIRECTDRAW, LPDDSURFACEDESC2) override { return DDERR_ALREADYINITIALIZED; }
    HRESULT STDMETHODCALLTYPE IsLost() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE Lock(LPRECT r, LPDDSURFACEDESC2 d, DWORD f, HANDLE) override;
    HRESULT STDMETHODCALLTYPE Restore() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetClipper(LPDIRECTDRAWCLIPPER c) override;
    HRESULT STDMETHODCALLTYPE SetColorKey(DWORD f, LPDDCOLORKEY c) override;
    HRESULT STDMETHODCALLTYPE SetOverlayPosition(LONG, LONG) override { return DDERR_NOTAOVERLAYSURFACE; }
    HRESULT STDMETHODCALLTYPE Unlock(LPRECT) override;
    HRESULT STDMETHODCALLTYPE UpdateOverlayDisplay(DWORD) override { return DDERR_NOTAOVERLAYSURFACE; }
    HRESULT STDMETHODCALLTYPE GetDDInterface(LPVOID* p) override;
    HRESULT STDMETHODCALLTYPE PageLock(DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE PageUnlock(DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, LPVOID, DWORD, DWORD) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, LPVOID, LPDWORD) override { return DDERR_NOTFOUND; }
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetUniquenessValue(LPDWORD v) override { if (v) *v = 1; return DD_OK; }
    HRESULT STDMETHODCALLTYPE ChangeUniquenessValue() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetPriority(DWORD p) override { priority = p; return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetPriority(LPDWORD p) override { if (p) *p = priority; return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetLOD(DWORD l) override { lod = l; return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetLOD(LPDWORD l) override { if (l) *l = lod; return DD_OK; }
    // IDirectDrawGammaControl
    HRESULT STDMETHODCALLTYPE GetGammaRamp(DWORD, LPDDGAMMARAMP r) override;
    HRESULT STDMETHODCALLTYPE SetGammaRamp(DWORD, LPDDGAMMARAMP r) override;
};

class DDraw : public Stub_IDirectDraw7 {
public:
    LONG ref = 1;
    HWND hwnd = nullptr;
    DWORD coop = 0;
    DWORD modeW = 0, modeH = 0, modeBpp = 32;
    Surface* primary = nullptr;
    IUnknown* d3d = nullptr;               // IDirect3D7 face (Task 4)
    void ModeFormat(DDPIXELFORMAT& pf) const;
    HRESULT CreateSurfaceImpl(const DDSURFACEDESC2* d, Surface** out);
    IDirectDraw7* DD7() { return static_cast<IDirectDraw7*>(this); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Compact() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE CreateClipper(DWORD, LPDIRECTDRAWCLIPPER* c, IUnknown*) override;
    HRESULT STDMETHODCALLTYPE CreateSurface(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE7* s, IUnknown*) override;
    HRESULT STDMETHODCALLTYPE EnumDisplayModes(DWORD f, LPDDSURFACEDESC2 d, LPVOID ctx, LPDDENUMMODESCALLBACK2 cb) override;
    HRESULT STDMETHODCALLTYPE FlipToGDISurface() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetCaps(LPDDCAPS drv, LPDDCAPS hel) override;
    HRESULT STDMETHODCALLTYPE GetDisplayMode(LPDDSURFACEDESC2 d) override;
    HRESULT STDMETHODCALLTYPE GetFourCCCodes(LPDWORD n, LPDWORD codes) override;
    HRESULT STDMETHODCALLTYPE GetMonitorFrequency(LPDWORD f) override { if (f) *f = 60; return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetScanLine(LPDWORD l) override { if (l) *l = 0; return DDERR_VERTICALBLANKINPROGRESS; }
    HRESULT STDMETHODCALLTYPE GetVerticalBlankStatus(LPBOOL b) override { if (b) *b = TRUE; return DD_OK; }
    HRESULT STDMETHODCALLTYPE Initialize(GUID*) override { return DDERR_ALREADYINITIALIZED; }
    HRESULT STDMETHODCALLTYPE RestoreDisplayMode() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND h, DWORD f) override;
    HRESULT STDMETHODCALLTYPE SetDisplayMode(DWORD w, DWORD h, DWORD bpp, DWORD rate, DWORD f) override;
    HRESULT STDMETHODCALLTYPE WaitForVerticalBlank(DWORD, HANDLE) override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetAvailableVidMem(LPDDSCAPS2, LPDWORD total, LPDWORD free) override;
    HRESULT STDMETHODCALLTYPE RestoreAllSurfaces() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override { return DD_OK; }
    HRESULT STDMETHODCALLTYPE GetDeviceIdentifier(LPDDDEVICEIDENTIFIER2 id, DWORD) override;
    HRESULT STDMETHODCALLTYPE StartModeTest(LPSIZE, DWORD, DWORD) override { return DDERR_TESTFINISHED; }
    HRESULT STDMETHODCALLTYPE EvaluateMode(DWORD, DWORD* t) override { if (t) *t = 0; return DDERR_TESTFINISHED; }
};

HRESULT CreateDDraw7(IDirectDraw7** out);
extern DDraw* g_mainDD;
// Set by the Direct3D 7 implementation: creates the IDirect3D7 face for a DirectDraw object.
extern IUnknown* (*g_createD3D7)(DDraw* dd);
