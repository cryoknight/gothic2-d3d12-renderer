// The round towers of the levels (Xardas' and those built like them) have eight flat sides. When a level is loaded their
// outside is divided and its corners are drawn in to the circle that touches the middle of every side. The game's own walls,
// which one walks against, stay as they are, and so do the rooms inside, with all that stands and hangs in them: where a room reaches into a
// corner, or a passage goes through one, the outside keeps that much of the corner and is rounded with a smaller circle. Plain geometry, no graphics card.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
struct TowerRing { float y, side, out; };    // cm: from this height on (between two: in between) its sides are `side` from the axis; what stands out from them goes along up to `out` farther
struct Tower {
    float x, z, turn;                        // its axis; the direction of one side's middle, degrees
    float wall;                              // cm behind the outside that nothing moves any more: the rooms begin there
    int rings;
    TowerRing ring[16];
    // How far from a side's middle towards the corner the side stays flat (0: round all over, 1: the corner stays), for the 8 corners
    // (0: the one after the side `turn` points to) and every kKeepStep cm of height from the first ring on
    static constexpr int kKeeps = 160;
    static constexpr float kKeepStep = 40;
    float keep[8][kKeeps];
};
void TowerMove(const Tower& t, float p[3]);  // where a point goes; the same for all that is at one place, so nothing opens
// Fills `keep`: what the rooms (groups with leave 2) need
void KeepForRooms(const WorldVertex* v, const std::vector<uint32_t>& idx, const std::vector<WorldGroup>& groups, const std::vector<uint8_t>& leave, std::vector<Tower>* towers);
std::vector<Tower> TowersIn(const WorldVertex* v, uint32_t nv);   // the known ones whose corners are really there
// idx, groups: the level's triangles (numbers from nv on: more, the rest: v), made anew. leave: one per group, not 0: not touched (1: trees, 2: rooms).
// Returns how many triangles there are more.
uint32_t RoundTowers(const WorldVertex* v, uint32_t nv, const std::vector<Tower>& towers, const std::vector<uint8_t>& leave,
                     std::vector<WorldVertex>* more, std::vector<uint32_t>* idx, std::vector<WorldGroup>* groups);
}  // namespace g2r
