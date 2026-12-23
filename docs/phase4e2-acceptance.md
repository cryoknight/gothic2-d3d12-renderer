# Phase 4E, group 2 acceptance (High-Detail Models: bushes, small trees, ferns)

GPU: RTX 4060 Ti, 1920x1080, RTX mode, ray tracing medium. Unattended sessions, same spots off and on, noon and evening.

## The pack
5 bushes, 2 small trees, 5 ferns, 6 textures (`tools/hd`: `greens.py` leaf pictures, `leafy.py` bushes and trees, `fern.py`). Four distance
versions each; bushes 5,000 to 27,000 triangles close up (the originals 56 to 360), ferns 900 to 5,400 (102 to 612).
`python tools/hd/pack.py --selftest`: outline of every version, triangle limits, file format, kind of foliage, missing game files.

## Cost
Path by the farm, 600-frame averages: 13.3 ms off, 14.0 ms with all high detail; video memory 1,066 and 1,626 MB.

## Found and fixed
| Finding | Fix | Check |
|---|---|---|
| Ferns blurred into a mat | fewer and coarser leaflets with room between them | by eye |
| Far bushes up to 1.4 m larger than near ones | every version is fitted into the original's outline | self-test |
| Bushes pale and flat | darker, and the inside has darker twigs | by eye |

## Rulings
- They are drawn in place of objects only. Bushes and ferns that are part of the level mesh keep their shape (with enlarged textures).
- Hanging and climbing plants, reed, water grass, single broad-leaved plants, and the plants of the Valley of Mines and Jharkendar stay as they
  are for now; none of the test savegames shows the last two outdoors.

## Not checked
Rain and storm; walking through the bushes with the camera inside them (leaves thin out there, tested for trees only).

## Review (independent, read-only): no critical, two important findings, fixed
- Leaves of low plants thinned out within 3.2 m of the camera, a hole at one's feet: now only within 0.8 m (test_hd_leaves_thin_out_before_the_camera).
- The self-test could not see a floating or cut-off plant: it compares the lowest point with the original's, and each version with the nearest one.
- Smaller, fixed too: normals and picture cells in the self-test; a missing picture leaves out only the plants that need it; pinched fronds; documents.
