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
Size, triangle limit, open rims (none on a rune, 2 on a scroll, 3 on a book), facing, which side lies on top, and the right place of the picture on every readable side. Turned triangles,
wrong size, a shifted or mirrored picture and missing parts are noticed on all three shapes; a rune up to 3 mm smaller on each side is not.

## Not checked
- A scroll, rune or book lying in the world, or a rune in the hand while casting: no save shows one closely.
- With detail off, a flat sheet lying in the world still shows both sides (objects in the level hide none).
- test_g2hook "path test line" failed once in a full run, then passed in the next runs and 8 repeats; cause unknown.

## Review (independent, whole branch)
No critical finding, no renderer bug. Fixed: the self-test did not look for holes and allowed books 1.4 cm too small (now open rims
and tighter sizes); the model of an item that is no longer recognised stayed in the pack; a rune in the hand changed shape at 2.5, 6 and
15 m (now only at 15 m); an untrue comment; the test of hidden far sides now says which side.
Not fixed: no test of the hidden side for rounded solid items (from the code it is right).

## Sharper pictures of items (inventory, chests, trading)
- Each item was drawn at its size on the screen with one sample per pixel, so edges were stepped. g2render now draws it 4 times as wide
  and high and averages that down (`post.hlsl`, `PSAverage`). Test: `test_hd_preview_has_smooth_edges` (0 shades before, 15 after).
- Pictures up to 384 pixels (192 before) are drawn by g2render; larger ones by the game. The selected item is 163 pixels at 1080p.
- Ruling: a 4096 atlas of 384-pixel cells and one 1536-pixel work picture for all items - cost if wrong: about 50 MB more video memory.
- In the game (three inventory pages, before and after): steps on the edges are gone, thin lines are cleaner; 9.17 instead of 9.04 ms.
- Reviewed on its own: nothing important. Added: a test with two items of their own sizes in different rows.
