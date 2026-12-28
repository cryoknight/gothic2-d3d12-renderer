#pragma once
// Waterfalls: the level's own sheets (WaterBody kind WATER_FALL; WATER_SPLASH only shows where mist rises), cut finely, with what the shader needs at every
// corner; and the froth on the pool below. Drawn by water.cpp, see water.hlsl (PSFall).
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"
namespace g2r {
enum : uint32_t { FALL_SHEET = 0, FALL_FROTH = 2 };
struct FallVertex {
    float pos[3], nrm[3];   // nrm: to the side it is seen from; froth: away from the fall
    float st[2];            // metres across and down the sheet, without jumps
    float rim, drop;        // cm to the nearest open side (froth: to the fall); cm below the highest place of its waterfall
    uint32_t color;
};
struct FallPart { uint32_t kind, firstIndex, indexCount; float lo[3], hi[3]; };
// Where a sheet meets its pool or a ledge, every kFallStep: mist and drops rise here (as in water.hlsl). dir: away from the sheet;
// force: 1 below a fall of kFallFull and more; color: the game's own light there
struct FallBase { float pos[3]; float dir[2]; float seed, force; uint32_t color; };
constexpr float kFallFull = 600;
constexpr float kFallStep = 80, kFallCut = 45, kFrothReach = 350, kFallRim = 400;   // cm; no edge is longer than kFallCut, no rim is more than kFallRim
struct FallMesh {
    std::vector<FallVertex> v;
    std::vector<uint32_t> idx;
    std::vector<FallPart> parts;
    std::vector<FallBase> bases;
};
inline bool IsFall(const WaterBody& b) { return b.kind == WATER_FALL || b.kind == WATER_SPLASH; }
void BuildFalls(const WaterVertex* wv, const uint32_t* wi, const WaterBody* bodies, uint32_t bodyCount, FallMesh* out);
}  // namespace g2r
