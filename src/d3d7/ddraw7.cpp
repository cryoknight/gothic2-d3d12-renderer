#include "autotest.h"
#include "cauldron.h"
#include "experience.h"
#define NOMINMAX
#include "settings_screen.h"
#include "draw_origin.h"
#include "crash_log.h"
#include "d3d7/ddraw7.h"
#include "d3d7/pixfmt.h"
#include "d3d7/window.h"
#include "snapshot.h"
#include "d3d7/video_scale.h"
#include "focus_guard.h"
#include "texture_feed.h"
#include "render_link.h"
#include "ipc/g2ipc.h"
#include "world_frame.h"
#include "world_light.h"
#include "vob_probe.h"
#include "vob_mesh.h"
#include "vob_frame.h"
#include "preview_frame.h"
#include "model_frame.h"
#include "frame_profile.h"
#include "camera_trace.h"
#include <unordered_set>
#include <algorithm>
#include <set>
#include <string.h>

DDraw* g_mainDD = nullptr;

// Every present goes through here: Ctrl+Shift+F12 saves the frame. With [World] Source=engine a frame whose world
// came from g2render is saved as <time>-engine.bmp and the next frame, forced to the stream's world, as
// <time>-stream.bmp: the same camera within a frame, for tools/imgdiff.py.
static size_t LiveTextureCount();
static const wchar_t* GameDir() {   // the folder above system, with its backslash at the end
    static std::wstring dir;
    if (dir.empty()) {
        dir = ModuleDir();
        const size_t cut = dir.size() > 1 ? dir.find_last_of(L"\\/", dir.size() - 2) : std::wstring::npos;
        if (cut != std::wstring::npos) dir.resize(cut + 1);
    }
    return dir.c_str();
}
static void PresentFrame() {
    // the scene before gamma, like the gog-mode snapshot (read from GOG's back buffer), so the two compare 1:1
    static std::wstring s_pairStem;   // non-empty: this frame is the stream half of a pair
    const bool pairHalf = !s_pairStem.empty();
    SettingsScreenFrame(GameDir(), NowMs());
    const uint64_t between = WorldFrameBetween();   // Phase 2: g2render makes the picture halfway to this one
    uint64_t traffic = 0;
    if (const uint8_t* blob = LinkBlob(nullptr)) {   // all textures and meshes sent so far
        size_t size = 0;
        LinkBlob(&size);
        traffic = ((const TexRingHeader*)blob)->writePos + ((const TexRingHeader*)(blob + G2MeshRingOffset(size)))->writePos;
    }
    const bool hold = WorldFrameHoldPicture(NowMs(), traffic);   // after loading: the loading screen stays until the level is complete
    if (!hold && (pairHalf || SnapshotKeyPressed() || AutoTestTakeShot())) {
        UINT w = 0, h = 0;
        rd::GetRTSize(w, h);
        std::vector<uint32_t> px;
        const bool engine = !pairHalf && WorldFrameEnabled() && WorldFrameLastComposited();
        if (rd::ReadRT(RECT{0, 0, (LONG)w, (LONG)h}, px)) {
            if (pairHalf) SaveSnapshot(px.data(), w, h, s_pairStem + L"-stream");
            else if (engine) {
                s_pairStem = SnapshotStem();
                const std::wstring engineBmp = SaveSnapshot(px.data(), w, h, s_pairStem + L"-engine");
                if (between && rd::WaitWorldFence(between, 200) && rd::ReadWorldBetween(px)) SaveSnapshot(px.data(), w, h, s_pairStem + L"-between");
                if (!engineBmp.empty()) {   // the stream frame that follows also dumps how the engine lit each sampled vertex
                    LightDumpNextFrame((engineBmp.substr(0, engineBmp.size() - 11) + L"-light.csv").c_str());
                    CameraTraceWrite((engineBmp.substr(0, engineBmp.size() - 11) + L"-camera.csv").c_str());
                    HeroDumpWriteCurrent((engineBmp.substr(0, engineBmp.size() - 11) + L"-hero.bin").c_str());
                }
                VobProbeDumpMeshes();   // [Debug] VobProbe: the meshes seen so far (once)
                WorldFrameForceStreamOnce();
            } else {
                const std::wstring bmp = SaveSnapshot(px.data(), w, h);
                if (!bmp.empty()) {
                    CameraTraceWrite((bmp.substr(0, bmp.size() - 4) + L"-camera.csv").c_str());
                    HeroDumpWriteCurrent((bmp.substr(0, bmp.size() - 4) + L"-hero.bin").c_str());
                }
            }
        }
        if (pairHalf) s_pairStem.clear();
    }
    { ProfileScope p(kProfPresent);
      if (hold) { if (between) rd::WaitWorldFence(between, 1000); rd::SkipPresent(); }
      else if (between) rd::PresentWithBetween(between);
      else rd::Present(); }
    static uint32_t s_paced = 0;
    if (between && ++s_paced % 600 == 0) {
        const rd::PaceStats s = rd::PacingStats(true);
        const uint32_t shown = s.betweens + s.reals;
        Log("frame generation: %u pictures between and %u real ones, %u too late; %.2f ms apart, at most %.1f", s.betweens, s.reals, s.late,
            shown ? s.gapSum / shown : 0.0, s.gapMax);
    }
    AutoTestOnFrame();
    ExperienceOnFrame();
    CauldronsOnFrame();    // the world may be changed here: nothing is being drawn
    HangWatchBeat();       // a frame: the hang watchdog sees the game alive
    WorldFrameOnPresent();   // rd is done with the world targets: g2render may draw the next frame into them
    { ProfileScope p(kProfTexFeed); TextureFeedFlush(); }   // [World] Source=engine: re-filled world textures go to g2render
    { ProfileScope p(kProfVobEnd); VobFrameEndFrame(); ModelFrameEndFrame(NowMs()); PreviewFrameEndFrame(); }   // next packet's vob and model instances
    { ProfileScope p(kProfMeshFeed); MeshFeedFlush(); }     // and vob meshes requested this frame
    { ProfileScope p(kProfDrawOrigin); DrawOriginOnFrame(); }
    { ProfileScope p(kProfVobProbe); VobProbeOnFrame(); }
    {   // session 1C-8: frame time grew over half an hour; which stage, and which container grows with it
        char extra[160];
        sprintf_s(extra, "textures %zu live %zu, meshes %zu, light positions %zu", TextureFeedTrackedCount(),
                  LiveTextureCount(), MeshFeedCount(), LightPosCount());
        ProfileFrame(extra);
    }
    NoteForeground();   // after the frame is out: may wait (pause in the background) and dispatch the game's messages
}

// ================================================================= Clipper
HRESULT Clipper::QueryInterface(REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirectDrawClipper) { *ppv = this; AddRef(); return DD_OK; }
    *ppv = nullptr; return E_NOINTERFACE;
}
ULONG Clipper::Release() { LONG r = InterlockedDecrement(&ref); if (r == 0) { delete this; return 0; } return r; }

// ================================================================= Surface
static void IdentityGamma(WORD g[3][256]) { for (int i = 0; i < 256; i++) g[0][i] = g[1][i] = g[2][i] = (WORD)(i * 257); }

// Texture roots that hold pixels: the texture feed only reads surfaces still in this set.
static std::unordered_set<Surface*> g_liveTextures;
static size_t LiveTextureCount() { return g_liveTextures.size(); }

// TexReader for the texture feed: all levels of a texture surface (the IDirectDrawSurface7* a zCTexture holds),
// BC blocks as stored, other formats as D3DCOLOR.
static bool SurfaceTexels(void* s7, TexRecord* r, std::vector<uint8_t>* out) {
    Surface* s = Surface::From((IDirectDrawSurface7*)s7);
    if (!g_liveTextures.count(s)) { TextureFeedNoteReadFailure("not a live texture surface"); return false; }
    s = s->root;
    if (s->IsRT() || s->IsZ()) { TextureFeedNoteReadFailure("a render target or depth surface"); return false; }
    const DWORD bb = DxtBlockBytes(s->pf);
    r->w = s->w; r->h = s->h; r->levels = 1 + (uint32_t)s->chain.size();
    r->fmt = !bb ? G2TEX_BGRA8 : s->pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '1') ? G2TEX_BC1
           : (s->pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '2') || s->pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '3')) ? G2TEX_BC2 : G2TEX_BC3;
    out->clear();
    for (uint32_t l = 0; l < r->levels; ++l) {
        Surface* lv = l == 0 ? s : s->chain[l - 1];
        if (lv->mem.empty()) { TextureFeedNoteReadFailure(l ? "a mip level has no CPU copy" : "the top level has no CPU copy"); return false; }
        if (bb) { out->insert(out->end(), lv->mem.begin(), lv->mem.begin() + lv->RowBytes() * lv->Rows()); continue; }
        const size_t at = out->size();
        out->resize(at + (size_t)lv->w * lv->h * 4);
        if (!ToD3DColor(lv->pf, lv->mem.data(), lv->pitch, lv->w, lv->h, s->hasCK, s->ck.dwColorSpaceLowValue,
                        s->ck.dwColorSpaceHighValue, (uint32_t*)(out->data() + at))) {
            TextureFeedNoteReadFailure("its pixel format cannot be converted");
            return false;
        }
    }
    return true;
}
static const bool g_readerSet = (TextureFeedSetReader(&SurfaceTexels), true);

Surface::~Surface() {
    g_liveTextures.erase(this);
    ReleaseGpu();
    for (Surface* s : chain) { s->root = s; s->chain.clear(); delete s; }
    if (backBuffer) { delete backBuffer; backBuffer = nullptr; }
    if (zbuffer) zbuffer->Release();
    if (clipper) clipper->Release();
    if (dd && dd->primary == this) dd->primary = nullptr;
}

ULONG Surface::Release() {
    LONG r = InterlockedDecrement(&ref);
    if (r > 0) return r;
    if (owner) { ref = 0; return 0; }   // mip levels / back buffers live as long as their owner
    delete this;
    return 0;
}

HRESULT Surface::QueryInterface(REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirectDrawSurface7) { *ppv = S7(); AddRef(); return DD_OK; }
    if (riid == IID_IDirectDrawGammaControl) { *ppv = static_cast<IDirectDrawGammaControl*>(this); AddRef(); return DD_OK; }
    Log("Surface::QueryInterface %08lX-%04X not supported", riid.Data1, riid.Data2);
    *ppv = nullptr;
    return E_NOINTERFACE;
}

size_t Surface::RowBytes() const {
    if (DWORD bb = DxtBlockBytes(pf)) return (size_t)std::max<DWORD>(1, (w + 3) / 4) * bb;
    DWORD bpp = BytesPerPixel(pf);
    return ((size_t)w * (bpp ? bpp : 4) + 3) & ~(size_t)3;
}
DWORD Surface::Rows() const { return IsDxt(pf) ? std::max<DWORD>(1, (h + 3) / 4) : h; }

void Surface::AllocMem() {
    if (!mem.empty() || IsZ()) return;
    pitch = (LONG)RowBytes();
    mem.assign((size_t)pitch * Rows(), 0);
}

void Surface::MarkDirty() {
    Surface* r = root;
    if ((size_t)level < r->levelDirty.size()) r->levelDirty[level] = 1;
    else r->levelDirty.assign(1 + r->chain.size(), 1);
}

void Surface::ReleaseGpu() {
    if (root == this && gpu) { rd::DestroyTex(gpu); gpu = nullptr; }
}

rd::Tex* Surface::GpuTexture() {
    Surface* r = root;
    if (r != this) return r->GpuTexture();
    if (IsRT() || IsZ()) return nullptr;
    UINT levels = 1 + (UINT)chain.size();
    DWORD bb = DxtBlockBytes(pf);
    if (!gpu) {
        rd::TexFmt fmt = rd::TexFmt::RGBA8;
        if (bb) fmt = pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '1') ? rd::TexFmt::BC1
                    : (pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '2') || pf.dwFourCC == MAKEFOURCC('D', 'X', 'T', '3')) ? rd::TexFmt::BC2 : rd::TexFmt::BC3;
        gpu = rd::CreateTex(w, h, levels, fmt);
        levelDirty.assign(levels, 1);
        if (!gpu) return nullptr;
    }
    if (levelDirty.size() != levels) levelDirty.assign(levels, 1);
    static std::vector<uint32_t> tmp;
    for (UINT l = 0; l < levels; l++) {
        if (!levelDirty[l]) continue;
        levelDirty[l] = 0;
        Surface* s = l == 0 ? this : chain[l - 1];
        if (s->mem.empty()) s->AllocMem();
        if (bb) { rd::UploadTex(gpu, l, s->mem.data(), (UINT)s->pitch); continue; }
        tmp.resize((size_t)s->w * s->h);
        if (!ToD3DColor(s->pf, s->mem.data(), s->pitch, s->w, s->h, hasCK, ck.dwColorSpaceLowValue, ck.dwColorSpaceHighValue, tmp.data())) {
            LOG_ONCE("texture format %s not convertible", PfStr(s->pf).c_str());
            continue;
        }
        rd::UploadTex(gpu, l, tmp.data(), s->w * 4);
    }
    return gpu;
}

void Surface::FillDesc(DDSURFACEDESC2* d) {
    memset(d, 0, sizeof(*d));
    d->dwSize = sizeof(DDSURFACEDESC2);
    d->dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d->dwWidth = w; d->dwHeight = h;
    d->ddpfPixelFormat = pf;
    d->ddsCaps.dwCaps = caps;
    d->ddsCaps.dwCaps2 = caps2;
    if (!IsZ()) { d->dwFlags |= DDSD_PITCH; d->lPitch = pitch ? pitch : (LONG)RowBytes(); }
    if (root == this && !chain.empty()) { d->dwFlags |= DDSD_MIPMAPCOUNT; d->dwMipMapCount = 1 + (DWORD)chain.size(); }
    if (backBuffer) { d->dwFlags |= DDSD_BACKBUFFERCOUNT; d->dwBackBufferCount = 1; }
    if (hasCK) { d->dwFlags |= DDSD_CKSRCBLT; d->ddckCKSrcBlt = ck; }
}

HRESULT Surface::GetSurfaceDesc(LPDDSURFACEDESC2 d) { if (!d) return DDERR_INVALIDPARAMS; FillDesc(d); return DD_OK; }
HRESULT Surface::GetPixelFormat(LPDDPIXELFORMAT p) { if (!p) return DDERR_INVALIDPARAMS; *p = pf; return DD_OK; }
HRESULT Surface::GetCaps(LPDDSCAPS2 c) { if (!c) return DDERR_INVALIDPARAMS; memset(c, 0, sizeof(*c)); c->dwCaps = caps; c->dwCaps2 = caps2; return DD_OK; }
HRESULT Surface::GetDDInterface(LPVOID* p) { if (!p) return DDERR_INVALIDPARAMS; *p = dd->DD7(); dd->AddRef(); return DD_OK; }

HRESULT Surface::GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE7* out) {
    if (!c || !out) return DDERR_INVALIDPARAMS;
    Surface* found = nullptr;
    if ((c->dwCaps & DDSCAPS_BACKBUFFER) && backBuffer) found = backBuffer;
    else if ((c->dwCaps & DDSCAPS_ZBUFFER) && zbuffer) found = zbuffer;
    else if (c->dwCaps & DDSCAPS_MIPMAP) {
        Surface* r = root;
        if (level < (int)r->chain.size()) found = r->chain[level];
    } else if ((c->dwCaps & DDSCAPS_FLIP) && backBuffer) found = backBuffer;
    if (!found) { *out = nullptr; return DDERR_NOTFOUND; }
    found->AddRef();
    *out = found->S7();
    return DD_OK;
}

HRESULT Surface::AddAttachedSurface(LPDIRECTDRAWSURFACE7 s) {
    Surface* z = From(s);
    if (!z) return DDERR_INVALIDPARAMS;
    if (z->IsZ()) {
        z->AddRef();
        if (zbuffer) zbuffer->Release();
        zbuffer = z;
        return DD_OK;
    }
    Unimpl("Surface::AddAttachedSurface(non-Z)");
    return DDERR_CANNOTATTACHSURFACE;
}
HRESULT Surface::DeleteAttachedSurface(DWORD, LPDIRECTDRAWSURFACE7 s) {
    Surface* z = From(s);
    if (zbuffer && (!z || z == zbuffer)) { zbuffer->Release(); zbuffer = nullptr; return DD_OK; }
    return DDERR_SURFACENOTATTACHED;
}
HRESULT Surface::EnumAttachedSurfaces(LPVOID ctx, LPDDENUMSURFACESCALLBACK7 cb) {
    if (!cb) return DDERR_INVALIDPARAMS;
    std::vector<Surface*> list;
    if (backBuffer) list.push_back(backBuffer);
    if (zbuffer) list.push_back(zbuffer);
    if (root == this && !chain.empty()) list.push_back(chain[0]);
    else if (root != this && level < (int)root->chain.size()) list.push_back(root->chain[level]);
    for (Surface* s : list) {
        DDSURFACEDESC2 d; s->FillDesc(&d);
        s->AddRef();
        if (cb(s->S7(), &d, ctx) == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

HRESULT Surface::GetClipper(LPDIRECTDRAWCLIPPER* c) {
    if (!c) return DDERR_INVALIDPARAMS;
    *c = clipper;
    if (!clipper) return DDERR_NOCLIPPERATTACHED;
    clipper->AddRef();
    return DD_OK;
}
HRESULT Surface::SetClipper(LPDIRECTDRAWCLIPPER c) {
    Clipper* n = static_cast<Clipper*>(static_cast<Stub_IDirectDrawClipper*>(c));
    if (n) n->AddRef();
    if (clipper) clipper->Release();
    clipper = n;
    return DD_OK;
}
HRESULT Surface::GetColorKey(DWORD f, LPDDCOLORKEY c) {
    if (!c) return DDERR_INVALIDPARAMS;
    if (!(f & DDCKEY_SRCBLT) || !hasCK) return DDERR_NOCOLORKEY;
    *c = ck;
    return DD_OK;
}
HRESULT Surface::SetColorKey(DWORD f, LPDDCOLORKEY c) {
    if (!(f & DDCKEY_SRCBLT)) { Unimpl("Surface::SetColorKey(non-SRCBLT)"); return DD_OK; }
    if (c) { hasCK = true; ck = *c; if (!(f & DDCKEY_COLORSPACE)) ck.dwColorSpaceHighValue = ck.dwColorSpaceLowValue; }
    else hasCK = false;
    Surface* r = root;   // colour keys apply to the whole mip chain
    r->hasCK = hasCK; r->ck = ck;
    for (Surface* s : r->chain) { s->hasCK = hasCK; s->ck = ck; }
    if (r->gpu) r->levelDirty.assign(1 + r->chain.size(), 1);
    return DD_OK;
}

// ---- Lock / Unlock
HRESULT Surface::Lock(LPRECT r, LPDDSURFACEDESC2 d, DWORD f, HANDLE) {
    if (!d) return DDERR_INVALIDPARAMS;
    if (IsZ()) { Unimpl("Surface::Lock(Z)"); return DDERR_UNSUPPORTED; }
    if (locked) return DDERR_SURFACEBUSY;
    AllocMem();
    RECT full = {0, 0, (LONG)w, (LONG)h};
    lockRect = r ? *r : full;
    lockFlags = f;
    DWORD bpp = BytesPerPixel(pf);
    if (IsRT() && !(f & DDLOCK_WRITEONLY) && bpp) {
        std::vector<uint32_t> px;
        if (rd::ReadRT(lockRect, px))
            FromD3DColor(pf, px.data(), lockRect.right - lockRect.left, lockRect.bottom - lockRect.top,
                         mem.data() + (size_t)lockRect.top * pitch + (size_t)lockRect.left * bpp, pitch);
    }
    FillDesc(d);
    d->dwFlags |= DDSD_LPSURFACE | DDSD_PITCH;
    d->lPitch = pitch;
    size_t off = IsDxt(pf) ? (size_t)(lockRect.top / 4) * pitch + (size_t)(lockRect.left / 4) * DxtBlockBytes(pf)
                           : (size_t)lockRect.top * pitch + (size_t)lockRect.left * bpp;
    d->lpSurface = mem.data() + off;
    locked = true;
    return DD_OK;
}

HRESULT Surface::Unlock(LPRECT) {
    if (!locked) return DDERR_NOTLOCKED;
    locked = false;
    if (lockFlags & DDLOCK_READONLY) return DD_OK;
    if (IsRT()) {
        // write the locked rectangle back to the scene render target
        DWORD lw = lockRect.right - lockRect.left, lh = lockRect.bottom - lockRect.top, bpp = BytesPerPixel(pf);
        RECT vr;
        if (TakeVideoRect(mem.data(), mem.size(), bpp, vr) && ScaleVideos() && vr.left >= 0 && vr.top >= 0 &&
            vr.right <= (LONG)w && vr.bottom <= (LONG)h) {
            // a Bink frame at its native size: fill the target with it, aspect kept (see video_scale.h)
            UINT vw = vr.right - vr.left, vh = vr.bottom - vr.top;
            std::vector<uint32_t> vpx((size_t)vw * vh);
            if (ToD3DColor(pf, mem.data() + (size_t)vr.top * pitch + (size_t)vr.left * bpp, pitch, vw, vh, false, 0, 0, vpx.data())) {
                if (rd::Tex* t = rd::CreateTex(vw, vh, 1, rd::TexFmt::RGBA8)) {
                    RECT full = {0, 0, (LONG)w, (LONG)h};
                    rd::Clear(&full, 1, true, 0xFF000000, false, 0);
                    rd::UploadTex(t, 0, vpx.data(), vw * 4);
                    rd::Blit(t, RECT{0, 0, (LONG)vw, (LONG)vh}, FitRect(vw, vh, w, h), false, true);
                    rd::DestroyTex(t);
                }
            }
            if (IsPrimary()) PresentFrame();
            return DD_OK;
        }
        std::vector<uint32_t> px((size_t)lw * lh);
        if (bpp && ToD3DColor(pf, mem.data() + (size_t)lockRect.top * pitch + (size_t)lockRect.left * bpp, pitch, lw, lh, false, 0, 0, px.data())) {
            if (rd::Tex* t = rd::CreateTex(lw, lh, 1, rd::TexFmt::RGBA8)) {
                rd::UploadTex(t, 0, px.data(), lw * 4);
                rd::Blit(t, RECT{0, 0, (LONG)lw, (LONG)lh}, lockRect, false, false);
                rd::DestroyTex(t);
            }
        }
        if (IsPrimary()) PresentFrame();
        return DD_OK;
    }
    MarkDirty();
    if (caps & DDSCAPS_TEXTURE) {
        g_liveTextures.insert(root);
        TextureFeedDirty(root->S7());
    }
    return DD_OK;
}

// ---- Blt
static void CpuBlit(Surface* dst, const RECT& dr, Surface* src, const RECT& sr, bool keyed) {
    dst->AllocMem(); src->AllocMem();
    LONG dw = dr.right - dr.left, dh = dr.bottom - dr.top, sw = sr.right - sr.left, sh = sr.bottom - sr.top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    DWORD dbpp = BytesPerPixel(dst->pf), sbpp = BytesPerPixel(src->pf);
    if (!dbpp || !sbpp) { Unimpl("Surface::Blt(compressed CPU blit)"); return; }
    bool sameFmt = dbpp == sbpp && dst->pf.dwRBitMask == src->pf.dwRBitMask && dst->pf.dwGBitMask == src->pf.dwGBitMask &&
                   dst->pf.dwBBitMask == src->pf.dwBBitMask;
    bool useKey = keyed && src->hasCK;
    if (!sameFmt) {
        std::vector<uint32_t> tmp((size_t)sw * sh);
        ToD3DColor(src->pf, src->mem.data() + (size_t)sr.top * src->pitch + (size_t)sr.left * sbpp, src->pitch, sw, sh,
                   useKey, src->ck.dwColorSpaceLowValue, src->ck.dwColorSpaceHighValue, tmp.data());
        std::vector<uint32_t> scaled((size_t)dw * dh);
        for (LONG y = 0; y < dh; y++) for (LONG x = 0; x < dw; x++) scaled[(size_t)y * dw + x] = tmp[(size_t)(y * sh / dh) * sw + x * sw / dw];
        std::vector<uint8_t> out((size_t)dw * dbpp * dh);
        FromD3DColor(dst->pf, scaled.data(), dw, dh, out.data(), dw * dbpp);
        for (LONG y = 0; y < dh; y++) for (LONG x = 0; x < dw; x++) {
            if (useKey && (scaled[(size_t)y * dw + x] >> 24) == 0) continue;
            memcpy(dst->mem.data() + (size_t)(dr.top + y) * dst->pitch + (size_t)(dr.left + x) * dbpp, &out[((size_t)y * dw + x) * dbpp], dbpp);
        }
        return;
    }
    DWORD lo = src->ck.dwColorSpaceLowValue, hi = src->ck.dwColorSpaceHighValue;
    DWORD colourMask = src->pf.dwRBitMask | src->pf.dwGBitMask | src->pf.dwBBitMask;
    for (LONG y = 0; y < dh; y++) {
        LONG syy = sr.top + y * sh / dh;
        const uint8_t* srow = src->mem.data() + (size_t)syy * src->pitch;
        uint8_t* drow = dst->mem.data() + (size_t)(dr.top + y) * dst->pitch + (size_t)dr.left * dbpp;
        if (!useKey && sw == dw) { memcpy(drow, srow + (size_t)sr.left * sbpp, (size_t)dw * dbpp); continue; }
        for (LONG x = 0; x < dw; x++) {
            const uint8_t* sp = srow + (size_t)(sr.left + x * sw / dw) * sbpp;
            if (useKey) {
                uint32_t v = 0; memcpy(&v, sp, sbpp);
                v &= colourMask;
                if (v >= (lo & colourMask) && v <= (hi & colourMask)) continue;
            }
            memcpy(drow + (size_t)x * dbpp, sp, dbpp);
        }
    }
}

static uint32_t FillToArgb(const DDPIXELFORMAT& pf, DWORD fill) {
    uint32_t px = 0;
    ToD3DColor(pf, (const uint8_t*)&fill, 4, 1, 1, false, 0, 0, &px);
    return 0xFF000000 | px;
}

HRESULT Surface::DoBlt(const RECT* drp, Surface* src, const RECT* srp, DWORD flags, const DDBLTFX* fx) {
    RECT dr = drp ? *drp : RECT{0, 0, (LONG)w, (LONG)h};
    bool dstRT = IsRT();
    if (flags & DDBLT_COLORFILL) {
        if (!fx) return DDERR_INVALIDPARAMS;
        if (dstRT) {
            rd::Clear(&dr, 1, true, FillToArgb(pf, fx->dwFillColor), false, 0);
            if (IsPrimary()) PresentFrame();
        } else {
            AllocMem();
            DWORD bpp = BytesPerPixel(pf);
            if (!bpp) return DDERR_UNSUPPORTED;
            for (LONG y = dr.top; y < dr.bottom; y++)
                for (LONG x = dr.left; x < dr.right; x++) memcpy(mem.data() + (size_t)y * pitch + (size_t)x * bpp, &fx->dwFillColor, bpp);
            MarkDirty();
        }
        return DD_OK;
    }
    if (flags & DDBLT_DEPTHFILL) {
        if (!fx) return DDERR_INVALIDPARAMS;
        DWORD maxv = pf.dwZBitMask ? pf.dwZBitMask : 0xFFFF;
        rd::Clear(&dr, 1, false, 0, true, (float)fx->dwFillDepth / (float)maxv);
        return DD_OK;
    }
    if (!src) { Unimpl("Surface::Blt(no source, unknown op)"); return DDERR_INVALIDPARAMS; }
    RECT sr = srp ? *srp : RECT{0, 0, (LONG)src->w, (LONG)src->h};
    bool keyed = (flags & (DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE)) != 0;
    if ((flags & DDBLT_KEYSRCOVERRIDE) && fx) { src->hasCK = true; src->ck = fx->ddckSrcColorkey; }
    if (src->IsRT() && dstRT) {
        if (IsPrimary()) PresentFrame();   // windowed-style present: back buffer -> primary
        else Unimpl("Surface::Blt(RT -> RT)");
        return DD_OK;
    }
    if (dstRT) {
        rd::Tex* t = src->GpuTexture();
        if (!t) return DD_OK;
        UINT tw, th;
        rd::GetTexSize(t, tw, th);
        bool stretch = (sr.right - sr.left) != (dr.right - dr.left) || (sr.bottom - sr.top) != (dr.bottom - dr.top);
        // GpuTexture of a mip level is its root: sample the root's full extent for level 0 blits only
        rd::Blit(t, sr, dr, keyed && src->hasCK, stretch);
        if (IsPrimary()) PresentFrame();
        return DD_OK;
    }
    if (src->IsRT()) {
        std::vector<uint32_t> px;
        if (!rd::ReadRT(sr, px)) return DD_OK;
        AllocMem();
        LONG sw = sr.right - sr.left, sh = sr.bottom - sr.top, dw = dr.right - dr.left, dh = dr.bottom - dr.top;
        DWORD bpp = BytesPerPixel(pf);
        if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || !bpp) return DD_OK;
        std::vector<uint32_t> scaled((size_t)dw * dh);
        for (LONG y = 0; y < dh; y++) for (LONG x = 0; x < dw; x++) scaled[(size_t)y * dw + x] = px[(size_t)(y * sh / dh) * sw + x * sw / dw];
        FromD3DColor(pf, scaled.data(), dw, dh, mem.data() + (size_t)dr.top * pitch + (size_t)dr.left * bpp, pitch);
        MarkDirty();
        return DD_OK;
    }
    CpuBlit(this, dr, src, sr, keyed);
    MarkDirty();
    return DD_OK;
}

HRESULT Surface::Blt(LPRECT dr, LPDIRECTDRAWSURFACE7 src, LPRECT sr, DWORD flags, LPDDBLTFX fx) {
    return DoBlt(dr, From(src), sr, flags, fx);
}
HRESULT Surface::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 srcp, LPRECT srp, DWORD flags) {
    Surface* src = From(srcp);
    if (!src) return DDERR_INVALIDPARAMS;
    RECT sr = srp ? *srp : RECT{0, 0, (LONG)src->w, (LONG)src->h};
    RECT dr = {(LONG)x, (LONG)y, (LONG)(x + sr.right - sr.left), (LONG)(y + sr.bottom - sr.top)};
    return DoBlt(&dr, src, &sr, (flags & DDBLTFAST_SRCCOLORKEY) ? DDBLT_KEYSRC : 0, nullptr);
}

HRESULT Surface::Flip(LPDIRECTDRAWSURFACE7, DWORD) {
    PresentFrame();
    return DD_OK;
}

// ---- gamma face
HRESULT Surface::GetGammaRamp(DWORD, LPDDGAMMARAMP r) {
    if (!r) return DDERR_INVALIDPARAMS;
    memcpy(r->red, gamma[0], 512); memcpy(r->green, gamma[1], 512); memcpy(r->blue, gamma[2], 512);
    return DD_OK;
}
HRESULT Surface::SetGammaRamp(DWORD, LPDDGAMMARAMP r) {
    if (!r) { IdentityGamma(gamma); rd::SetGamma(nullptr, nullptr, nullptr); return DD_OK; }
    memcpy(gamma[0], r->red, 512); memcpy(gamma[1], r->green, 512); memcpy(gamma[2], r->blue, 512);
    rd::SetGamma(gamma[0], gamma[1], gamma[2]);
    Log("gamma ramp set (mid entry %u)", (unsigned)r->red[128]);
    return DD_OK;
}

// ================================================================= DirectDraw
HRESULT DDraw::QueryInterface(REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirectDraw7) { *ppv = DD7(); AddRef(); return DD_OK; }
    if (riid == IID_IDirect3D7) {
        if (!d3d) d3d = CreateD3D7(this);
        *ppv = d3d; AddRef(); return DD_OK;
    }
    Log("DDraw::QueryInterface %08lX-%04X not supported", riid.Data1, riid.Data2);
    *ppv = nullptr;
    return E_NOINTERFACE;
}
ULONG DDraw::Release() { LONG r = InterlockedDecrement(&ref); return r > 0 ? r : 0; }   // kept alive: surfaces point at it

void DDraw::ModeFormat(DDPIXELFORMAT& pf) const {
    if (modeBpp == 16) MakePixelFormat(pf, 16, 0xF800, 0x07E0, 0x001F, 0);
    else MakePixelFormat(pf, 32, 0xFF0000, 0xFF00, 0xFF, 0);
}

static void DesktopSize(DWORD& w, DWORD& h);
HRESULT DDraw::SetCooperativeLevel(HWND h, DWORD f) {
    Log("SetCooperativeLevel hwnd=%p flags=0x%lX", h, f);
    LogGameCallers(f & DDSCL_FULLSCREEN ? "SetCooperativeLevel(fullscreen)" : "SetCooperativeLevel(normal)");
    if (h) hwnd = h;
    coop = f;
    if ((f & DDSCL_FULLSCREEN) && hwnd) {   // exclusive mode is emulated with a borderless window
        // without SetDisplayMode (Gothic skips it when its mode equals the desktop's) the mode is the desktop's
        DWORD w = modeW, h = modeH;
        if (!w || !h) DesktopSize(w, h);
        MakeBorderless(hwnd, w, h);
    }
    if (rd::Ready() && hwnd) rd::SetWindow(hwnd);
    return DD_OK;
}

HRESULT DDraw::SetDisplayMode(DWORD w, DWORD h, DWORD bpp, DWORD, DWORD) {
    Log("SetDisplayMode %lux%lux%lu (the desktop mode is not changed)", w, h, bpp);
    modeW = w; modeH = h; modeBpp = bpp == 16 ? 16 : 32;
    if ((coop & DDSCL_FULLSCREEN) && hwnd) MakeBorderless(hwnd, w, h);
    if (rd::Ready()) rd::ResizeRT(w, h);
    // the flip chain follows the mode (its CPU copies are only used while locked)
    for (Surface* s : {primary, primary ? primary->backBuffer : nullptr}) {
        if (!s || (s->w == w && s->h == h)) continue;
        s->w = w; s->h = h; s->mem.clear(); s->pitch = 0;
    }
    return DD_OK;
}

static void DesktopSize(DWORD& w, DWORD& h) {
    DEVMODEA dm = {}; dm.dmSize = sizeof(dm);
    EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm);
    w = dm.dmPelsWidth; h = dm.dmPelsHeight;
}

HRESULT DDraw::GetDisplayMode(LPDDSURFACEDESC2 d) {
    if (!d) return DDERR_INVALIDPARAMS;
    memset(d, 0, sizeof(*d)); d->dwSize = sizeof(*d);
    DWORD w = modeW, h = modeH;
    if (!w) DesktopSize(w, h);
    d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_PITCH | DDSD_REFRESHRATE;
    d->dwWidth = w; d->dwHeight = h; d->dwRefreshRate = 60;
    ModeFormat(d->ddpfPixelFormat);
    d->lPitch = w * (modeBpp / 8);
    return DD_OK;
}

HRESULT DDraw::EnumDisplayModes(DWORD, LPDDSURFACEDESC2, LPVOID ctx, LPDDENUMMODESCALLBACK2 cb) {
    if (!cb) return DDERR_INVALIDPARAMS;
    std::set<std::pair<DWORD, DWORD>> sizes;
    DEVMODEA dm = {}; dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsA(nullptr, i, &dm); i++)
        if (dm.dmPelsWidth >= 640 && dm.dmPelsHeight >= 480) sizes.insert({dm.dmPelsWidth, dm.dmPelsHeight});
    DWORD dw, dh;
    DesktopSize(dw, dh);
    sizes.insert({dw, dh});
    for (DWORD bpp : {32u, 16u}) {   // 32-bit first: Gothic keeps only the first few dozen modes
        for (auto& s : sizes) {
            DDSURFACEDESC2 d = {}; d.dwSize = sizeof(d);
            d.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_PITCH | DDSD_REFRESHRATE;
            d.dwWidth = s.first; d.dwHeight = s.second; d.lPitch = s.first * bpp / 8; d.dwRefreshRate = 0;
            if (bpp == 16) MakePixelFormat(d.ddpfPixelFormat, 16, 0xF800, 0x07E0, 0x001F, 0);
            else MakePixelFormat(d.ddpfPixelFormat, 32, 0xFF0000, 0xFF00, 0xFF, 0);
            if (cb(&d, ctx) == DDENUMRET_CANCEL) return DD_OK;
        }
    }
    return DD_OK;
}

static void FillDDCaps(DDCAPS* c) {
    DWORD size = c->dwSize ? c->dwSize : sizeof(DDCAPS);
    if (size > sizeof(DDCAPS)) size = sizeof(DDCAPS);
    memset(c, 0, size);
    c->dwSize = size;
    c->dwCaps = DDCAPS_3D | DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_BLTSTRETCH | DDCAPS_COLORKEY |
                DDCAPS_CANBLTSYSMEM | DDCAPS_CANCLIP | DDCAPS_CANCLIPSTRETCHED;
    c->dwCaps2 = DDCAPS2_WIDESURFACES | DDCAPS2_CANRENDERWINDOWED | DDCAPS2_FLIPNOVSYNC | DDCAPS2_PRIMARYGAMMA |
                 DDCAPS2_NOPAGELOCKREQUIRED | DDCAPS2_CANMANAGETEXTURE;
    c->dwCKeyCaps = DDCKEYCAPS_SRCBLT | DDCKEYCAPS_SRCBLTCLRSPACE;
    c->dwFXCaps = DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    c->dwVidMemTotal = 512u << 20; c->dwVidMemFree = 480u << 20;
    c->dwZBufferBitDepths = DDBD_16 | DDBD_24 | DDBD_32;
    c->dwNumFourCCCodes = 5;
    c->ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_BACKBUFFER | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER | DDSCAPS_MIPMAP |
                        DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PRIMARYSURFACE | DDSCAPS_SYSTEMMEMORY | DDSCAPS_TEXTURE |
                        DDSCAPS_VIDEOMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_LOCALVIDMEM;
}
HRESULT DDraw::GetCaps(LPDDCAPS drv, LPDDCAPS hel) {
    if (drv) FillDDCaps(drv);
    if (hel) FillDDCaps(hel);
    return DD_OK;
}
HRESULT DDraw::GetFourCCCodes(LPDWORD n, LPDWORD codes) {
    static const DWORD k[] = {MAKEFOURCC('D', 'X', 'T', '1'), MAKEFOURCC('D', 'X', 'T', '2'), MAKEFOURCC('D', 'X', 'T', '3'),
                              MAKEFOURCC('D', 'X', 'T', '4'), MAKEFOURCC('D', 'X', 'T', '5')};
    if (!n) return DDERR_INVALIDPARAMS;
    if (codes) memcpy(codes, k, std::min<DWORD>(*n, 5) * 4);
    *n = 5;
    return DD_OK;
}
HRESULT DDraw::GetAvailableVidMem(LPDDSCAPS2, LPDWORD total, LPDWORD freeMem) {
    if (total) *total = 512u << 20;
    if (freeMem) *freeMem = 480u << 20;
    return DD_OK;
}
HRESULT DDraw::GetDeviceIdentifier(LPDDDEVICEIDENTIFIER2 id, DWORD) {
    if (!id) return DDERR_INVALIDPARAMS;
    memset(id, 0, sizeof(*id));
    strcpy(id->szDriver, "gothic_d3d12");
    strcpy(id->szDescription, "Direct3D 12 (gothic_d3d12)");
    id->dwVendorId = 0x10DE; id->dwDeviceId = 0x2803;
    id->liDriverVersion.QuadPart = 0x0006000E00010000ull;
    return DD_OK;
}
HRESULT DDraw::CreateClipper(DWORD, LPDIRECTDRAWCLIPPER* c, IUnknown*) {
    if (!c) return DDERR_INVALIDPARAMS;
    *c = new Clipper();
    return DD_OK;
}

HRESULT DDraw::CreateSurface(LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE7* out, IUnknown*) {
    LogDistinct("ddraw: CreateSurface on thread %lu", GetCurrentThreadId());
    if (!d || !out) return DDERR_INVALIDPARAMS;
    Surface* s = nullptr;
    HRESULT hr = CreateSurfaceImpl(d, &s);
    *out = s ? s->S7() : nullptr;
    return hr;
}

HRESULT DDraw::CreateSurfaceImpl(const DDSURFACEDESC2* d, Surface** out) {
    *out = nullptr;
    DWORD caps = (d->dwFlags & DDSD_CAPS) ? d->ddsCaps.dwCaps : 0;
    Surface* s = new Surface();
    s->dd = this;
    s->caps = caps;
    s->caps2 = d->ddsCaps.dwCaps2;
    IdentityGamma(s->gamma);
    if (d->dwFlags & DDSD_CKSRCBLT) { s->hasCK = true; s->ck = d->ddckCKSrcBlt; }

    if (caps & DDSCAPS_PRIMARYSURFACE) {
        DWORD w = modeW, h = modeH;
        if (!w) DesktopSize(w, h);
        s->w = w; s->h = h;
        ModeFormat(s->pf);
        s->caps |= DDSCAPS_FRONTBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_VISIBLE;
        if ((d->dwFlags & DDSD_BACKBUFFERCOUNT) && d->dwBackBufferCount > 0) {
            Surface* b = new Surface();
            b->dd = this; b->w = w; b->h = h; b->pf = s->pf; b->owner = s;
            b->caps = DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | (caps & DDSCAPS_3DDEVICE);
            IdentityGamma(b->gamma);
            s->backBuffer = b;
        }
        primary = s;
        // a primary on a DirectDraw with no window (Gothic's alt-tab path): keep presenting to the game's window
        if (!hwnd) hwnd = rd::Ready() ? rd::Window() : (g_mainDD && g_mainDD->hwnd ? g_mainDD->hwnd : GetActiveWindow());
        if (!rd::Init(hwnd, w, h)) { Log("renderer init FAILED"); delete s; return DDERR_GENERIC; }
        Log("primary %lux%lu %s, back buffer %s", w, h, PfStr(s->pf).c_str(), s->backBuffer ? "yes" : "no");
        *out = s;
        return DD_OK;
    }

    if (!(d->dwFlags & DDSD_WIDTH) || !(d->dwFlags & DDSD_HEIGHT)) { delete s; return DDERR_INVALIDPARAMS; }
    s->w = d->dwWidth; s->h = d->dwHeight;
    if (d->dwFlags & DDSD_PIXELFORMAT) s->pf = d->ddpfPixelFormat;
    else if (caps & DDSCAPS_ZBUFFER) {
        memset(&s->pf, 0, sizeof(s->pf)); s->pf.dwSize = sizeof(s->pf); s->pf.dwFlags = DDPF_ZBUFFER;
        s->pf.dwZBufferBitDepth = 16; s->pf.dwZBitMask = 0xFFFF;
    } else ModeFormat(s->pf);
    if (!(caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_VIDEOMEMORY))) s->caps |= (caps & DDSCAPS_TEXTURE) ? DDSCAPS_VIDEOMEMORY : DDSCAPS_SYSTEMMEMORY;
    if (s->caps & DDSCAPS_VIDEOMEMORY) s->caps |= DDSCAPS_LOCALVIDMEM;
    if (!s->IsZ()) s->AllocMem();

    if ((caps & DDSCAPS_MIPMAP) && (caps & DDSCAPS_COMPLEX)) {
        DWORD count = (d->dwFlags & DDSD_MIPMAPCOUNT) ? d->dwMipMapCount : 0;
        if (!count) { DWORD m = std::max(s->w, s->h); count = 1; while (m > 1) { m >>= 1; count++; } }
        DWORD lw = s->w, lh = s->h;
        for (DWORD i = 1; i < count; i++) {
            lw = std::max<DWORD>(1, lw / 2); lh = std::max<DWORD>(1, lh / 2);
            Surface* m = new Surface();
            m->dd = this; m->w = lw; m->h = lh; m->pf = s->pf; m->root = s; m->owner = s; m->level = (int)i;
            m->caps = (s->caps & ~DDSCAPS_COMPLEX) | DDSCAPS_MIPMAP;
            m->caps2 = DDSCAPS2_MIPMAPSUBLEVEL;
            m->hasCK = s->hasCK; m->ck = s->ck;
            IdentityGamma(m->gamma);
            m->AllocMem();
            s->chain.push_back(m);
        }
    }
    s->levelDirty.assign(1 + s->chain.size(), 1);
    static unsigned created = 0;
    if (++created <= 20 || !(caps & DDSCAPS_TEXTURE))
        Log("CreateSurface %lux%lu caps=0x%lX mips=%u %s", s->w, s->h, s->caps, (unsigned)(1 + s->chain.size()), PfStr(s->pf).c_str());
    *out = s;
    return DD_OK;
}

HRESULT CreateDDraw7(IDirectDraw7** out) {
    if (!out) return DDERR_INVALIDPARAMS;
    DDraw* dd = new DDraw();
    if (!g_mainDD) g_mainDD = dd;
    *out = dd->DD7();
    return DD_OK;
}
