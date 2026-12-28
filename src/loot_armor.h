// The armour a defeated person wears can be taken like their other belongings ([Gameplay] LootArmor). The game leaves
// every armour out of the list it shows for a body (oCNpcContainer::CreateList); the worn one is added to it here. What
// follows is the game's own: taking a worn item undresses its owner first (oCNpc::UnequipItem), and that rebuilds the body.
#pragma once
#include <stdint.h>

struct LootEngine {                                 // the game's own functions; thiscall ones as fastcall
    void(__fastcall* createList)(void* list, void*);
    int(__fastcall* isHuman)(void* npc, void*);
    int(__fastcall* isDead)(void* npc, void*);
    int(__fastcall* isUnconscious)(void* npc, void*);
    void*(__fastcall* wornArmor)(void* npc, void*);  // null: none
    void*(__fastcall* insert)(void* list, void*, void* item);
};
constexpr uintptr_t kLootListOwner = 0xA0;          // oCNpcContainer: oCNpc*
void LootArmorEnable(bool on);
void LootCreateList(const LootEngine& game, void* list);   // the game's list, and the armour
void LootArmorInstall();
bool LootArmorInstalled();
