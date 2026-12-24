# Phase 4E group 10: the remaining plants

- New shapes (`tools/hd/plants.py`): ivy (2), wheat, stiff tufts (2); by the bush builder: three more bushes and the big brown tree.
- Real crowns instead of flat sheets for 23 trees and bushes (`CROWNS` in `pack.py`): the pines of Jharkendar's valley, two jungle trees, the canyon's, the Old World's.
- The other plants, mushrooms, cacti, herbs, palms and dead trees keep the game's picture and pieces, curved instead of bent (`plants.curved`).
- Checks: `grown` (something where the original has something, nothing far from it, the same size at every distance), the bush check for the rest; pack self-test and full suite passed.
- Looked at: all of them beside their originals in rendered sheets; in the game wheat, beach tufts, reeds, a maple bush, the brown tree, ivy in deep shade.
- Cost at those places: about 1 ms per frame at most. Meshes 388 MB, pack 3.2 GB.
- Not seen in the game: ivy in daylight, Jharkendar, the Valley of Mines, plants in the wind, the versions changing while walking.
- Left as they are: the dry bushes OW_NATURE_BUSH_01 and OW_LOB_BUSH_V5, flat leaf carpets, water grass, rice, big hanging plants of Jharkendar.

## After the review
- g2render had refused the wheat's picture (384 wide: its smaller levels do not halve evenly), so the wheat first looked at was the game's. The picture is a power of two now, a wrong size stops that file from being written, and the wheat is built from stems, ears, awns and leaves; seen in the field, no texture refused.
- Triangles that share an edge now bend it as one curve (`leafy.rounded`): trunks, cacti and pots had gaps of up to 45 cm. This also closes the older trees.
- A damaged tree file, and leaf pictures without anything solid, cost only the models concerned; the second used to hang the build.
- `grown` now compares size between versions, surface, gaps, sides, light and picture place, is tested with deliberate faults and runs at every build. For tufts, wheat and ivy it does not notice missing triangles or everything 10 % smaller.
- A leaf's brighter side is chosen for the whole leaf; light no longer flips inside a triangle; ivy keeps its size with distance better; the inside of the dark bushes is darker.
- Graphics card in the wheat field: 10.2-10.5 ms per frame with and without the detail.
