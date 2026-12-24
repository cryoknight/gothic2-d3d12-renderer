# Phase 4E, group 4 acceptance (High-Detail Models: runes, scrolls, books)

GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium. Unattended sessions, save 2 (Khorinis), inventory pages off and on, and as the game draws them.

## The pack
147 models (`tools/hd/item.py`) from three shapes, found by shape and not by a list: 75 runes (a worn stone, its sign cut in), 66 scrolls
and letters (rolled ends, a sheet with two sides), 6 books (covers, set-in pages, round ribbed back). They use the game's own pictures.
Triangles close up: 16,512, 4,424 and 7,538 (20, 12 and 20 before).

## The renderer
- Detailed models are now also used in the inventory and for what is carried (test_hd_item_in_the_inventory, test_hd_carried_item). There they
  switch at once: nothing is dithered in an inventory picture.
- Older fault, fixed: inventory pictures showed both sides of a flat item, so a letter's back pushed through its front. The far side is now
  hidden as the game does, except for things with holes (test_hd_preview_hides_back_faces). Letters show their blank side: so they do in the game.

## Rulings
- Weapons, armour, jewellery, potions, food, tools and herbs keep the rounded shapes of 4D: compared close up, new shapes would add little, and could blunt blades.
- The farthest version of a scroll (over 15 m) may shift its picture by up to 4 % of the texture.

## Self-test (`python tools/hd/pack.py --selftest`)
Size, triangle limit, closed bodies, facing, which side lies on top, and the right place of the picture on every readable side. Turned triangles,
wrong size, a shifted or mirrored picture and missing parts are noticed on all three shapes; a rune 2 mm smaller is not.

## Not checked
- A scroll, rune or book lying in the world, or a rune in the hand while casting: no save shows one closely.
- With detail off, a flat sheet lying in the world still shows both sides (objects in the level hide none).
- test_g2hook "path test line" failed once in a full run, then passed in the next runs and 8 repeats; cause unknown.
