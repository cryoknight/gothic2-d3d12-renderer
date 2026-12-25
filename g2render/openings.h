// Windows: the level's walls behind its window models are closed. Here their triangles are cut, so that the picture and the
// light's rays both go through (docs/2026-12-24-windows-design.md). Plain geometry, no graphics card.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
struct Opening {
    float at[3], x[3], y[3], z[3];       // its middle; unit directions: across, up, into the wall
    float halfW, halfH;                  // cm
    float front, depth;                  // from the first to the last layer of wall along z, set by MeasureOpenings; depth < 0: no wall
};
struct CutLevel {
    std::vector<WorldVertex> vtx;        // behind the level's own: numbers from its vtxCount on
    std::vector<uint32_t> idx;           // all of them anew
    std::vector<WorldGroup> groups;      // the level's, with their places in idx
    uint32_t cut = 0, lined = 0, spared = 0;   // triangles cut, openings lined, triangles in the way that were left whole
};
constexpr float kThickestWall = 150;
void MeasureOpenings(const WorldVertex* v, const uint32_t* idx, uint32_t ni, Opening* o, uint32_t n);
struct OpeningEnds {
    bool roomHere, roomThere;            // its own side, the wall's other side: in a room, not under the open sky
    bool bare;                           // a wall is on the other side, wide enough for a window, and none is there
    float end;                           // where, along z
    uint32_t light;                      // that wall's own light, 0..255
};
uint32_t WindowAmbient(uint32_t light, bool room, const uint32_t* lut);   // the colour an added window stands in; lut: FramePacket::lightLut[0]
std::vector<OpeningEnds> EndsOf(const WorldVertex* v, const uint32_t* idx, uint32_t ni, const Opening* o, uint32_t n);
void PairOpenings(Opening* o, uint32_t n);   // two windows back to back share the wall: each opens its half
void CutOpenings(const WorldVertex* v, uint32_t nv, const uint32_t* idx, uint32_t ni, const WorldGroup* g, uint32_t ng, const Opening* o, uint32_t n, CutLevel* out, bool ownSide = false, const uint8_t* leave = nullptr);
// ownSide: only the surfaces one sees from the window's side. A wall's other side is a surface of its own and is not seen from behind, so one
// looks through all the same, and it stays whole where no window is on it. For the light's rays: all of them.
// leave: one per group, 1: not cut. The landscape: land.cpp divides its groups as they come, and a cut one would part from its neighbours.
}  // namespace g2r
