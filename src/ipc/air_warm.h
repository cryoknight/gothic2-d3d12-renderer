#pragma once
#include <math.h>
#include "g2ipc.h"
// The game's fog colour, as bright, in the brown and gold of its land. Mist and haze (g2render) and what the game itself
// still draws into that picture (ddraw.dll) are of one colour.
constexpr float kAirGold = 0.75f;
inline bool AirUnderWater(const SkyState& s) { return !s.on && (s.sunDir[0] || s.sunDir[1] || s.sunDir[2]); }   // as SkyLightAt knows it
inline bool AirIsWarm(const FramePacket& p) { return p.rays && p.air > 0 && p.fog.enabled && !AirUnderWater(p.sky); }
inline uint32_t AirWarm(uint32_t color, float air, float rain) {   // rain is grey
    const float gold[3] = {1.26f, 0.97f, 0.62f}, k = kAirGold * fminf(air, 1) * (1 - 0.7f * rain);   // brightness 1
    const float c[3] = {(float)(color >> 16 & 255), (float)(color >> 8 & 255), (float)(color & 255)};
    const float lum = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2];
    uint32_t r = color & 0xFF000000u;
    for (int i = 0; i < 3; ++i) r |= (uint32_t)fminf(c[i] + (lum * gold[i] - c[i]) * k + 0.5f, 255) << (16 - 8 * i);
    return r;
}
