# Phase 4E group 7: weapons, arrows and bolts

`tools/hd/weapon.py` rebuilds the 114 weapon models (ITMW_, ITRW_) from their parts. A part is told by the strip of the picture it shows:
blades get a flat middle, ground edges and a real groove; axe heads and outlines are curved; grips, shafts, pommels and mace balls are
round, with the cord, leather and ornament of the picture raised. The game's pictures and materials stay.

| Triangles (least / middle / most) | to 3.5 m | to 9 m | to 22 m | beyond |
|---|---|---|---|---|
| 114 models | 4432 / 7448 / 8988 | 1252 / 2368 / 2992 | 434 / 992 / 1394 | 20 / 112 / 1394 |

(distances times the size.) Where the game's own has more than 0.4 of a version's budget, that version is the game's own: the BLADES and GOOD
staves are detailed to 3.5 m only. Light rays and shadows use the game's own simple shape.

- Withdrawn: group 4's "weapons keep the rounded shapes of 4D". The user wants no model left as it is (2026-12-23).
- Left out: the ITPFX_BELIARWEAPON overlays (glow of the skull sword), which are effects. Bows and crossbows are animated and come later.

## Self-test
For every weapon and version: number of triangles, finer than the game's and never finer than the version before, normals, its outer box at
most 1.6 cm larger and 1 cm smaller, distance to the game's surface both ways (nothing above 2.4 cm, 3 % above 1.4 cm), the right place of
the picture, every connected piece of the game's model there and as wide as it was, no parallel surfaces within .02 cm, no open edges in the
middle of a surface, and whether a surface's inside can be seen from outside. The farther versions may be a little coarser.
Damage made on purpose to the nearest version (9 weapons): pieces missing, collapsed, moved 2 cm, turned over or with the picture shifted
were all noticed (40 to 46 cases each); holes of 3 cm radius 18 of 20, of 1.5 cm 11 of 18; 3 % of the triangles turned over 19 of 20.
The build looks at every weapon in the same way: one that fails (a mod's, say) keeps the game's own model. The self-test checks several
models at once.

## Review, 0 critical, 3 important, 7 minor
- Fixed: the collars of the 12 mage staves were ground to thin discs; a model without any area hung the build; the self-check missed whole
  pieces and holes. Found by the stricter check: shafts of four orc weapons were ground flat, a pommel was cut short.
- Fixed: nearly parallel surfaces on the raw paladin sword (sheet and ridge now cross at an angle), an empty part stopped the self-test,
  the square sledgehammer was round, pommels lost their eye.
- Left: the angular heads of WARHAMMER_03 are round; on AXE_HEAVY_04 the tip of the collar sinks into the shaft; on AXE_03 a metal band
  of the shaft shows; how far a surface lies inside the game's own for light rays is measured (fine today) but not tested.

## Seen
- All different weapons on contact sheets, nearest version; five of them in all versions.
- In the game, high detail off and on: the skull sword on the back and in the hand, the inventory's weapons. No gaps in the pictures; flicker cannot be judged from them.
- Cost in front of the town wall: not measurable (8.7 to 9.7 ms a frame with and without).
- NOT seen: a weapon lying in the world (none stood at the places tried), a fight, weapons in the hands of others close up, orc weapons,
  how the simpler versions follow each other while walking.
