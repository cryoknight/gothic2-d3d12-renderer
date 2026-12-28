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

// Publishes bspTree's world into world[0, cap) and c->worldSeq. True when bspTree is the published world (extracted
// now or earlier). A new tree first sets c->worldSeq = 0, so the previous level is never composited; a tree that
// failed to extract is not retried (false until another tree comes); trees under minPolys are not the world.
bool WorldPublish(void* bspTree, uint8_t* world, size_t cap, ControlBlock* c, int minPolys);
// Called at zCBspTree::Render entry with [World] Source=engine: WorldPublish into the link's blob (minPolys 1000).
// True when this tree's draws may be replaced by g2render's world (pass it to WorldFrameBspBegin).
bool WorldOnBspRender(void* bspTree);
// Phase 1F: whether a DirectDraw surface is the texture of the published world's water (null: no).
bool WorldIsWaterSurface(void* surface, bool falls = false);   // falls: only those of waterfalls
// Forget the extracted world (a later tree is extracted again even at the same address).
void WorldForget();
// g2render is new and knows nothing: withdraws the level and all that was sent. The next WorldPublish of the same tree sends it
// again from the region, without reading the game's level a second time.
void WorldSendAgain(ControlBlock* c);
// Phase 1E: find the level mesh's trees and let g2render sway them ([Vegetation] Source=engine, [Wind] Amplitude).
void WorldTreesEnable(bool on, float scale);
// Phase 1E: comma-separated parts of ground texture or material names that grass grows on ("" = none). Decals, grass
// blades and transition strips (DECAL, SPITZEN, TRANS) never match.
void WorldClutterMaterials(const char* list);
bool IsClutterGround(const char* name);
bool IsForestGround(const char* texture);    // the dark soil of deep forests, where no grass grows
bool IsNaturalGround(const char* texture);   // earth, grass, sand, rock, caves; not what is built, grows or flows
bool IsRock(const char* texture);            // of the natural ground: rock faces, not soil, sand or paths
bool IsNature(const char* texture);          // that, or moss, crystal, roots: not built by people
// A zCMaterial as the world classifies it: *skip for blended (zTRnd_AlphaBlendFunc > 1) and portal materials, alpha
// test when the texture has alpha. False when unreadable.
struct WorldSkips { uint32_t tooFew, noMaterial, unreadable, blended, portal, occluder; };
// The game closes the doorways of rooms farther away with a dark panel. Whether a polygon with these corners lies in one of the
// published level's doorways (its 'P:' polygons).
bool WorldIsDoorway(const float (*pos)[3], int n);
WorldSkips WorldExtractLastSkips();   // the last WorldExtract's skipped polygons by reason
bool ReadWorldMaterial(uintptr_t mat, WorldMaterial* m, bool* skip);
// A material the engine alpha-blends (glass, decals): true with its texture and colour. False for solid ones, portals,
// occluders and the add/subtract/multiply functions.
bool ReadBlendMaterial(uintptr_t mat, WorldMaterial* m);
float MaterialShine(uintptr_t mat);         // environment mapping strength 0..1, 0 when the material has none
