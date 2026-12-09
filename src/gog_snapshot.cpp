#include "gog_snapshot.h"
#include "snapshot.h"
#include "focus_guard.h"
#include "d3d7/pixfmt.h"

bool PatchVtableSlot(void* obj, int slot, void* fn, void** orig) {
    if (!obj || !fn || !orig) return false;
    void** vt = *(void***)obj;
    if (vt[slot] == fn) return false;
    DWORD old;
    if (!VirtualProtect(&vt[slot], sizeof(void*), PAGE_READWRITE, &old)) return false;
    *orig = vt[slot];
    vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), &vt[slot], sizeof(void*));
    return true;
}

bool CaptureBackBuffer(IDirectDrawSurface7* primary, std::vector<uint32_t>& px, UINT& w, UINT& h) {
    if (!primary) return false;
    IDirectDrawSurface7* back = nullptr;
    DDSCAPS2 caps = {DDSCAPS_BACKBUFFER};
    if (FAILED(primary->GetAttachedSurface(&caps, &back)) || !back) return false;
    DDSURFACEDESC2 d = {};
    d.dwSize = sizeof(d);
    bool ok = false;
    HRESULT hr = back->Lock(nullptr, &d, DDLOCK_WAIT | DDLOCK_READONLY, nullptr);
    if (SUCCEEDED(hr)) {
        w = d.dwWidth; h = d.dwHeight;
        px.resize((size_t)w * h);
        ok = ToD3DColor(d.ddpfPixelFormat, (const uint8_t*)d.lpSurface, d.lPitch, w, h, false, 0, 0, px.data());
        back->Unlock(nullptr);
        if (!ok) Log("snapshot: back buffer format %s not convertible", PfStr(d.ddpfPixelFormat).c_str());
    } else {
        Log("snapshot: back buffer Lock failed %08lX", hr);
    }
    back->Release();
    return ok;
}

namespace {
const int kSlotCreateSurface = 6;   // IDirectDraw7: QI, AddRef, Release, Compact, CreateClipper, CreatePalette, CreateSurface
const int kSlotFlip = 11;           // IDirectDrawSurface7: ..., EnumOverlayZOrders (10), Flip (11)
typedef HRESULT(WINAPI* CreateEx_t)(GUID*, void**, REFIID, IUnknown*);
typedef HRESULT(WINAPI* CreateSurface_t)(IDirectDraw7*, DDSURFACEDESC2*, IDirectDrawSurface7**, IUnknown*);
typedef HRESULT(WINAPI* Flip_t)(IDirectDrawSurface7*, IDirectDrawSurface7*, DWORD);
CreateEx_t g_createEx = nullptr;
CreateSurface_t g_createSurface = nullptr;
Flip_t g_flip = nullptr;

HRESULT WINAPI G_Flip(IDirectDrawSurface7* self, IDirectDrawSurface7* target, DWORD flags) {
    if (SnapshotKeyPressed()) {
        DDSCAPS2 c = {};
        if (SUCCEEDED(self->GetCaps(&c)) && (c.dwCaps & DDSCAPS_PRIMARYSURFACE)) {
            std::vector<uint32_t> px;
            UINT w = 0, h = 0;
            if (CaptureBackBuffer(self, px, w, h)) SaveSnapshot(px.data(), w, h);
        }
    }
    HRESULT hr = g_flip(self, target, flags);
    NoteForeground();   // after the frame is out (see ddraw7.cpp PresentFrame)
    return hr;
}

HRESULT WINAPI G_CreateSurface(IDirectDraw7* self, DDSURFACEDESC2* d, IDirectDrawSurface7** out, IUnknown* u) {
    HRESULT hr = g_createSurface(self, d, out, u);
    if (SUCCEEDED(hr) && out && *out && d && (d->dwFlags & DDSD_CAPS) && (d->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE)) {
        void* orig = nullptr;
        if (PatchVtableSlot(*out, kSlotFlip, (void*)&G_Flip, &orig)) { g_flip = (Flip_t)orig; Log("snapshot: Flip hooked (gog mode)"); }
    }
    return hr;
}

HRESULT WINAPI G_DirectDrawCreateEx(GUID* g, void** out, REFIID riid, IUnknown* u) {
    HRESULT hr = g_createEx(g, out, riid, u);
    if (SUCCEEDED(hr) && out && *out && riid == IID_IDirectDraw7) {
        void* orig = nullptr;
        if (PatchVtableSlot(*out, kSlotCreateSurface, (void*)&G_CreateSurface, &orig)) g_createSurface = (CreateSurface_t)orig;
    }
    return hr;
}
}  // namespace

void InstallGogSnapshot(void** fn) {
    g_createEx = (CreateEx_t)fn[7];
    fn[7] = (void*)&G_DirectDrawCreateEx;
}
