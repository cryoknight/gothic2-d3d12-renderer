#include "d3d7/pixfmt.h"
#include "rd/formats.h"
#include <stdio.h>
#include <string.h>

DWORD BytesPerPixel(const DDPIXELFORMAT& pf) {
    if (pf.dwFlags & DDPF_FOURCC) return 0;
    if (pf.dwFlags & DDPF_ZBUFFER) return (pf.dwZBufferBitDepth + 7) / 8;
    if (pf.dwFlags & DDPF_PALETTEINDEXED8) return 1;
    return (pf.dwRGBBitCount + 7) / 8;
}

DWORD DxtBlockBytes(const DDPIXELFORMAT& pf) {
    if (!(pf.dwFlags & DDPF_FOURCC)) return 0;
    switch (pf.dwFourCC) {
    case MAKEFOURCC('D', 'X', 'T', '1'): return 8;
    case MAKEFOURCC('D', 'X', 'T', '2'): case MAKEFOURCC('D', 'X', 'T', '3'):
    case MAKEFOURCC('D', 'X', 'T', '4'): case MAKEFOURCC('D', 'X', 'T', '5'): return 16;
    default: return 0;
    }
}

void MakePixelFormat(DDPIXELFORMAT& pf, DWORD bpp, DWORD r, DWORD g, DWORD b, DWORD a) {
    memset(&pf, 0, sizeof(pf));
    pf.dwSize = sizeof(pf);
    pf.dwFlags = DDPF_RGB | (a ? DDPF_ALPHAPIXELS : 0);
    pf.dwRGBBitCount = bpp;
    pf.dwRBitMask = r; pf.dwGBitMask = g; pf.dwBBitMask = b; pf.dwRGBAlphaBitMask = a;
}

std::string PfStr(const DDPIXELFORMAT& pf) {
    char b[96];
    if (pf.dwFlags & DDPF_FOURCC) snprintf(b, sizeof(b), "%.4s", (const char*)&pf.dwFourCC);
    else if (pf.dwFlags & DDPF_ZBUFFER) snprintf(b, sizeof(b), "Z%lu", pf.dwZBufferBitDepth);
    else snprintf(b, sizeof(b), "RGB%lu %lX/%lX/%lX/%lX", pf.dwRGBBitCount, pf.dwRBitMask, pf.dwGBitMask, pf.dwBBitMask,
                  (pf.dwFlags & DDPF_ALPHAPIXELS) ? pf.dwRGBAlphaBitMask : 0);
    return b;
}

static int Shift(DWORD m) { int s = 0; if (!m) return 0; while (!(m & 1)) { m >>= 1; ++s; } return s; }
static int Bits(DWORD m) { int n = 0; while (m) { n += m & 1; m >>= 1; } return n; }
static uint32_t Scale8(uint32_t v, int bits) {
    if (bits <= 0) return 0;
    if (bits >= 8) return v >> (bits - 8);
    uint32_t r = 0;
    for (int s = 8 - bits; s > -bits; s -= bits) r |= s >= 0 ? v << s : v >> -s;
    return r & 255;
}

bool ToD3DColor(const DDPIXELFORMAT& pf, const uint8_t* src, LONG pitch, DWORD w, DWORD h,
                bool keyed, DWORD ckLo, DWORD ckHi, uint32_t* dst) {
    DWORD bpp = BytesPerPixel(pf);
    if (!bpp || bpp > 4 || (pf.dwFlags & (DDPF_FOURCC | DDPF_PALETTEINDEXED8))) return false;
    bool hasA = (pf.dwFlags & DDPF_ALPHAPIXELS) && pf.dwRGBAlphaBitMask;
    rd::Fmt16 f16;
    bool fast16 = bpp == 2 && !keyed && rd::Fmt16FromMasks(pf.dwRBitMask, pf.dwGBitMask, pf.dwBBitMask, hasA ? pf.dwRGBAlphaBitMask : 0, &f16);
    if (fast16) return rd::Expand16(src, (uint32_t)pitch, w, h, f16, dst, w * 4);
    int rs = Shift(pf.dwRBitMask), gs = Shift(pf.dwGBitMask), bs = Shift(pf.dwBBitMask), as = Shift(pf.dwRGBAlphaBitMask);
    int rb = Bits(pf.dwRBitMask), gb = Bits(pf.dwGBitMask), bb = Bits(pf.dwBBitMask), ab = Bits(pf.dwRGBAlphaBitMask);
    for (DWORD y = 0; y < h; ++y) {
        const uint8_t* s = src + (size_t)y * pitch;
        uint32_t* d = dst + (size_t)y * w;
        for (DWORD x = 0; x < w; ++x) {
            uint32_t v = 0;
            memcpy(&v, s + (size_t)x * bpp, bpp);
            uint32_t r = Scale8((v & pf.dwRBitMask) >> rs, rb), g = Scale8((v & pf.dwGBitMask) >> gs, gb), b = Scale8((v & pf.dwBBitMask) >> bs, bb);
            uint32_t a = hasA ? Scale8((v & pf.dwRGBAlphaBitMask) >> as, ab) : 255;
            if (keyed) {
                uint32_t raw = v & (pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask);
                if (raw >= (ckLo & (pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask)) &&
                    raw <= (ckHi & (pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask))) a = 0;
            }
            d[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}

void FromD3DColor(const DDPIXELFORMAT& pf, const uint32_t* src, DWORD w, DWORD h, uint8_t* dst, LONG pitch) {
    DWORD bpp = BytesPerPixel(pf);
    if (!bpp || bpp > 4) return;
    int rs = Shift(pf.dwRBitMask), gs = Shift(pf.dwGBitMask), bs = Shift(pf.dwBBitMask), as = Shift(pf.dwRGBAlphaBitMask);
    int rb = Bits(pf.dwRBitMask), gb = Bits(pf.dwGBitMask), bb = Bits(pf.dwBBitMask), ab = Bits(pf.dwRGBAlphaBitMask);
    for (DWORD y = 0; y < h; ++y) {
        uint8_t* d = dst + (size_t)y * pitch;
        const uint32_t* s = src + (size_t)y * w;
        for (DWORD x = 0; x < w; ++x) {
            uint32_t c = s[x];
            uint32_t v = (((c >> 16) & 255) >> (8 - rb) << rs) | (((c >> 8) & 255) >> (8 - gb) << gs) | ((c & 255) >> (8 - bb) << bs);
            if (ab) v |= (c >> 24) >> (8 - ab) << as;
            memcpy(d + (size_t)x * bpp, &v, bpp);
        }
    }
}
