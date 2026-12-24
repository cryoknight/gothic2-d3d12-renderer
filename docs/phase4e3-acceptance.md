# Phase 4E, group 3 acceptance (High-Detail Models: rocks, stumps, logs)

GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium. Unattended sessions in Khorinis, same spots off and on.

## The pack
40 models (`tools/hd/rock.py`): 14 stones and stone-circle parts, 7 stumps and logs, 6 stones of Jharkendar, 12 stones and a tree root of the
Valley of Mines. The game's own shape, cut finer (up to 14,000 triangles close up, 30 to 1,082 before) and roughened by chipped faces (stone) or
ridges (bark). The game's texture stays where it was: a part of a pack model can now name a part of the game's model instead of a texture
(test_hd_part_with_the_games_texture).

## Rulings
- Only outwards, up to 1 cm where one can stand or a thing can lie (shaded as if rougher) and 22 cm on steep sides, less on small stones: rays meet the game's simple shape, and people stand on that.
- Rock faces, cliffs and boulders that are part of the level keep their shape.
- OW_LOB_TREE_ROOT_V1 stays as it is: sheets folded both ways, there is no outside.
- Crystals, gravestones, statues and cut building stones stay as they are.

## Self-test (`python tools/hd/pack.py --selftest`)
Every version and part: outline and texture range against the game's own part, height where one can stand, roughness of the sides, facing against
the normals in the game's file, open edges (at most a third more), triangle limit. Eight kinds of damage done on purpose are all noticed.

## Not checked
The stones of the Valley of Mines and most of Jharkendar in the game: no savegame there outdoors.

## Review (independent, read-only): no critical, five important findings, fixed
- Low things on a stone lost their ray-traced shadow: rays start as near as on the game's model (test_hd_stone_keeps_the_shadow_of_a_small_thing).
- Things lying on stones and stumps could be buried, and slopes rose more than said: 1 cm at most up to 53 degrees.
- Small stones of a group swelled like boulders: each is measured by itself.
- The self-test missed most damage: see above.
- Smaller, fixed too: folded triangles, leaves sinking into the bark, game materials in models of the level's trees are refused.

Known: two meshes of one name but with different textures in one level would share the last one's (none found).
