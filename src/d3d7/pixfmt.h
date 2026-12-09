// DirectDraw pixel formats: sizes and conversion to / from D3DCOLOR (A8R8G8B8, the rd texture format).
#pragma once
#include "common.h"
#include <ddraw.h>
#include <string>

DWORD BytesPerPixel(const DDPIXELFORMAT& pf);            // 0 for FourCC (block) formats
DWORD DxtBlockBytes(const DDPIXELFORMAT& pf);            // 8 (DXT1), 16 (DXT2..5), 0 if not DXT
inline bool IsDxt(const DDPIXELFORMAT& pf) { return DxtBlockBytes(pf) != 0; }
void MakePixelFormat(DDPIXELFORMAT& pf, DWORD bpp, DWORD r, DWORD g, DWORD b, DWORD a);
std::string PfStr(const DDPIXELFORMAT& pf);
// Uncompressed formats only. Colour key [ckLo, ckHi] on the raw texel value makes the texel transparent (alpha 0).
bool ToD3DColor(const DDPIXELFORMAT& pf, const uint8_t* src, LONG pitch, DWORD w, DWORD h,
                bool keyed, DWORD ckLo, DWORD ckHi, uint32_t* dst);
void FromD3DColor(const DDPIXELFORMAT& pf, const uint32_t* src, DWORD w, DWORD h, uint8_t* dst, LONG pitch);
