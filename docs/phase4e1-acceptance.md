# Phase 4E, group 1 acceptance (High-Detail Models: the big broad-leaved trees)

GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium. Unattended sessions (`tools/autotest.py`), same spots off and on.

## The pack
`NW_NATURE_BIGTREE_356P` and `..._SUNNY_356P` (the same shape with dark and light leaves), 3 textures. Triangles in the four distance versions
(to 15 m, 40 m, 100 m, beyond): 44,000 / 18,000 / 8,000 / 2,200; the original has 351. `python tools/hd/pack.py --selftest`: extent, lowest
twigs, triangle limits, file format. The model format is now 2; enlarged textures keep format 1 and stay valid.

## In the levels
| Level | Dark crowns | Firs |
|---|---|---|
| Khorinis | 249 found exactly, 49 by one of the same height and reach; 95 % of the crown triangles replaced | 356 exactly, 204 by size; 99 % of the needles |

The search takes 4.2 s in the background (1.7 s before).

## Cost (hill by the town wall, 600-frame averages)
| | off | on |
|---|---|---|
| Graphics card per frame | 12.1 ms | 12.5 - 12.7 ms |
| Video memory | 1,024 MB | 1,570 MB (all high detail) |

## Found in the pictures and fixed
| Finding | Fix | Check |
|---|---|---|
| Crown too dense and dark close up | smaller twigs, a fifth lighter | by eye |
| Then far too thin at 40 m | more twigs in the distance versions, larger in proportion | by eye |
| Twigs up to 1.8 m below the original crown | each lifted to a height of its own | "twigs hang" in the self-test |
| A fir's branch between camera and player hid everything (since 4B) | leaves of detailed trees thin out from 3.2 m to 0.8 m | test_hd_leaves_thin_out_before_the_camera |
| Then its bare branches hung there | branches are a part of their own and fade with the leaves; trunks do not | by eye |
| All enlarged textures refused | the formats of models and textures have a number each | the tests write both as the tools do |

## Review (independent, read-only): no critical, five important findings, all fixed
| Finding | Fix | Check |
|---|---|---|
| A tree replaced by size stood at its lowest leaf, and the old trunk stayed, when a bush grew into it | trunks are worked out first; each leaf belongs to the nearest one | test_unmatched_crown_with_a_bush_in_its_tree |
| Leaves left beside a found tree became a tree in mid-air | no trunk, no tree | test_leaves_beside_a_found_tree_make_no_other |
| Other kinds of tree with the same leaves became maples | leaf and bark area must be like the maple's; limits from Khorinis' 87 trunks | test_unlike_crown_stays |
| One kind of tree could take the trunk of another | each trunk is one tree's | test_two_unmatched_kinds_in_one_tree |
| The tests could not see these | the four above, each seen failing first | |

Smaller ones, fixed too: the pack notices changed game textures; a missing game file leaves out that model only; the self-test compares kind and
leaf count; leaves of a fading tree thin out as well; an unknown kind of foliage is refused.

## Rulings
- About 5 % of Khorinis' crown triangles stay as they were: other kinds of tree (three to four times the bark), or pieces of crowns without a trunk.
- Dark and light trees are told apart by the leaf texture only (`LevelTreePart`), four names. Another mod's textures: its trees stay as they are.
- The trunk keeps the game's bark texture, so it matches the trees that stay.

## Not checked
Light crowns in the level (Khorinis has none built in); the Valley of Mines; Jharkendar's larger relatives of this tree (`ADDON_PLANTS_TREE_01_353P`
and others) stay as they are for now.

## Tests that failed once
- test_world_frame_composites_and_drops refused its first frame once in a full run (also seen once after an earlier merge); 37 repeats and
  two more full runs were clean. Unexplained. It now prints how long it waited and where the fence stood.
- test_big_texture_near_one_first gave the loader a fixed number of frames; it now waits for the result.
