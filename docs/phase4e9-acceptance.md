# 4E group 9: curtains, grass, roots, worn edges; g2render started again (2026-12-24)

What was asked: g2render recovers by itself; the models spoiled by rounding are improved in another way; every model gets a detailed version.

## What is in it
- `src/render_link.cpp`: a g2render that ends, loses its device or stops answering is replaced; the game draws until the new one has the level.
- `tools/hd/bevel.py`: worn, rounded edges that leave the sides in place, for furniture that carries doors, straps or books.
- `tools/hd/cloth.py`, `grass.py`, `roots.py`, `broken.py`: curtains, tufts of grass, roots with the small dead tree, the smashed crate.
- `tools/hd/worn.py`: what is modelled well enough already but has razor edges: each piece gets worn edges or stays; round ones are bent as g2render does.
- `g2render/world.cpp`: the game gets the water's depth, so what it draws itself under the sea no longer shows on top of it.
- `src/model_probe.cpp`: fish, rays, flags and water plants that move by morphing are g2render's now.
- `g2render/world.cpp`: effects fade out at the water's surface as at a wall; the light shafts under water ended in steps there.

## Checked
- Tests written first: `test_the_game_gets_the_waters_depth`, `test_free_morph_object_recorded_as_a_model`, `test_haze_fades_into_the_waters_surface`.
- In the game: g2render ended twice in the town, its picture came back after about 4 s; the sea by the harbour from above and from below.
- `test_g2render` in full after the water changes. `pack.py --selftest`: the troll tooth, a shrunk sign, a moved picture, a sign inside out and invalid numbers are all noticed.
- All 201 worn models looked at beside their originals in rendered sheets; in the game: the hotel's sign, the ship's cannons, detail off and on.

## Not seen in the game
A fish close up, flags and water plants of the Valley, most of the worn models, the armour on the ground, Jharkendar's doors and plates, grass in the wind, versions changing while walking.

## Left
Spike traps, ship hulls, sacks, twisted mine walkways, crystals, hidden doors; then metal and stone in detail, the remaining plants, food and other items, characters and creatures.

## Review, 0 critical, 2 important, 7 minor
- Fixed: a picture stored in another way (a mod's) stopped the whole model build; now only the models that use it stay as they are.
- Fixed: a new g2render got the usual 20 s also for its first frame; a slow PC could have had it replaced again and again. It gets 120 s until it has drawn the level once.
- Fixed: an old process that does not end at once no longer counts as running; one that hangs before it reports is replaced too; the reason and the first log are kept.
- Fixed: `rooted` did not notice roots turned inside out. New tests: a restart that fails, the longer first patience.
- Left: `fittings` compares the bevelled body mostly with what made it (measured by the reviewer: at most .05 m more open edge, 1 % turned area); a worn model 4 % smaller
  can pass; the hook on free morph objects itself is only tried in the game; `test_lost_device_is_noticed` does not follow the process to its end.
- After the fixes: full suite, pack self-test, g2render ended twice in the game (back after 3.5 and 3.8 s).
