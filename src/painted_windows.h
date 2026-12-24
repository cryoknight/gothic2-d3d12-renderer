// Windows that are only painted on the level's walls (docs/2026-12-24-windows-design.md, stage 4): found by the place of the pane in the
// wall's picture. Plain geometry on the level as it is sent to g2render.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

uint32_t PaintedKindOf(const char* texture);   // WINDOW_PAINTED_RICH, WINDOW_PAINTED_SHUT or 0
struct PaintedGroup { uint32_t kind, firstIndex, indexCount; };   // kind 0: other walls, which may lie behind
// Only windows that are there as a whole and upright. Adds WINDOW_ROOM to the kind where no wall follows within 1.5 m: nothing is to be seen there.
uint32_t PaintedFind(const WorldVertex* v, const uint32_t* idx, const PaintedGroup* g, uint32_t ng, WorldWindow* out, uint32_t max);
