#include "rd/formats.h"

namespace rd {

bool Fmt16FromMasks(uint32_t r, uint32_t g, uint32_t b, uint32_t a, Fmt16* out) {
    if (r == 0xF800 && g == 0x07E0 && b == 0x001F) { *out = Fmt16::RGB565; return true; }
    if (r == 0x7C00 && g == 0x03E0 && b == 0x001F) { *out = a == 0x8000 ? Fmt16::ARGB1555 : Fmt16::XRGB1555; return true; }
    if (r == 0x0F00 && g == 0x00F0 && b == 0x000F) { *out = a == 0xF000 ? Fmt16::ARGB4444 : Fmt16::XRGB4444; return true; }
    return false;
}

static inline uint32_t Ex5(uint32_t v) { return (v << 3) | (v >> 2); }
static inline uint32_t Ex6(uint32_t v) { return (v << 2) | (v >> 4); }
static inline uint32_t Ex4(uint32_t v) { return v * 17; }

bool Expand16(const void* src, uint32_t srcPitch, uint32_t w, uint32_t h, Fmt16 f, uint32_t* dst, uint32_t dstPitch) {
    if (!src || !dst) return false;
    for (uint32_t y = 0; y < h; ++y) {
        const uint16_t* s = (const uint16_t*)((const uint8_t*)src + (size_t)y * srcPitch);
        uint32_t* d = (uint32_t*)((uint8_t*)dst + (size_t)y * dstPitch);
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t p = s[x], a, r, g, b;
            switch (f) {
            case Fmt16::RGB565: a = 255; r = Ex5(p >> 11); g = Ex6((p >> 5) & 63); b = Ex5(p & 31); break;
            case Fmt16::XRGB1555:
            case Fmt16::ARGB1555:
                a = (f == Fmt16::XRGB1555 || (p & 0x8000)) ? 255 : 0;
                r = Ex5((p >> 10) & 31); g = Ex5((p >> 5) & 31); b = Ex5(p & 31); break;
            default:
                a = f == Fmt16::XRGB4444 ? 255 : Ex4(p >> 12);
                r = Ex4((p >> 8) & 15); g = Ex4((p >> 4) & 15); b = Ex4(p & 15); break;
            }
            d[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}

}  // namespace rd
