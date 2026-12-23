// Trees built into the level mesh (Phase 1E): Gothic compiles most trees into zCBspTree's polygons, so they are not
// vobs and never sway. This finds each tree's trunk, branches and leaves by texture name and connectivity, so that
// g2render can bend the whole tree from its own base (WorldVertex::tree -> WorldTree).
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"
#include "world_dump.h"   // kMaxPolyVerts

enum TreePart : uint8_t { TREEPART_NONE, TREEPART_LEAF, TREEPART_BARK };
// By texture (or material) name: a word starting with TREE, LEAVE, LEAF, BRANCH, NEEDLE or BUSH is foliage, BARK is wood.
TreePart TreePartOf(const char* name);
uint32_t LevelTreePart(TreePart part, const char* texName);   // WorldTreePart

struct TreePoly {
    TreePart part;                // LEAF or BARK
    uint8_t n;
    float pos[kMaxPolyVerts][3];
};
// (*treeOf)[i]: polygon i's entry in *trees, 0 = it does not move. (*trees)[0] is the still entry. Bark without any
// leaves (stumps, logs, beams) does not move. scale: [Wind] Amplitude.
void GroupTrees(const std::vector<TreePoly>& polys, float scale, std::vector<uint32_t>* treeOf, std::vector<WorldTree>* trees);
