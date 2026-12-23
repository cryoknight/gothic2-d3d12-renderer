#include <ctype.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <unordered_map>
#include "world_trees.h"

namespace {
// engine wind strengths, as the level gives them to its tree vobs (NW: trees 0.3 - 0.5) and vob_frame.cpp to bushes
constexpr float kTreeStrength = 0.3f, kBushStrength = 0.02f;
constexpr float kTreeHeight = 300.0f;     // cm: lower plants bend like bushes
constexpr float kCell = 500.0f;           // xz grid for the overlap searches
constexpr float kBarkGap = 30.0f, kLeafGap = 100.0f, kLeafReach = 600.0f;   // cm

struct Comp {                             // polygons of one part that share vertices
    TreePart part;
    float lo[3] = {3e38f, 3e38f, 3e38f}, hi[3] = {-3e38f, -3e38f, -3e38f};
    int root = -1;                        // the trunk it belongs to
};
uint32_t Find(std::vector<uint32_t>& p, uint32_t x) { while (p[x] != x) x = p[x] = p[p[x]]; return x; }

struct Key {
    int32_t x, y, z; uint32_t part;
    bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z && part == o.part; }
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        uint64_t h = (uint32_t)k.x * 0x9E3779B97F4A7C15ull;
        h = (h ^ (h >> 29) ^ (uint32_t)k.y) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (h >> 29) ^ (uint32_t)k.z) * 0x94D049BB133111EBull;
        return (size_t)(h ^ (h >> 32) ^ k.part);
    }
};
// The volume two boxes share once a is grown by gap (0: they do not touch).
float Overlap(const Comp& a, const Comp& b, float gap) {
    float v = 1;
    for (int k = 0; k < 3; ++k) {
        const float d = (std::min)(a.hi[k] + gap, b.hi[k]) - (std::max)(a.lo[k] - gap, b.lo[k]);
        if (d <= 0) return 0;
        v *= d;
    }
    return v;
}
struct Grid {
    std::unordered_map<uint64_t, std::vector<int>> cells;
    static uint64_t Id(int x, int z) { return ((uint64_t)(uint32_t)x << 32) | (uint32_t)z; }
    template <class F> static void Cells(const Comp& c, float gap, F f) {
        const int x1 = (int)floorf((c.hi[0] + gap) / kCell), z1 = (int)floorf((c.hi[2] + gap) / kCell);
        for (int x = (int)floorf((c.lo[0] - gap) / kCell); x <= x1; ++x)
            for (int z = (int)floorf((c.lo[2] - gap) / kCell); z <= z1; ++z) f(Id(x, z));
    }
    void Add(int i, const Comp& c) { Cells(c, 0, [&](uint64_t id) { cells[id].push_back(i); }); }
    void Near(const Comp& c, float gap, std::vector<int>* out) const {   // each candidate once
        out->clear();
        Cells(c, gap, [&](uint64_t id) {
            auto it = cells.find(id);
            if (it != cells.end()) out->insert(out->end(), it->second.begin(), it->second.end());
        });
        std::sort(out->begin(), out->end());
        out->erase(std::unique(out->begin(), out->end()), out->end());
    }
};
}  // namespace

TreePart TreePartOf(const char* name) {
    if (!name) return TREEPART_NONE;
    auto word = [name](const char* w) {   // at the start of a word: STREET is not a TREE
        const size_t n = strlen(w);
        for (const char* p = name; *p; ++p)
            if (_strnicmp(p, w, n) == 0 && (p == name || !isalpha((unsigned char)p[-1]))) return true;
        return false;
    };
    if (word("BARK")) return TREEPART_BARK;
    for (const char* w : {"TREE", "LEAVE", "LEAF", "BRANCH", "NEEDLE", "BUSH"})
        if (word(w)) return TREEPART_LEAF;
    return TREEPART_NONE;
}

uint32_t LevelTreePart(TreePart part, const char* texName) {
    if (part != TREEPART_LEAF) return part == TREEPART_BARK ? WORLD_BARK : WORLD_NO_TREE;
    char n[64] = {};
    for (int i = 0; i < 63 && texName[i] && texName[i] != '.'; ++i) n[i] = (char)toupper((unsigned char)texName[i]);
    if (strstr(n, "NEEDLE")) return WORLD_NEEDLES;
    if (!strcmp(n, "NW_NATURE_TREE_04") || !strcmp(n, "NW_NATURE_BRANCH_01")) return WORLD_CROWN;
    if (!strcmp(n, "NW_NATURE_TREE_01") || !strcmp(n, "NW_NATURE_BRANCH_04")) return WORLD_CROWN_SUNNY;
    return WORLD_LEAVES;
}

void GroupTrees(const std::vector<TreePoly>& polys, float scale, std::vector<uint32_t>* treeOf, std::vector<WorldTree>* trees) {
    const uint32_t n = (uint32_t)polys.size();
    treeOf->assign(n, 0);
    trees->assign(1, WorldTree{});
    if (!n || !(scale > 0)) return;

    // 1. polygons of one part that share a vertex position are one component
    std::vector<uint32_t> parent(n);
    for (uint32_t i = 0; i < n; ++i) parent[i] = i;
    {
        std::unordered_map<Key, uint32_t, KeyHash> at;
        at.reserve((size_t)n * 2);
        for (uint32_t i = 0; i < n; ++i)
            for (int v = 0; v < polys[i].n; ++v) {
                const float* q = polys[i].pos[v];
                const Key k = {(int32_t)floorf(q[0] + 0.5f), (int32_t)floorf(q[1] + 0.5f), (int32_t)floorf(q[2] + 0.5f), polys[i].part};
                auto r = at.emplace(k, i);
                if (!r.second) { const uint32_t a = Find(parent, i), b = Find(parent, r.first->second); if (a != b) parent[a] = b; }
            }
    }
    std::vector<Comp> comps;
    std::vector<int> compOf(n), slot(n, -1);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t r = Find(parent, i);
        if (slot[r] < 0) { slot[r] = (int)comps.size(); comps.emplace_back(); comps.back().part = polys[i].part; }
        Comp& c = comps[compOf[i] = slot[r]];
        for (int v = 0; v < polys[i].n; ++v)
            for (int k = 0; k < 3; ++k) {
                c.lo[k] = (std::min)(c.lo[k], polys[i].pos[v][k]);
                c.hi[k] = (std::max)(c.hi[k], polys[i].pos[v][k]);
            }
    }

    // 2. bark: a branch belongs to the wood it sticks in that starts lower; what sticks in nothing is a trunk
    Grid bark;
    for (int i = 0; i < (int)comps.size(); ++i) if (comps[i].part == TREEPART_BARK) bark.Add(i, comps[i]);
    std::vector<int> up(comps.size(), -1), near_;
    for (int i = 0; i < (int)comps.size(); ++i) {
        if (comps[i].part != TREEPART_BARK) continue;
        float best = 0;
        bark.Near(comps[i], kBarkGap, &near_);
        for (int j : near_) {
            if (comps[j].lo[1] >= comps[i].lo[1] - 1) continue;   // strictly lower: no cycles
            const float o = Overlap(comps[i], comps[j], kBarkGap);
            if (o > best) { best = o; up[i] = j; }
        }
    }
    for (int i = 0; i < (int)comps.size(); ++i) {
        if (comps[i].part != TREEPART_BARK) continue;
        int r = i;
        while (up[r] >= 0) r = up[r];
        comps[i].root = r;
    }

    // 3. leaves: the trunk whose wood they share most space with, else the nearest trunk in reach, else a bush
    std::unordered_map<int, float> share;
    for (int i = 0; i < (int)comps.size(); ++i) {
        Comp& c = comps[i];
        if (c.part != TREEPART_LEAF) continue;
        share.clear();
        bark.Near(c, kLeafReach, &near_);
        float best = 0, bestD = kLeafReach * kLeafReach;
        int nearest = -1;
        for (int j : near_) {
            const float o = Overlap(c, comps[j], kLeafGap);
            if (o > 0) {
                const float s = share[comps[j].root] += o;
                if (s > best) { best = s; c.root = comps[j].root; }
            }
            float d = 0;   // xz distance between the boxes
            for (int k = 0; k < 3; k += 2) {
                const float g = (std::max)((std::max)(c.lo[k] - comps[j].hi[k], comps[j].lo[k] - c.hi[k]), 0.0f);
                d += g * g;
            }
            if (d < bestD && comps[j].lo[1] < c.hi[1] && comps[j].hi[1] + kLeafReach > c.lo[1]) { bestD = d; nearest = comps[j].root; }
        }
        if (c.root < 0) c.root = nearest;
        if (c.root < 0) c.root = i;
    }

    // 4. one entry per trunk with leaves (or bush)
    struct G { float lo = 3e38f, hi = -3e38f; bool leaf = false; };
    std::vector<G> g(comps.size());
    for (const Comp& c : comps) {
        G& t = g[c.root];
        t.hi = (std::max)(t.hi, c.hi[1]);
        if (c.part == TREEPART_LEAF) t.leaf = true;
    }
    std::vector<uint32_t> entry(comps.size(), 0);
    for (size_t i = 0; i < comps.size(); ++i) {
        if (comps[i].root != (int)i || !g[i].leaf) continue;
        const Comp& c = comps[i];
        WorldTree t;
        t.minY = c.lo[1];   // the trunk's foot, so that it stays on the ground
        t.maxY = g[i].hi;
        const bool tree = c.part == TREEPART_BARK && t.maxY - t.minY >= kTreeHeight;
        t.wind = sqrtf(tree ? kTreeStrength : kBushStrength) * scale;
        t.phase = (c.lo[0] + c.hi[0]) * 0.5f * 0.0021f + (c.lo[2] + c.hi[2]) * 0.5f * 0.0017f;   // as wind.h
        entry[i] = (uint32_t)trees->size();
        trees->push_back(t);
    }
    for (uint32_t i = 0; i < n; ++i) (*treeOf)[i] = entry[comps[compOf[i]].root];
}
