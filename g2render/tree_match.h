// Phase 4B: finds the firs that are part of the level mesh, so that detailed ones can stand in their places. The level's
// triangles are the models' own, moved: one with the same texture coordinates as a model's gives a turn, a size and a place.
#pragma once
#include <atomic>
#include <stdint.h>
#include <vector>
#include "hd_pack.h"

namespace g2r {
struct TreeTri {                         // a level triangle of a tree
    float pos[3][3], uv[3][2];
    uint32_t first;                      // of its three indices
    uint32_t tree;                       // WorldTree
    uint32_t color;                      // static light, mean of the corners (D3DCOLOR)
    uint32_t part;                       // WorldTreePart
};
struct FoundTree {
    int model;
    float world[16];                     // model -> world, row vectors
    uint32_t tree, color;
    float minY, maxY;                    // of the model
    bool exact;                          // else: a fir of the same height and width
};
struct TreeMatch { std::vector<FoundTree> trees; std::vector<uint8_t> gone; };   // gone: per TreeTri, 1: replaced
// Empty when `stop` was set meanwhile.
TreeMatch MatchTrees(const std::vector<TreeTri>& tris, const std::vector<const HdModel*>& models, const std::atomic<bool>& stop);
}  // namespace g2r
