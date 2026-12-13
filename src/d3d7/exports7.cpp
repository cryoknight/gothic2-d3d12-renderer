#include "d3d7/exports7.h"
#include "d3d7/ddraw7.h"
#include "crash_log.h"

static HRESULT WINAPI OurDirectDrawCreateEx(GUID* guid, LPVOID* out, REFIID iid, IUnknown* outer) {
    if (!out) return DDERR_INVALIDPARAMS;
    *out = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (iid != IID_IDirectDraw7) { Log("DirectDrawCreateEx: interface %08lX not supported", iid.Data1); return DDERR_INVALIDPARAMS; }
    IDirectDraw7* dd = nullptr;
    HRESULT hr = CreateDDraw7(&dd);
    Log("DirectDrawCreateEx(guid %p) -> %08lX (d3d12 renderer)", guid, hr);
    LogGameCallers("DirectDrawCreateEx");   // session 1C-7: which game code rebuilds the renderer while alt-tabbed
    *out = dd;
    return hr;
}

// One device: the primary display.
static HRESULT WINAPI OurEnumerateExA(LPDDENUMCALLBACKEXA cb, LPVOID ctx, DWORD) {
    if (!cb) return DDERR_INVALIDPARAMS;
    char desc[] = "Primary Display Driver", name[] = "display";
    cb(nullptr, desc, name, ctx, nullptr);
    return DD_OK;
}
static HRESULT WINAPI OurEnumerateExW(LPDDENUMCALLBACKEXW cb, LPVOID ctx, DWORD) {
    if (!cb) return DDERR_INVALIDPARAMS;
    wchar_t desc[] = L"Primary Display Driver", name[] = L"display";
    cb(nullptr, desc, name, ctx, nullptr);
    return DD_OK;
}
static HRESULT WINAPI OurEnumerateA(LPDDENUMCALLBACKA cb, LPVOID ctx) {
    if (!cb) return DDERR_INVALIDPARAMS;
    char desc[] = "Primary Display Driver", name[] = "display";
    cb(nullptr, desc, name, ctx);
    return DD_OK;
}
static HRESULT WINAPI OurEnumerateW(LPDDENUMCALLBACKW cb, LPVOID ctx) {
    if (!cb) return DDERR_INVALIDPARAMS;
    wchar_t desc[] = L"Primary Display Driver", name[] = L"display";
    cb(nullptr, desc, name, ctx);
    return DD_OK;
}

void InstallOwnExports(void** fn) {
    fn[7] = (void*)&OurDirectDrawCreateEx;
    fn[8] = (void*)&OurEnumerateA;
    fn[9] = (void*)&OurEnumerateExA;
    fn[10] = (void*)&OurEnumerateExW;
    fn[11] = (void*)&OurEnumerateW;
}
