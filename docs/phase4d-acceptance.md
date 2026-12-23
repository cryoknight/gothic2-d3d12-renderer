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
- Rays meet the original mesh; where the round surface lies inside it, shadow rays start that much further out (steps of 2, 5, 12 cm).
- An edge stays sharp where a panel meets something three times narrower (a bevel), and where long strips meet at their ends.
- A mesh is rounded once all its textures are there: which parts have holes decides which edges stay straight. Later changes do not count.
- With the option off nothing is worked out.

## Review (0 critical, 5 important, all fixed)
Lids with a bevel bulged by 9 cm; a crack beside a part whose texture came late; shadow rays started up to 10 cm too far out, and characters
ignored the shift; the tests could not see cracks nor a mesh swapped during the work (now tried with a renderer broken on purpose: both fail).
The ray shift itself has no automatic test: it was checked by eye on the player's neck in a dark room.

Known and left: objects lose their roundness at once when they start to fade; an open rim may bend beside a straight neighbour in another
mesh; each rounded mesh takes at least 64 KB of system memory; single flickering pixels at shared edges are possible, none were seen.

## Not checked in the game
Conversations close up, the inventory, fights, bows being drawn, creatures other than sheep, the Valley of Mines, long play.
