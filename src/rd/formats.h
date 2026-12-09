// CPU conversion of 16-bit DirectDraw pixel formats to D3DCOLOR (A8R8G8B8) for upload.
#pragma once
#include <stdint.h>

namespace rd {
enum class Fmt16 { RGB565, XRGB1555, ARGB1555, ARGB4444, XRGB4444 };
// Identifies a 16-bit format from DDPIXELFORMAT masks; false if not one of the above.
bool Fmt16FromMasks(uint32_t r, uint32_t g, uint32_t b, uint32_t a, Fmt16* out);
// src: w x h texels, srcPitch bytes per row; dst: D3DCOLOR, dstPitch bytes per row.
bool Expand16(const void* src, uint32_t srcPitch, uint32_t w, uint32_t h, Fmt16 f, uint32_t* dst, uint32_t dstPitch);
}  // namespace rd
