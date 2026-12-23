# Phase 4D acceptance: rounded shapes (2026-12-23)

Checked by automated runs of the game (tools/autotest.py) in RTX mode, High-Detail Models on and off at the same spot:

| Place | Seen |
|---|---|
| Town, the player from behind | head, collar, sleeves and pommel round; the bow's string, blades and the wooden sword unchanged |
| Town, militia | shoulders and skirt round, face as before |
| Monastery, Khorinis path (sheep), prison room, waterfall pool, Jharkendar temple | nothing torn, swollen or missing |

- Time on the graphics card, town, all high detail (firs, textures, shapes) on 11.1 ms, off 9.9 ms (limit: 2 ms more).
- Tests: a barrel within 4 mm of round and closed; objects, skinned bodies and inventory items wider when on and as before when off;
  boxes unchanged; a replaced mesh never shows the old one's curves; strings stay thin.

## Rulings
- Skins and heads: an edge is bent only where both sides move with the same bones and are shaded the same; a narrow triangle's long edge never.
- Fading and see-through things, leaves and the level mesh are not rounded.
- Rays meet the original mesh; shadow rays start as far outside as the point moved.

## Not checked in the game
Conversations close up, the inventory, fights, bows being drawn, creatures other than sheep, the Valley of Mines, long play.
