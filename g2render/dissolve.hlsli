// Phase 4B: see hd_draw.h. Two things drawn with the same share, one of them with the "rest" bit, cover each pixel once.
float Pattern(uint2 pixel) {                               // 8x8 ordered (Bayer): 0..1
    const uint2 p = pixel & 7;
    const uint x = p.x ^ p.y, y = p.y;
    const uint v = (x & 1) << 5 | (y & 1) << 4 | (x & 2) << 2 | (y & 2) << 1 | (x & 4) >> 1 | (y & 4) >> 2;
    return frac((v + 0.5) / 64.0 + dots.x);   // with an upscaler every pixel goes through all values, frame by frame: a smooth veil
}
void Dissolve(uint bits, float2 pixel) {
    if ((bits & (1u << 25)) == 0) return;
    const bool in_ = Pattern(uint2(pixel)) < ((bits >> 16) & 255) / 255.0;
    if (in_ == ((bits & (1u << 24)) != 0)) discard;
}
// Phase 4E: a detailed branch between the camera and the player would hide them: its leaves thin out from 3.2 m to 0.8 m.
// Those of low plants (high: cm) only from 0.8 m to 0.3 m, or a fern would have a hole at one's feet.
void ThinNear(uint bits, uint cutout, float high, float viewZ, float2 pixel) {
    if ((bits & (1u << 26)) == 0 || (bits & 0xF8) != 0 || cutout == 0) return;
    if (Pattern(uint2(pixel) + uint2(3, 5)) >= (high < 600 ? smoothstep(30.0, 80.0, viewZ) : smoothstep(80.0, 320.0, viewZ))) discard;   // not in step with Dissolve
}
#define INSIDE(bits) (max((float)(((bits) >> 3) & 31), 1))      // cm; bits: hd_draw.h
#define DETAILED(bits) (((bits) & (1u << 26)) != 0)    // rays meet the simple mesh behind it: start a little outside
