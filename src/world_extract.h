// Static world extraction (Phase 1B Task 3): zCBspTree polygons -> triangle fans in the shared blob's world region
// (layout: WorldHeader in src/ipc/g2ipc.h), grouped by (material, lightmap texture). Blended materials (water) and
// portal polygons ('P:' names) are left out: the stream keeps drawing blended ones, portals are invisible.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ipc/g2ipc.h"

// Writes the world of bspTree (zCBspTree*) into blob[0, cap): header at the start, worldSeq 0 while writing.
// False when the tree is unreadable or the world does not fit ("world: blob too small" logged); then neither the
// blob nor *out is touched. On success *out is a copy of the header, worldSeq one higher than the last success.
bool WorldExtract(void* bspTree, uint8_t* blob, size_t cap, WorldHeader* out);

// Called at zCBspTree::Render entry with [World] Source=engine: extracts a new level's world into the link's
// blob once, registers its textures with the texture feed and publishes ControlBlock::worldSeq.
void WorldOnBspRender(void* bspTree);
// Forget the extracted world (a later tree is extracted again even at the same address).
void WorldForget();
