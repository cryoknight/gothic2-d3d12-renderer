# High detail, group 12: bows and crossbows

The game's 20 bows and crossbows are "morph meshes": the string and the limbs move when one aims.

- **What:** limbs are smooth curves with a rounded section, the string is a twisted cord, small parts have worn edges (`tools/hd/bow.py`).
  Three versions; carried and lying bows use the first two and change 15 m away, all at once.
- **Bending:** every corner follows up to 8 of the game's own points (`HdBind`), so the detailed bow does whatever the game's does.
- **Lying bows and those in the inventory** were drawn dotted, by the game's own path. The game hands their corners over already in
  place, so for item pictures `MorphPlace` works the place out from the corners. In the world they go the way of flags and fish (`RecordFreeMorph`).
- **Small squares:** thin limbs broke up there. Up to 110 pixels high, the version for far away is drawn (`kPreviewSmall`).
- **Checked at every build** (`bow.faults`): weights, triangle count, rest shape, closed surface, bent shape within 2 cm of the game's, nothing
  torn apart; six made-up damages must all be noticed (tried on two bows in the self-test, on all 20 once).

## Found on the way
- **Things under the rounded ground:** a bow and a skeleton lying on a flat rock vanished, because the ground near the camera could rise 4 cm.
  Now 1 cm. `kLandWalked` has no test of its own.
- **Things in a fir's foot:** the detailed trunk was twice as wide at the ground as the game's and swallowed a crossbow leaning on it. Now its
  corners reach as far as the game's; between them (the original has three sides) it is still up to a hand's width thicker.

## Looked at in the game
On the back, in the hand, aimed, in the inventory, on the ground in four places, and a mercenary at Onar's farm, with detail off and on.
Graphics card there: 12.8 ms on average with everything on. Not looked at: shooting at someone, the change between versions while walking, fire and magic bows.

The hook that marks item pictures (`D_MorphRender`) and its use in `d3d7.cpp` have no test, only pictures.
`test_still_morph_mesh_*` were written together with the code and not seen failing first; `test_hd_bow_in_a_small_square` was.
