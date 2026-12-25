# Real hair and beards (group 15)

Design: `2026-12-24-hair-design.md`. 23 head shapes with 18,000 to 24,000 strands each, maps for all 163 face pictures.

- Seen in the game, with and without: Thekla, Lee, Torlof, Lares, Vanja, Milten, Valentino, the hero from behind. The angular outlines are gone;
  Torlof's cropped head first grew long hair, hence the test for speckles. Bald, tattooed and scarfed heads were only seen in renders.
- Cost: 0.06 ms of the graphics card for one head close by (9.15 against 9.09 ms), 9 MB of its memory. No crowd was measured.
- Planted damages: ten in the strands of two heads, five in the maps; each is noticed (`pack.py --selftest`).
- Renderer tests: the file, cut off anywhere and with wrong corners, shares and numbers; hair follows a moving face, a bald man's picture on
  the same head has none, nor has one without a map.
- `zoom` in test scripts enlarges g2render's picture round the head of the last one met; never active in a normal start.
- Not seen: hair during a conversation or a fight, under water, in Jharkendar and the Valley of Mines.
