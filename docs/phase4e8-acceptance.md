# 4E group 8: wood, first part (2026-12-24)

What was asked: every model gets a detailed version, built from real parts; the fences more worn; realistic by my own judgement.

## What is in it
- `tools/hd/board.py`: 7 worn fences and railings, 74 models of boards and beams, 27 mixed ones (`MIXED`) whose other parts stay the game's.
- `tools/hd/fit.py`: 15 pieces of furniture. The game's surface stays; doors, frames, straps, nails, handles and books stand on it where the picture shows them.
- `tools/hd/soft.py`: rounds what the builders keep, as `g2render/shape.cpp` does for models that are not replaced.
- `tools/hd/pack.py`: checks `fences` and `fittings`, run on every build; a model that fails keeps the game's own.
- `src/focus_guard.cpp`: Gothic starts although a window of another program is frozen (it broadcast a message and waited for all windows).
- `src/world_frame.cpp`: a shared fence lost with an earlier g2render is made anew. This explains a rare failure of the test program, which starts several.
  It does not bring the picture back in the game: g2render is started once and opens the fence once.

## Rulings
- Boards are cut only where the painted seams run the length of a piece; painted iron bands and carvings (`IRON`) keep a piece whole - cost: the common town table changes little.
- Beams stay whole and get drying cracks - cost: hardly visible from afar.
- Twisted walkways stay the game's, as ours would lie up to 28 cm off the surface one stands on - cost: mine bridges only get new posts.
- On what looks up nothing is higher than .5 cm (nails .65), as things stand on it.
- A whole library in one model (DT_BOOKSHELF_V1) gets simpler books from the start and none past its second distance.
- OW_PLANKHUTII may have twice the triangles: it is a whole yard.
- Broadcasts wait at most 200 ms for a window that is not yet known to be frozen - cost: a slower start with many busy programs.

## Checked
- `pack.py --selftest`, `--check`, `soft.py` self-test; damaged furniture (turned, picture moved, floating, surface changed) and fences are all noticed.
- Full test suite after the C++ changes; the rare failure of `test_world_frame_composites_and_drops` is explained (lost fence) and recovers.
- In the game: cupboards, bookshelves, tables, shelves, beams, the hut by the ship, a start with a frozen window present.

## Review, 0 critical, 3 important, 4 minor
- Fixed: rounding the body of the two rich cupboards buried 52 and 82 % of their doors and straps; a piece that carries something is no longer rounded.
- Fixed: `fittings` could not see that; it now looks outwards from the parts and complains when more than 10 % lie under the surface.
- Corrected: the note on the lost fence claimed more than it does (above). Since phase 4E9 the game does start a new g2render itself.
- Fixed: a log line every frame once the game's own device is gone (not tested: a device cannot be taken away in the test program without ending it).
- Fixed: `fences` took models that were inside out or lacked a side; it now wants every side there and facing the way it did, and at most twice the
  original's open edges. Damage made on purpose to all models but OW_PLANKHUTII: top, bottom, +x and +z missing are all noticed, inside out on all but
  DT_CRATE_V1 and V2: open crates whose walls have an inner and an outer face close together, so each stands in for the other.
- Left: the retry in `test_world_frame_composites_and_drops` makes new targets by itself; `test_lost_fence_is_made_anew` tests the change.

## Not seen in the game
Weapon racks, broken tables, mine scaffolds, Jharkendar and Valley models, versions changing while walking.

## Left of the wood
Windows with curtains, broken crate, sign, cannon, carts, orc furniture, burnt huts, mine bridges' walkways, gates, ship parts, long war tables' tops.
