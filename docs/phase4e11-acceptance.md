# Phase 4E group 11: everything else that does not move

- 484 more models (`tools/hd/odds.py`, `ODDS` in `pack.py`). Most by one rule: round pieces are bent as g2render bends them, square ones stay, and the surface follows the picture by at most 1.5 cm.
- Built differently: sacks and skull heaps (softer, lumpier), fireplaces and gravestone (stones stand out), straw (stalks), two carpets (thickness, waves, fringes), two bare bushes (real branches).
- Ropes (`tools/hd/rope.py`, asked for by the user): the coil and the rope on the bollard are laid turn by turn instead of painted on an angular body.
- Where one surface lies on another (a ribbon on a lid), neither moves: they came through each other.
- Checks: `refined` (light, size, surface, gaps, sides, places in the picture) with deliberate faults, the ribbon, the coil's roundness; pack self-test passed.
- Looked at: all of them beside their originals in rendered sheets; in the game the monastery's church, a room with fireplace and carpet, sacks, straw in a barn, the ship's deck with rope coils.
- Cost: graphics card 11.5 ms per frame at the last place measured. Meshes 604 MB, pack 3.2 GB.
- Self-test and pack build use more of the processor: about 3 and 3.5 minutes instead of 6 and more.
- Not seen in the game: items in the hand, on the ground and in the inventory, the bare bushes, Jharkendar, the Valley of Mines.
- Left as they are: the honey pot (several layers of cloth in one place), the magic door (invalid numbers), models with fewer than 12 or more than 3500 triangles, flat leaf carpets, water grass.
