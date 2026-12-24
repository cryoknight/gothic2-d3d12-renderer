# Phase 4E group 7: weapons, arrows and bolts

`tools/hd/weapon.py` rebuilds the 114 weapon models (ITMW_, ITRW_) from their parts. A part is told by the strip of the picture it shows:
blades get a flat middle, ground edges and a real groove; axe heads and outlines are curved; grips, shafts, pommels and mace balls are
round, with the cord, leather and ornament of the picture raised. The game's pictures and materials stay.

| Triangles (least / middle / most) | to 3.5 m | to 9 m | to 22 m | beyond |
|---|---|---|---|---|
| 114 models | 4432 / 7330 / 8988 | 1252 / 2354 / 2992 | 434 / 996 / 1394 | 20 / 112 / 1394 |

(distances times the size.) Light rays and shadows use the game's own simple shape.

- Withdrawn: group 4's "weapons keep the rounded shapes of 4D". The user wants no model left as it is (2026-12-23).
- Left out: the ITPFX_BELIARWEAPON overlays (glow of the skull sword), which are effects. Bows and crossbows are animated and come later.

## Self-test
For every weapon and version: number of triangles, finer than the game's and never finer than the version before, normals, at most 1.6 cm
larger and 1 cm smaller, distance to the game's surface both ways, the right place of the picture, and whether a surface's inside can be
seen from outside. The first builder failed on all 114. The farther versions may be a little coarser: 5 / 8 / 8 % of the picture off by
more than 5 %, and .7 / 1 / 1.5 % of looks inside. The self-test now checks several models at once (1:46 instead of 3:56 minutes).

## Seen
- All different weapons on contact sheets, nearest version; five of them in all versions.
- In the game, high detail off and on: the skull sword on the back and in the hand, the inventory's weapons. No gaps, no flicker in the pictures.
- Cost in front of the town wall: not measurable (8.7 to 9.7 ms a frame with and without).
- NOT seen: a weapon lying in the world (none stood at the places tried), a fight, weapons in the hands of others close up, orc weapons,
  how the simpler versions follow each other while walking.
