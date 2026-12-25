# Real hair and beards (group 15)

Design: `2026-12-24-hair-design.md`. 16 head shapes with 18,000 to 24,000 strands each, maps for all 163 face pictures.

- Seen in the game, with and without: Thekla, Lee, Torlof, Lares, Vanja, Milten, Valentino, the hero from behind. The angular outlines are gone;
  Torlof's cropped head first grew long hair, hence the test for speckles. Bald, tattooed and scarfed heads were only seen in renders.
- Cost: 0.06 ms of the graphics card for one head close by (9.15 against 9.09 ms), 9 MB of its memory for that head and up to about 30 MB for all heads and maps. No crowd was measured.
- Planted damages: ten in the strands of two heads, five in the maps; each is noticed (`pack.py --selftest`).
- Renderer tests: the file, cut off anywhere and with wrong corners, shares and numbers; hair follows a moving face, a bald man's picture on
  the same head has none, nor has one without a map.
- `zoom` in test scripts enlarges g2render's picture round the head of the last one met; never active in a normal start.
- Not seen: hair during a conversation or a fight, under water, in Jharkendar and the Valley of Mines.

## Review (a fresh reviewer, 2026-12-25)
- Fixed: hair went through helmets. Whoever wears 10 or more points of a body more than 12 cm up on the head's bone has none; collars reach 6.5 cm, helmets at least 25. test_hd_hair_grows_where_the_face_has_it, RED then GREEN.
- Fixed: beards on bare dark skin, hair on the bald crown of face 12, none on 50, 108 and 147, holes and ornaments on the women: 32 faces are drawn by hand (hair.DRAWN), necks cut (LOW, NECK). All 163 maps were looked at. The pack's check knows a beard outside the drawn one, a grown crown and holes, each with a planted damage.
- Fixed: hair begins to grow only when the maps are there, and they are asked for with the first person; a second maps file replaces the first; at most 512 faces are written; the seven musicians' heads, which have pictures of their own, are left out.
- Left: a mod's woman outside the numbers 137-158 may get a beard. A picture changed later keeps its old map until the pack is built again. A changed head with the same number of points is accepted. Strands of the thief's head can end at eye height at the side.
- Ruling: a helmet takes the beard too. Beards would go through the cheek plates. Cost: a bearded pirate in a hat keeps a painted beard.
- Not seen in the game: conversations, fights, water, Jharkendar, the Valley of Mines, a crowd.
