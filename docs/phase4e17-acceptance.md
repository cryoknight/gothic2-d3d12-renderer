# High-detail models, group 17: grilles, rice and other leftovers

- `tools/hd/grille.py`: 18 models whose bars were painted on flat sheets (castle gates, wells, cages, the arena's and the ore heap's fence, the kitchen's grate)
  have bars of iron: standing ones in front of lying ones, rivets where they cross. What is not grille stays with its present builder. Of two sheets back to back one grille is made.
- `plants.rice`: rice (one and the field of 20), swampweed: arching leaves, ears with single grains; the roots stay the game's. New picture `HD_RICE` in the colours of the game's.
- `odds`: the round carpet is round, with fringes; beer, mutton and fish soup (their stray triangles without a picture get that of their neighbours); the lever's post.
- The pack uses as many workers as the memory allows (it ran out of memory beside other programs).

Left as they are, on purpose: secret doors and walls, crystals, spikes, shipwrecks, the honey and the mole rat pot (several layers of cloth in one place), what is never seen
(markers, sky domes, effect helpers), rugs whose picture the game does not have (OC_EBA_FURE_SMALL), flat cut-outs far overhead (OW_CAVEWEBS_V1, ADDON_PLANTS_BLAETTERDACH_02_6P),
and models that are dense already (treasure, field grave).

Checks: `grille.faults` compares every sheet of each version from the front with the painted picture, and the middle and surface of the parts that hold it with the game's. It runs in the self-test
and in every pack build, so a mod that paints the grille elsewhere keeps the game's flat one. Rice goes through `grown`, the rest through `refined`; for rice and the round carpet these do not
notice a version that is 10 % smaller or lacks a third of its triangles, and for rice not one with its normals reversed.

Group 18, the same branch: the suits of armour on stands, the paladins' armour as items, warg fur and field graves are rounded. The game's archives lack the picture of their helmets and of the fur;
those parts stay plain, as in the game. The water mage's robe (creased when rounded) and the treasure heap (3,511 triangles) stay.

## Review (independent, 2026-12-25)

- Fixed: up to High, paladins' armour had lost the sheen it always had (`test_armour_keeps_its_shine_without_mirrors`). Mirrors showed lamps through walls and no moonlight (`test_mirror_shows_no_lamp_through_a_wall`: 140 instead of 37).
- Fixed: the pack build did not run the grille's check; a model with a triangle without area or with invalid numbers let it hang (`pack.spoiled`); the check looked at three sheets only and not at what holds them.
- Fixed: the default of `DeadlineMs` is what is used, 60.
- Stays: a g2render that steadily needs 100 to 150 ms with Ultra is waited for, which means 7 to 10 pictures a second until a lower level is chosen.

## Seen in the game

2026-12-25, Khorinis and the Valley of Mines, by unattended tours: castle gate, cage and well gate have bars with depth and rivets; the round carpet lies round in the library, in the
Valley's castle and in its upper room. The suits of armour on stands and a field grave look right too.
Not seen in the game: the armour items, warg fur, rice, swampweed, beer, mutton, fish soup, the lever's post, the other grilles.
