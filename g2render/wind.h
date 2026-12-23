// g2render wind (Phase 1E): the sway of wind-animated plants, as vobs.hlsl computes it (CPU mirror for tests).
// The base (lowest point of the mesh) stays put, the top moves most (h^2), with a slow gust over two sway frequencies,
// phased by the plant's world position so neighbours don't move in lockstep. wind = the hook's sent value
// (sqrt of the engine's strength times [Wind] Amplitude, Task 1 ruling b).
#pragma once
#include <math.h>

namespace g2r {
constexpr float kWindAmp = 100.0f;                 // cm at wind 1 (Task 1 ruling b)
constexpr float kWindDir[3] = {0.928477f, 0.0f, 0.371391f};   // normalize(1, 0, 0.4)
constexpr float kWindPeriod = 10000.0f;            // seconds: the clock wraps here (float precision)

inline float WindSway(float time, float phase) {
    const float gust = 0.6f + 0.4f * sinf(time * 0.37f + phase * 0.5f);
    return gust * (0.65f * sinf(time * 1.3f + phase) + 0.35f * sinf(time * 3.1f + 1.7f * phase));
}
inline void WindOffset(const float objPos[3], float minY, float maxY, float wind, const float vobWorldPos[3], float time,
                       float out[3]) {
    float h = (objPos[1] - minY) / (maxY - minY > 1.0f ? maxY - minY : 1.0f);
    h = h < 0 ? 0 : (h > 1 ? 1 : h);
    const float phase = vobWorldPos[0] * 0.0021f + vobWorldPos[2] * 0.0017f;
    const float side = kWindAmp * wind * h * h * WindSway(time, phase);
    out[0] = kWindDir[0] * side;
    out[2] = kWindDir[2] * side;
    out[1] = -0.15f * fabsf(side);
}
}  // namespace g2r
