# Phase 4E, group 3 acceptance (High-Detail Models: rocks, stumps, logs)

GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium. Unattended sessions in Khorinis, same spots off and on.

## The pack
40 models (`tools/hd/rock.py`): 14 stones and stone-circle parts, 7 stumps and logs, 6 stones of Jharkendar, 12 stones and a tree root of the
Valley of Mines. The game's own shape, cut finer (up to 14,000 triangles close up, 40 to 480 before) and roughened by chipped faces (stone) or
ridges (bark). The game's texture stays where it was: a part of a pack model can now name a part of the game's model instead of a texture
(test_hd_part_with_the_games_texture).

## Rulings
- Only outwards, up to 5 cm where one can stand and 22 cm on the sides: rays meet the game's simple shape, and people stand on that.
- Rock faces, cliffs and boulders that are part of the level keep their shape.
- OW_LOB_TREE_ROOT_V1 stays as it is: sheets folded both ways, there is no outside.
- Crystals, gravestones, statues and cut building stones stay as they are.

## Self-test (`python tools/hd/pack.py --selftest`)
Every version: not inside the original's outline, at most 23 cm outside, all parts present, no new open edges, normals, facing, triangle limit.

## Not checked
The stones of the Valley of Mines and most of Jharkendar in the game: no savegame there outdoors.
