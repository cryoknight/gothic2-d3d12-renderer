// Phase 4B: see hd_draw.h. Two things drawn with the same share, one of them with the "rest" bit, cover each pixel once.
void Dissolve(uint bits, float2 pixel) {
    if ((bits & (1u << 25)) == 0) return;
    const uint2 p = uint2(pixel) & 7;
    const uint x = p.x ^ p.y, y = p.y;                 // 8x8 ordered pattern (Bayer)
    const uint v = (x & 1) << 5 | (y & 1) << 4 | (x & 2) << 2 | (y & 2) << 1 | (x & 4) >> 1 | (y & 4) >> 2;
    const bool in_ = (v + 0.5) / 64.0 < ((bits >> 16) & 255) / 255.0;
    if (in_ == ((bits & (1u << 24)) != 0)) discard;
}
#define DETAILED(bits) (((bits) & (1u << 26)) != 0)    // rays meet the simple mesh behind it: start a little outside
