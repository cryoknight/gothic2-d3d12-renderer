#include "loot_armor.h"
#include "common.h"
#include "g2_addresses.h"
#include "hook.h"

namespace {
bool g_on = true, g_installed = false;
LootEngine g_game = {};
void __fastcall D_CreateList(void* list, void*) { LootCreateList(g_game, list); }
}  // namespace

void LootArmorEnable(bool on) { g_on = on; }
bool LootArmorInstalled() { return g_installed; }

void LootCreateList(const LootEngine& game, void* list) {
    game.createList(list, nullptr);
    void* const owner = *(void**)((uint8_t*)list + kLootListOwner);
    if (!g_on || !owner || !game.isHuman(owner, nullptr)) return;
    if (!game.isDead(owner, nullptr) && !game.isUnconscious(owner, nullptr)) return;
    if (void* const armor = game.wornArmor(owner, nullptr)) game.insert(list, nullptr, armor);   // the container's own Insert: it only lists it
}

void LootArmorInstall() {
    const struct { uintptr_t at; const uint8_t* head; size_t len; } known[] = {
        {g2::oCNpc_IsHuman, g2::oCNpc_IsHuman_head, sizeof(g2::oCNpc_IsHuman_head)}, {g2::oCNpc_IsDead, g2::oCNpc_IsDead_head, sizeof(g2::oCNpc_IsDead_head)},
        {g2::oCNpc_IsUnconscious, g2::oCNpc_IsUnconscious_head, sizeof(g2::oCNpc_IsUnconscious_head)},
        {g2::oCNpc_GetEquippedArmor, g2::oCNpc_GetEquippedArmor_head, sizeof(g2::oCNpc_GetEquippedArmor_head)},
        {g2::oCItemContainer_Insert, g2::oCItemContainer_Insert_head, sizeof(g2::oCItemContainer_Insert_head)}};
    for (const auto& k : known)
        if (memcmp((const void*)k.at, k.head, k.len)) { Log("loot: armour OFF, the function at %08X is not the known one", (unsigned)k.at); return; }
    g_game.isHuman = (decltype(g_game.isHuman))g2::oCNpc_IsHuman;
    g_game.isDead = (decltype(g_game.isDead))g2::oCNpc_IsDead;
    g_game.isUnconscious = (decltype(g_game.isUnconscious))g2::oCNpc_IsUnconscious;
    g_game.wornArmor = (decltype(g_game.wornArmor))g2::oCNpc_GetEquippedArmor;
    g_game.insert = (decltype(g_game.insert))g2::oCItemContainer_Insert;
    const HookSpec hook = {g2::oCNpcContainer_CreateList, (void*)&D_CreateList, g2::oCNpcContainer_CreateList_prologue, sizeof(g2::oCNpcContainer_CreateList_prologue), (void**)&g_game.createList, "oCNpcContainer::CreateList"};
    g_installed = InstallHookSet(&hook, 1);
    Log("loot: worn armour %s", g_installed ? "can be taken from the defeated" : "OFF (hook not installed)");
}
