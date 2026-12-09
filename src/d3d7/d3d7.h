// Direct3D 7 on the rd backend: IDirect3D7, IDirect3DDevice7 (fixed-function state -> rd::DrawState), IDirect3DVertexBuffer7.
#pragma once
#include "d3d7/ddraw7.h"
#include "d3d7/fvf.h"
#include <vector>

class D3D7 : public Stub_IDirect3D7 {
public:
    DDraw* dd = nullptr;   // owns this object; references are forwarded to it
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override { return dd->QueryInterface(riid, ppv); }
    ULONG STDMETHODCALLTYPE AddRef() override { return dd->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return dd->Release(); }
    HRESULT STDMETHODCALLTYPE EnumDevices(LPD3DENUMDEVICESCALLBACK7 cb, LPVOID ctx) override;
    HRESULT STDMETHODCALLTYPE CreateDevice(REFCLSID c, LPDIRECTDRAWSURFACE7 s, LPDIRECT3DDEVICE7* out) override;
    HRESULT STDMETHODCALLTYPE CreateVertexBuffer(LPD3DVERTEXBUFFERDESC d, LPDIRECT3DVERTEXBUFFER7* out, DWORD) override;
    HRESULT STDMETHODCALLTYPE EnumZBufferFormats(REFCLSID, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override;
    HRESULT STDMETHODCALLTYPE EvictManagedTextures() override { return D3D_OK; }
};

class VertexBuffer7 : public Stub_IDirect3DVertexBuffer7 {
public:
    LONG ref = 1;
    D3DVERTEXBUFFERDESC desc = {};
    FvfLayout layout;
    std::vector<uint8_t> mem;   // draws copy from here at draw time, so DISCARD / NOOVERWRITE need no renaming
    bool locked = false;
    static VertexBuffer7* From(IDirect3DVertexBuffer7* v) { return v ? static_cast<VertexBuffer7*>(static_cast<Stub_IDirect3DVertexBuffer7*>(v)) : nullptr; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Lock(DWORD f, LPVOID* p, LPDWORD size) override;
    HRESULT STDMETHODCALLTYPE Unlock() override;
    HRESULT STDMETHODCALLTYPE GetVertexBufferDesc(LPD3DVERTEXBUFFERDESC d) override;
    HRESULT STDMETHODCALLTYPE Optimize(LPDIRECT3DDEVICE7, DWORD) override { return D3D_OK; }
};

class Device7 : public Stub_IDirect3DDevice7 {
public:
    LONG ref = 1;
    D3D7* d3d = nullptr;
    Surface* rt = nullptr;
    DWORD rs[256] = {};
    DWORD tss[8][32] = {};
    D3DMATRIX world, view, proj, texm[8];
    D3DVIEWPORT7 vp = {};
    D3DMATERIAL7 material = {};
    struct LightSlot { D3DLIGHT7 l; bool set = false, on = false; };
    std::vector<LightSlot> lights;
    Surface* tex[8] = {};
    std::vector<rd::Vtx> verts;   // scratch: fetched vertices
    std::vector<uint16_t> idx;    // scratch: list indices
    rd::DrawState state;

    Device7();
    ~Device7();
    void BuildState(rd::DrawState& s, const FvfLayout& l);
    HRESULT DrawImpl(D3DPRIMITIVETYPE pt, DWORD fvf, const uint8_t* v, DWORD nv, const WORD* index, DWORD ni);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetCaps(LPD3DDEVICEDESC7 d) override;
    HRESULT STDMETHODCALLTYPE EnumTextureFormats(LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override;
    HRESULT STDMETHODCALLTYPE BeginScene() override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE EndScene() override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE GetDirect3D(LPDIRECT3D7* p) override;
    HRESULT STDMETHODCALLTYPE SetRenderTarget(LPDIRECTDRAWSURFACE7 s, DWORD) override;
    HRESULT STDMETHODCALLTYPE GetRenderTarget(LPDIRECTDRAWSURFACE7* s) override;
    HRESULT STDMETHODCALLTYPE Clear(DWORD n, LPD3DRECT r, DWORD f, D3DCOLOR c, D3DVALUE z, DWORD) override;
    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) override;
    HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) override;
    HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE t, LPD3DMATRIX m) override;
    HRESULT STDMETHODCALLTYPE SetViewport(LPD3DVIEWPORT7 v) override;
    HRESULT STDMETHODCALLTYPE GetViewport(LPD3DVIEWPORT7 v) override;
    HRESULT STDMETHODCALLTYPE SetMaterial(LPD3DMATERIAL7 m) override;
    HRESULT STDMETHODCALLTYPE GetMaterial(LPD3DMATERIAL7 m) override;
    HRESULT STDMETHODCALLTYPE SetLight(DWORD i, LPD3DLIGHT7 l) override;
    HRESULT STDMETHODCALLTYPE GetLight(DWORD i, LPD3DLIGHT7 l) override;
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE s, DWORD v) override;
    HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE s, LPDWORD v) override;
    HRESULT STDMETHODCALLTYPE PreLoad(LPDIRECTDRAWSURFACE7 s) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE pt, DWORD fvf, LPVOID v, DWORD nv, DWORD) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE pt, DWORD fvf, LPVOID v, DWORD nv, LPWORD i, DWORD ni, DWORD) override;
    HRESULT STDMETHODCALLTYPE SetClipStatus(LPD3DCLIPSTATUS) override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE GetClipStatus(LPD3DCLIPSTATUS c) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitiveVB(D3DPRIMITIVETYPE pt, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD nv, DWORD) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveVB(D3DPRIMITIVETYPE pt, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD nv, LPWORD i, DWORD ni, DWORD) override;
    HRESULT STDMETHODCALLTYPE GetTexture(DWORD st, LPDIRECTDRAWSURFACE7* t) override;
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD st, LPDIRECTDRAWSURFACE7 t) override;
    HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD st, D3DTEXTURESTAGESTATETYPE s, LPDWORD v) override;
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD st, D3DTEXTURESTAGESTATETYPE s, DWORD v) override;
    HRESULT STDMETHODCALLTYPE ValidateDevice(LPDWORD passes) override { if (passes) *passes = 1; return D3D_OK; }
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD i, BOOL on) override;
    HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD i, BOOL* on) override;
};

IUnknown* CreateD3D7(DDraw* dd);
