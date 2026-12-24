# 4E group 8: wood, first part (2026-12-24)

What was asked: every model gets a detailed version, built from real parts; the fences more worn; realistic by my own judgement.

## What is in it
- `tools/hd/board.py`: 7 worn fences and railings, 74 models of boards and beams, 27 mixed ones (`MIXED`) whose other parts stay the game's.
- `tools/hd/fit.py`: 15 pieces of furniture. The game's surface stays; doors, frames, straps, nails, handles and books stand on it where the picture shows them.
- `tools/hd/soft.py`: rounds what the builders keep, as `g2render/shape.cpp` does for models that are not replaced.
- `tools/hd/pack.py`: checks `fences` and `fittings`, run on every build; a model that fails keeps the game's own.
- `src/focus_guard.cpp`: Gothic starts although a window of another program is frozen (it broadcast a message and waited for all windows).
- `src/world_frame.cpp`: a shared fence that is lost late is made anew on the next frame (before: the game's drawing until the resolution changed).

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

## Not seen in the game
Weapon racks, broken tables, mine scaffolds, Jharkendar and Valley models, versions changing while walking.

## Left of the wood
Windows with curtains, broken crate, sign, cannon, carts, orc furniture, burnt huts, mine bridges' walkways, gates, ship parts, long war tables' tops.
