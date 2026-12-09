#include "d3d7_trace.h"
#include "common.h"
#include <ddraw.h>
#include <d3d.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "d3d7/com_methods.h"

namespace {
struct Slot { std::string iface, method; volatile LONG count = 0; };
CRITICAL_SECTION g_cs;
bool g_csInit = false;
std::map<std::pair<void**, int>, void*> g_orig;    // (vtable, slot) -> original function
std::vector<void**> g_wrapped;                      // vtables already patched
std::vector<Slot*> g_slots;                         // counters (never freed: thunks point at them)
std::map<std::string, uint32_t> g_values;           // "kind detail" -> count
uint32_t g_flips = 0;

struct Lock {
    Lock() { if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = true; } EnterCriticalSection(&g_cs); }
    ~Lock() { LeaveCriticalSection(&g_cs); }
};

void Value(const char* fmt, ...) {
    char buf[256];
    va_list a; va_start(a, fmt); vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    Lock l;
    if (g_values.size() < 4000 || g_values.count(buf)) ++g_values[buf];
}

void* Orig(void* self, const char* iface, const char* method, const char* const* names, int n) {
    int slot = 0;
    while (slot < n && strcmp(names[slot], method)) ++slot;
    Lock l;
    auto it = g_orig.find({*(void***)self, slot});
    return it == g_orig.end() ? nullptr : it->second;
}
#define ORIG(T, iface, method) ((T)Orig(self, #iface, #method, kMethods_##iface, (int)(sizeof(kMethods_##iface) / sizeof(char*))))
#define WRAP(obj, iface) TraceWrap(obj, #iface, kMethods_##iface, (int)(sizeof(kMethods_##iface) / sizeof(char*)))

void WrapByIid(REFIID riid, void* obj) {
    if (!obj) return;
    if (riid == IID_IDirectDraw7) WRAP(obj, IDirectDraw7);
    else if (riid == IID_IDirectDraw4) WRAP(obj, IDirectDraw4);
    else if (riid == IID_IDirectDraw) WRAP(obj, IDirectDraw);
    else if (riid == IID_IDirect3D7) WRAP(obj, IDirect3D7);
    else if (riid == IID_IDirect3D3) WRAP(obj, IDirect3D3);
    else if (riid == IID_IDirectDrawSurface7) WRAP(obj, IDirectDrawSurface7);
    else if (riid == IID_IDirectDrawSurface4) WRAP(obj, IDirectDrawSurface4);
    else if (riid == IID_IDirectDrawSurface) WRAP(obj, IDirectDrawSurface);
    else if (riid == IID_IDirectDrawGammaControl) WRAP(obj, IDirectDrawGammaControl);
    else Value("qi-other %08lX-%04X", riid.Data1, riid.Data2);
}

// ---- detours (stdcall, `this` first) ----
HRESULT WINAPI D_QI(void* self, REFIID riid, void** ppv) {
    // QueryInterface is slot 0 of every interface: find the original by vtable only
    void* o; { Lock l; auto it = g_orig.find({*(void***)self, 0}); o = it == g_orig.end() ? nullptr : it->second; }
    HRESULT hr = ((HRESULT(WINAPI*)(void*, REFIID, void**))o)(self, riid, ppv);
    Value("qi %08lX hr=%08lX", riid.Data1, hr);
    if (SUCCEEDED(hr) && ppv) WrapByIid(riid, *ppv);
    return hr;
}
HRESULT WINAPI D_CreateSurface(void* self, DDSURFACEDESC2* d, IDirectDrawSurface7** out, IUnknown* u) {
    HRESULT hr = ORIG(HRESULT(WINAPI*)(void*, DDSURFACEDESC2*, IDirectDrawSurface7**, IUnknown*), IDirectDraw7, CreateSurface)(self, d, out, u);
    if (d) Value("surface caps=%08lX caps2=%08lX flags=%08lX pf=%08lX fourcc=%08lX bpp=%lu mips=%lu %lux%lu hr=%08lX",
                 d->ddsCaps.dwCaps, d->ddsCaps.dwCaps2, d->dwFlags, (d->dwFlags & DDSD_PIXELFORMAT) ? d->ddpfPixelFormat.dwFlags : 0,
                 (d->dwFlags & DDSD_PIXELFORMAT) ? d->ddpfPixelFormat.dwFourCC : 0,
                 (d->dwFlags & DDSD_PIXELFORMAT) ? d->ddpfPixelFormat.dwRGBBitCount : 0,
                 (d->dwFlags & DDSD_MIPMAPCOUNT) ? d->dwMipMapCount : 0, d->dwWidth, d->dwHeight, hr);
    if (SUCCEEDED(hr) && out) WRAP(*out, IDirectDrawSurface7);
    return hr;
}
HRESULT WINAPI D_SetCoop(void* self, HWND h, DWORD f) {
    Value("coop flags=%08lX", f);
    return ORIG(HRESULT(WINAPI*)(void*, HWND, DWORD), IDirectDraw7, SetCooperativeLevel)(self, h, f);
}
HRESULT WINAPI D_SetMode(void* self, DWORD w, DWORD h, DWORD bpp, DWORD rate, DWORD f) {
    Value("displaymode %lux%lux%lu rate=%lu flags=%08lX", w, h, bpp, rate, f);
    return ORIG(HRESULT(WINAPI*)(void*, DWORD, DWORD, DWORD, DWORD, DWORD), IDirectDraw7, SetDisplayMode)(self, w, h, bpp, rate, f);
}
HRESULT WINAPI D_GetAttached(void* self, DDSCAPS2* c, IDirectDrawSurface7** out) {
    HRESULT hr = ORIG(HRESULT(WINAPI*)(void*, DDSCAPS2*, IDirectDrawSurface7**), IDirectDrawSurface7, GetAttachedSurface)(self, c, out);
    if (c) Value("getattached caps=%08lX hr=%08lX", c->dwCaps, hr);
    if (SUCCEEDED(hr) && out) WRAP(*out, IDirectDrawSurface7);
    return hr;
}
HRESULT WINAPI D_SurfLock(void* self, RECT* r, DDSURFACEDESC2* d, DWORD f, HANDLE e) {
    Value("surface lock flags=%08lX rect=%d", f, r != nullptr);
    return ORIG(HRESULT(WINAPI*)(void*, RECT*, DDSURFACEDESC2*, DWORD, HANDLE), IDirectDrawSurface7, Lock)(self, r, d, f, e);
}
HRESULT WINAPI D_Flip(void* self, IDirectDrawSurface7* s, DWORD f) {
    Value("flip flags=%08lX", f);
    uint32_t n = InterlockedIncrement((volatile LONG*)&g_flips);
    if (n == 600 || n % 6000 == 0) TraceDump("frames");
    return ORIG(HRESULT(WINAPI*)(void*, IDirectDrawSurface7*, DWORD), IDirectDrawSurface7, Flip)(self, s, f);
}
HRESULT WINAPI D_Blt(void* self, RECT* dr, IDirectDrawSurface7* src, RECT* sr, DWORD f, DDBLTFX* fx) {
    Value("blt flags=%08lX src=%d", f, src != nullptr);
    return ORIG(HRESULT(WINAPI*)(void*, RECT*, IDirectDrawSurface7*, RECT*, DWORD, DDBLTFX*), IDirectDrawSurface7, Blt)(self, dr, src, sr, f, fx);
}
HRESULT WINAPI D_CreateDevice(void* self, REFCLSID c, IDirectDrawSurface7* s, IDirect3DDevice7** out) {
    HRESULT hr = ORIG(HRESULT(WINAPI*)(void*, REFCLSID, IDirectDrawSurface7*, IDirect3DDevice7**), IDirect3D7, CreateDevice)(self, c, s, out);
    Value("createdevice %s hr=%08lX", c == IID_IDirect3DTnLHalDevice ? "TnLHal" : c == IID_IDirect3DHALDevice ? "HAL" : "other", hr);
    if (SUCCEEDED(hr) && out) WRAP(*out, IDirect3DDevice7);
    return hr;
}
std::map<void*, DWORD> g_vbFvf;
HRESULT WINAPI D_CreateVB(void* self, D3DVERTEXBUFFERDESC* d, IDirect3DVertexBuffer7** out, DWORD f) {
    HRESULT hr = ORIG(HRESULT(WINAPI*)(void*, D3DVERTEXBUFFERDESC*, IDirect3DVertexBuffer7**, DWORD), IDirect3D7, CreateVertexBuffer)(self, d, out, f);
    if (d) Value("vb caps=%08lX fvf=%08lX", d->dwCaps, d->dwFVF);
    if (SUCCEEDED(hr) && out && d) { { Lock l; g_vbFvf[*out] = d->dwFVF; } WRAP(*out, IDirect3DVertexBuffer7); }
    return hr;
}
HRESULT WINAPI D_SetRS(void* self, D3DRENDERSTATETYPE s, DWORD v) {
    Value("rs %d=%08lX", (int)s, v);
    return ORIG(HRESULT(WINAPI*)(void*, D3DRENDERSTATETYPE, DWORD), IDirect3DDevice7, SetRenderState)(self, s, v);
}
HRESULT WINAPI D_SetTSS(void* self, DWORD st, D3DTEXTURESTAGESTATETYPE t, DWORD v) {
    Value("tss %lu %d=%08lX", st, (int)t, v);
    return ORIG(HRESULT(WINAPI*)(void*, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD), IDirect3DDevice7, SetTextureStageState)(self, st, t, v);
}
HRESULT WINAPI D_SetTransform(void* self, D3DTRANSFORMSTATETYPE t, D3DMATRIX* m) {
    Value("transform %d", (int)t);
    return ORIG(HRESULT(WINAPI*)(void*, D3DTRANSFORMSTATETYPE, D3DMATRIX*), IDirect3DDevice7, SetTransform)(self, t, m);
}
HRESULT WINAPI D_DP(void* self, D3DPRIMITIVETYPE p, DWORD fvf, void* v, DWORD n, DWORD f) {
    Value("draw DrawPrimitive prim=%d fvf=%08lX", (int)p, fvf);
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, DWORD, void*, DWORD, DWORD), IDirect3DDevice7, DrawPrimitive)(self, p, fvf, v, n, f);
}
HRESULT WINAPI D_DIP(void* self, D3DPRIMITIVETYPE p, DWORD fvf, void* v, DWORD nv, WORD* i, DWORD ni, DWORD f) {
    Value("draw DrawIndexedPrimitive prim=%d fvf=%08lX", (int)p, fvf);
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, DWORD, void*, DWORD, WORD*, DWORD, DWORD), IDirect3DDevice7, DrawIndexedPrimitive)(self, p, fvf, v, nv, i, ni, f);
}
HRESULT WINAPI D_DPS(void* self, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA* d, DWORD n, DWORD f) {
    Value("draw DrawPrimitiveStrided prim=%d fvf=%08lX", (int)p, fvf);
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA*, DWORD, DWORD), IDirect3DDevice7, DrawPrimitiveStrided)(self, p, fvf, d, n, f);
}
HRESULT WINAPI D_DIPS(void* self, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA* d, DWORD nv, WORD* i, DWORD ni, DWORD f) {
    Value("draw DrawIndexedPrimitiveStrided prim=%d fvf=%08lX", (int)p, fvf);
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA*, DWORD, WORD*, DWORD, DWORD), IDirect3DDevice7, DrawIndexedPrimitiveStrided)(self, p, fvf, d, nv, i, ni, f);
}
DWORD VbFvf(void* vb) { Lock l; auto it = g_vbFvf.find(vb); return it == g_vbFvf.end() ? 0xFFFFFFFF : it->second; }
HRESULT WINAPI D_DPVB(void* self, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7* vb, DWORD s, DWORD n, DWORD f) {
    Value("draw DrawPrimitiveVB prim=%d fvf=%08lX", (int)p, VbFvf(vb));
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7*, DWORD, DWORD, DWORD), IDirect3DDevice7, DrawPrimitiveVB)(self, p, vb, s, n, f);
}
HRESULT WINAPI D_DIPVB(void* self, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7* vb, DWORD s, DWORD nv, WORD* i, DWORD ni, DWORD f) {
    Value("draw DrawIndexedPrimitiveVB prim=%d fvf=%08lX", (int)p, VbFvf(vb));
    return ORIG(HRESULT(WINAPI*)(void*, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7*, DWORD, DWORD, WORD*, DWORD, DWORD), IDirect3DDevice7, DrawIndexedPrimitiveVB)(self, p, vb, s, nv, i, ni, f);
}
HRESULT WINAPI D_VBLock(void* self, DWORD f, void** p, DWORD* sz) {
    Value("vb lock flags=%08lX", f);
    return ORIG(HRESULT(WINAPI*)(void*, DWORD, void**, DWORD*), IDirect3DVertexBuffer7, Lock)(self, f, p, sz);
}

struct Detour { const char* iface; const char* method; void* fn; };
const Detour kDetours[] = {
    {"IDirectDraw7", "CreateSurface", (void*)&D_CreateSurface},
    {"IDirectDraw7", "SetCooperativeLevel", (void*)&D_SetCoop},
    {"IDirectDraw7", "SetDisplayMode", (void*)&D_SetMode},
    {"IDirectDrawSurface7", "GetAttachedSurface", (void*)&D_GetAttached},
    {"IDirectDrawSurface7", "Lock", (void*)&D_SurfLock},
    {"IDirectDrawSurface7", "Flip", (void*)&D_Flip},
    {"IDirectDrawSurface7", "Blt", (void*)&D_Blt},
    {"IDirect3D7", "CreateDevice", (void*)&D_CreateDevice},
    {"IDirect3D7", "CreateVertexBuffer", (void*)&D_CreateVB},
    {"IDirect3DDevice7", "SetRenderState", (void*)&D_SetRS},
    {"IDirect3DDevice7", "SetTextureStageState", (void*)&D_SetTSS},
    {"IDirect3DDevice7", "SetTransform", (void*)&D_SetTransform},
    {"IDirect3DDevice7", "DrawPrimitive", (void*)&D_DP},
    {"IDirect3DDevice7", "DrawIndexedPrimitive", (void*)&D_DIP},
    {"IDirect3DDevice7", "DrawPrimitiveStrided", (void*)&D_DPS},
    {"IDirect3DDevice7", "DrawIndexedPrimitiveStrided", (void*)&D_DIPS},
    {"IDirect3DDevice7", "DrawPrimitiveVB", (void*)&D_DPVB},
    {"IDirect3DDevice7", "DrawIndexedPrimitiveVB", (void*)&D_DIPVB},
    {"IDirect3DVertexBuffer7", "Lock", (void*)&D_VBLock},
};

// Detours do their own counting through this, so every slot shows up in the dump.
void CountSlot(Slot* s) { InterlockedIncrement(&s->count); }

// The detour for a slot that has one: a tiny thunk counts, then jumps to the C detour.
uint8_t* MakeThunk(volatile LONG* counter, void* target) {
    auto t = (uint8_t*)VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return nullptr;
    t[0] = 0xF0; t[1] = 0xFF; t[2] = 0x05; *(volatile LONG**)(t + 3) = counter;   // lock inc dword [counter]
    t[7] = 0xE9; *(int32_t*)(t + 8) = (int32_t)((uintptr_t)target - (uintptr_t)(t + 12));
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    return t;
}

typedef HRESULT(WINAPI* CreateEx_t)(GUID*, void**, REFIID, IUnknown*);
typedef HRESULT(WINAPI* Create_t)(GUID*, IDirectDraw**, IUnknown*);
CreateEx_t g_createEx = nullptr;
Create_t g_create = nullptr;
HRESULT WINAPI T_DirectDrawCreateEx(GUID* g, void** out, REFIID riid, IUnknown* u) {
    HRESULT hr = g_createEx(g, out, riid, u);
    Value("DirectDrawCreateEx hr=%08lX", hr);
    if (SUCCEEDED(hr) && out) WrapByIid(riid, *out);
    return hr;
}
HRESULT WINAPI T_DirectDrawCreate(GUID* g, IDirectDraw** out, IUnknown* u) {
    HRESULT hr = g_create(g, out, u);
    Value("DirectDrawCreate hr=%08lX", hr);
    if (SUCCEEDED(hr) && out) WRAP(*out, IDirectDraw);
    return hr;
}
}  // namespace

bool TraceWrap(void* obj, const char* iface, const char* const* names, int n) {
    if (!obj) return false;
    void** vt = *(void***)obj;
    Lock l;
    for (void** w : g_wrapped) if (w == vt) return false;
    DWORD old;
    if (!VirtualProtect(vt, n * sizeof(void*), PAGE_READWRITE, &old)) return false;
    for (int i = 0; i < n; ++i) {
        Slot* s = new Slot{iface, names[i]};
        g_slots.push_back(s);
        g_orig[{vt, i}] = vt[i];
        void* target = vt[i];
        if (i == 0 && !strcmp(names[0], "QueryInterface") && strcmp(iface, "IFake")) target = (void*)&D_QI;
        for (const Detour& d : kDetours)
            if (!strcmp(d.iface, iface) && !strcmp(d.method, names[i])) target = d.fn;
        if (uint8_t* t = MakeThunk(&s->count, target)) vt[i] = t;
    }
    VirtualProtect(vt, n * sizeof(void*), old, &old);
    g_wrapped.push_back(vt);
    Log("trace: wrapped %s vtable %p (%d slots)", iface, vt, n);
    return true;
}

uint32_t TraceCount(const char* iface, const char* method) {
    Lock l;
    uint32_t c = 0;
    for (Slot* s : g_slots) if (s->iface == iface && s->method == method) c += s->count;
    return c;
}

void TraceDump(const char* reason) {
    Lock l;
    Log("trace dump (%s, %u flips) ----", reason, g_flips);
    std::map<std::string, uint32_t> sums;
    for (Slot* s : g_slots) if (s->count) sums[s->iface + "::" + s->method] += s->count;
    for (auto& e : sums) Log("trace %s %u", e.first.c_str(), e.second);
    for (auto& e : g_values) Log("value %s x%u", e.first.c_str(), e.second);
}

void TraceInstallExports(void** fn) {
    g_create = (Create_t)fn[5];
    g_createEx = (CreateEx_t)fn[7];
    fn[5] = (void*)&T_DirectDrawCreate;
    fn[7] = (void*)&T_DirectDrawCreateEx;
    Log("trace: D3D7 tracing on (DirectDrawCreate/Ex wrapped)");
}
