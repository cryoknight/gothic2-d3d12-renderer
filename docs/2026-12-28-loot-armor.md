# Loot Armour (2026-12-28)

The user: when a human is defeated, their armour becomes a lootable item in their inventory, and once the player takes it,
the body is shown without it.

**What the game does.** The list for a body is an `oCNpcContainer`; its `CreateList` leaves out every item of the armour
category and everything still worn. Its "take" path already undresses the owner (`oCNpc::UnequipItem`), which clears the
torso slot and rebuilds the body (`oCNpc::InitModel`). So nothing but the list stood in the way.

**What we do.** `src/loot_armor.cpp` hooks `CreateList` and adds the armour in the torso slot, for a human (guild 16 or
less) who is dead or unconscious. `[Gameplay] LootArmor` (default 1), a row in the settings screen, in every graphics mode.
The six functions used are compared with the known exe first; if one differs, the feature is off and its row says so.

**Rulings**
- Only the worn armour. Armour a person carries besides stays hidden, as in the original game (traders' stock, story items).
- Other worn things are left as the game has them.
- Everybody of a human guild, story characters too.
- Someone knocked out gets up without the armour.
- Not tried: saving after taking the armour, and loading that.

**Seen in the game:** a city guard killed (list, armour taken, bare body); a mercenary knocked out (armour taken, in the
hero's inventory exactly once, up again after 24 s). The game closes the list when the body leaves the hero's focus; with
the feature off it does the same.
