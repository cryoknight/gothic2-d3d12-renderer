// The pots that hang or stand over a hearth: "using" one lights the logs under it or puts them out, and its broth steams while they burn
// (docs/2026-12-28-cauldrons.md). What is there already, flames, lights and sounds, is switched off and on again and never taken away, so the
// game saves the state by itself, but for the lights (PotsKeepDark); only where there never was a fire a new one is put.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"
#include "window_state.h"

enum class PotRole : uint8_t { None, HangingPot, StandingPot, Hearth, Flame, Effect, Light, Glow, Sound, MobFire };   // Glow: a light that never moves or goes out in the game
struct PotThing { void* vob; PotRole role; float world[16]; bool on; };   // object -> world, row vectors
struct Pot { void* vob; float broth[3], hearth[3]; float radius; uint32_t color; bool logs, burns; };   // broth: the middle of its surface; color: of the broth, 0xRRGGBB
struct PotEngine { void (*set)(const PotThing& t, bool on); void (*kindle)(void* pot, const float at[3]); };

void PotsFind(const std::vector<PotThing>& things, std::vector<Pot>* out);
const Pot* PotAtHand(const std::vector<Pot>& pots, const WindowHand& hand);         // null: none that has logs or a fire within reach and before the player
// The game loads every light at its full range: those of a fire that is out are put out again
void PotsKeepDark(const std::vector<Pot>& pots, const std::vector<PotThing>& things, const PotEngine& engine);
void PotSwitch(const Pot& pot, const std::vector<PotThing>& things, const PotEngine& engine);
// Steam, as effects of the packet behind the `draws` there are: returns how many it added, and counts its corners into *verts
void SteamStep(const std::vector<Pot>& pots, float seconds);
uint32_t SteamPut(uint8_t* slot, uint32_t draws, uint32_t* verts, const float view[16], double time);

// The game's side
void CauldronsInstall();
bool CauldronTake(const WindowHand& hand, const void* focus);    // the action key went down: true when it means a pot. focus: what the game would act on
void CauldronsOnFrame();                                         // between two frames, where the world may be changed
uint32_t CauldronsSteam(uint8_t* slot, uint32_t draws, uint32_t* verts, const float view[16], double time);   // once a frame
