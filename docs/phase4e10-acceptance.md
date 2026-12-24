# Phase 4E group 10: the remaining plants

- New shapes (`tools/hd/plants.py`): ivy (2), wheat, stiff tufts (2); by the bush builder: three more bushes and the big brown tree.
- Real crowns instead of flat sheets for 23 trees and bushes (`CROWNS` in `pack.py`): the pines of Jharkendar's valley, two jungle trees, the canyon's, the Old World's.
- The other plants, mushrooms, cacti, herbs, palms and dead trees keep the game's picture and pieces, curved instead of bent (`plants.curved`).
- Checks: `grown` (something where the original has something, nothing far from it, the same size at every distance), the bush check for the rest; pack self-test and full suite passed.
- Looked at: all of them beside their originals in rendered sheets; in the game wheat, beach tufts, reeds, a maple bush, the brown tree, ivy in deep shade.
- Cost at those places: about 1 ms per frame at most. Meshes 388 MB, pack 3.2 GB.
- Not seen in the game: ivy in daylight, Jharkendar, the Valley of Mines, plants in the wind, the versions changing while walking.
- Left as they are: the dry bushes OW_NATURE_BUSH_01 and OW_LOB_BUSH_V5, flat leaf carpets, water grass, rice, big hanging plants of Jharkendar.
