// How much experience the player gets, times 1 to 10 ([Gameplay] Experience). All of it goes through the script function B_GivePlayerXP(add_xp).
// Its beginning in the game's memory jumps to a few instructions here, which multiply add_xp and jump back. The script file on disk is not
// touched; one that tools/script_patch.py has patched works too, and its own number is no longer used.
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr size_t kXpStub = 22;                    // bytes of script code
// code: the scripts' code, of `size` bytes; at: where the function begins; param: the symbol of its parameter; stub: kXpStub bytes that stay.
// False: another function than the one known; nothing is changed then. May be called again, also with another n.
bool XpHook(uint8_t* code, size_t size, uint32_t at, uint32_t param, uint8_t* stub, int n);
bool XpHooked(const uint8_t* code, size_t size, uint32_t at, const uint8_t* stub);   // still, or have the scripts been loaded again?

void ExperienceSet(int times);
int ExperienceTimes();
void ExperienceInstall();
void ExperienceOnFrame();                         // the game loads its scripts late, and may load them again
int ExperienceFunction();                         // the script function's number, or -1
bool ExperienceWorks();                           // false: the scripts or the game are not the known ones
