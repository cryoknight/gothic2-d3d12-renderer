#include "creature_range.h"

namespace {
float *g_insert = nullptr, *g_remove = nullptr;
float g_own[2] = {};       // the game's values while ours are in their place
float g_put[2] = {};       // ours
bool g_ours = false;
}  // namespace

void CreatureRangeInit(float* insert, float* remove) { g_insert = insert; g_remove = remove; g_ours = false; }

float CreatureRange() { return g_insert && *g_insert > 0 && *g_insert < 1e6f ? *g_insert : 0; }

void CreatureRangeSet(float cm) {
    if (!g_insert || !g_remove) return;
    if (g_ours && *g_insert == g_put[0] && *g_remove == g_put[1]) { *g_insert = g_own[0]; *g_remove = g_own[1]; }   // else its console changed them since
    g_ours = false;
    const float insert = *g_insert, remove = *g_remove;
    if (!(insert > 0 && remove >= insert && remove < 1e6f) || !(cm > insert)) return;
    g_own[0] = insert; g_own[1] = remove; g_ours = true;
    *g_insert = g_put[0] = cm;
    *g_remove = g_put[1] = cm + (remove - insert);   // the same gap: one that walks along the edge does not come and go
}
