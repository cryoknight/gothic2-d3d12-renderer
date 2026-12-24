# Phase 4E group 11: everything else that does not move

- 442 more models (`tools/hd/odds.py`, `ODDS` in `pack.py`). Most by one rule: round pieces are bent as g2render bends them, square ones stay, and the surface follows the picture by at most 1.5 cm.
- Built differently: sacks and skull heaps (softer, lumpier), fireplaces and gravestone (stones stand out), straw (stalks), two carpets (thickness, waves, fringes), two bare bushes (real branches).
- Ropes (`tools/hd/rope.py`, asked for by the user): the coil and the rope on the bollard are laid turn by turn instead of painted on an angular body.
- Where one surface lies on another (a ribbon on a lid), neither moves: they came through each other.
- Checks: `refined` (light, size, surface, gaps, sides, places in the picture) with deliberate faults, the ribbon, the coil's roundness; pack self-test passed.
- Looked at: all of them beside their originals in rendered sheets; in the game the monastery's church, a room with fireplace and carpet, sacks, straw in a barn, the ship's deck with rope coils.
- Cost: graphics card 11.5 ms per frame at the last place measured. Meshes 604 MB, pack 3.2 GB.
- Self-test and pack build use more of the processor: about 3 and 3.5 minutes instead of 6 and more.
- Not seen in the game: items in the hand, on the ground and in the inventory, the bare bushes, Jharkendar, the Valley of Mines.
- Left as they are: the honey pot (several layers of cloth in one place), the magic door (invalid numbers), models with fewer than 12 or more than 3500 triangles, flat leaf carpets, water grass.

## After the review
- Hidden doors, secret walls, crystals, the blank rune, spikes, wrecks, sky domes and invisible helpers keep the game's shape (`odds.left`): relief would give the secrets away, or blunt the points.
- The light's rays meet the game's simple shape. A detailed surface up to 12 cm inside it was shadowed by it: g2render now measures that depth for each model when it loads and starts its rays that much farther out (`Inside` in `hd_pack.cpp`, `test_hd_shape_inside_the_simple_one_is_lit`). Bending goes at most 6 cm inwards.
- The ropes are only laid if the model is the game's own, by its triangles and size; a mod's gets the general treatment.
- `refined` also checks the sides and pictures of specially built models and notices 10 % turned triangles; faults are tried on a carpet, a bale and both ropes too. For the ropes it still does not notice missing triangles.
- Stalks per bale are limited, a carpet with a second part and models over 3500 triangles stay, water in a well stays flat, equal versions are written once.

## Fuller trees (the user: "some of those trees look sparser than before")
- The user was right: the tall firs covered 54-86 % of what the game's do, tree groups 78-89 %. The crown's outline was taken from the corners of the game's sheets, narrowed at the top, and the inside was nearly empty.
- Firs: outline from the painted needles, wide boughs in layers inside, slightly larger with distance. Broad-leaved crowns: larger and more twigs. Needles as dark as the game's.
- `cover.py` measures it from eight sides: every tree and bush covers at least 90 % of what the game's covers in every version, most over 100 %; part of the self-test, with a thinned fir as the fault.

## Loading
- With 1224 models g2render needed 28 s after its start until all were there, one a frame in the order of the alphabet: beach grass and wheat turned into the detailed ones in plain sight. Now what is in view comes first, the level's trees before that, and several a frame: 5 s, the level's firs found after 4 s (`test_hd_what_is_seen_comes_first`).
