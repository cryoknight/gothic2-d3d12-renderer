// How near the player creatures and people exist. The game adds those within 45 m of the player and takes them away
// beyond 50 m; farther ones neither move nor are drawn (oCSpawnManager; read out of its code 2026-12-26).
#pragma once

void CreatureRangeInit(float* insert, float* remove);   // where the game keeps the two distances, cm; null: not known
float CreatureRange();                                  // the one in effect, cm; 0: not known
void CreatureRangeSet(float cm);                        // [Creatures] Distance; 0, or nearer than the game's own: as the game has it
