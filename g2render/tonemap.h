// Filmic tone curve shared by post.hlsl and the C++ tests (Phase 1F). Linear (identity) up to the shoulder, then a
// rational shoulder that reaches 1.0 only at infinity: the game's own 0..1 colours keep their look below 0.85,
// brighter HDR values (water glints, spray, later the sky and effects) roll off instead of clipping.
#ifndef G2R_TONEMAP_H
#define G2R_TONEMAP_H
#ifdef __cplusplus
#include <math.h>
#define TM_FN inline
#else
#define TM_FN
#endif
#define TM_SHOULDER 0.85f
TM_FN float TonemapChannel(float x) {
    if (x <= TM_SHOULDER) return x < 0.0f ? 0.0f : x;
    const float r = 1.0f - TM_SHOULDER;
    const float t = (x - TM_SHOULDER) / r;
    return TM_SHOULDER + r * t / (1.0f + t);   // slope 1 at the shoulder, 0.99 at 4.0
}
#ifdef __cplusplus
// out = Tonemap(in * exposure) per channel; filmic = false: clamp to 0..1 only.
inline void TonemapRef(const float in[3], float exposure, bool filmic, float out[3]) {
    for (int i = 0; i < 3; ++i) {
        const float x = in[i] * exposure;
        out[i] = filmic ? TonemapChannel(x) : (x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x);
    }
}
#endif
#endif
