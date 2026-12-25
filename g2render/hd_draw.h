// Phase 4B: which distance version of a detailed model is drawn, and how two of them dissolve into each other: each pixel
// shows one of the two, by an ordered pattern (dissolve.hlsli). Never a switch the eye could catch.
#pragma once
#include <stdint.h>
#include <vector>

namespace g2r {
struct HdPick { int lod; float in; int other; };       // `lod` fills the share `in`, `other` (-1: none) the rest
constexpr float kHdZone = 0.25f;                       // the last part of a version's distance dissolves into the next

// How far a version is really used, `until` being what the pack says: the camera is 3 m behind the player, so 12 m is a few steps away.
// The more triangles it has, the less it is stretched.
inline float HdReach(float until, size_t tris) { return until >= 1e6f ? until : until * (tris <= 15000 ? 2.5f : tris <= 45000 ? 2.0f : 1.5f); }
inline HdPick HdPickLod(const std::vector<float>& until, float dist) {
    int k = 0;
    const int last = (int)until.size() - 1;
    while (k < last && dist >= until[k]) ++k;
    if (k == last) return {k, 1, -1};
    const float in = (until[k] - dist) / (kHdZone * until[k]);
    return in >= 1 ? HdPick{k, 1, -1} : HdPick{k, in < 0 ? 0 : in, k + 1};
}
// Fur, `dist` cm away: the share of its blades that is drawn, the rest wider for it, and how long they are. A blade is 1 pixel wide at about 5 m.
inline float FurShare(float dist) { return dist <= 450 ? 1.0f : 450 / dist; }
inline float FurLength(float dist) {
    const float t = dist <= 1200 ? 0 : dist >= 2500 ? 1 : (dist - 1200) / 1300;
    return 1 - t * t * (3 - 2 * t);
}
// Into the shaders' alphaTest: bits 16-23 the share, 24 the pixels that are left, 25 dissolve at all, 26 a detailed surface
constexpr uint32_t kHdDetailed = 1u << 26;
// Bits 3-7 with bit 26: so many cm inside the simple shape. (Without it they are how finely a bent shape is divided; a pack's is not bent.)
inline uint32_t HdInside(float cm) { return cm <= 1 ? 0 : kHdDetailed | (cm >= 12 ? 12u : (uint32_t)(cm + 0.999f)) << 3; }
inline uint32_t HdDither(float share, bool rest) {
    const float s = share < 0 ? 0 : share > 1 ? 1 : share;
    return (uint32_t)(s * 255 + 0.5f) << 16 | (rest ? 1u << 24 : 0) | 1u << 25;
}
}  // namespace g2r
