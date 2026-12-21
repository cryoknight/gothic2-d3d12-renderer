# Phase 1E probe findings (session 2026-12-21)

Source: `docs/logs/phase1e-probe-session.log` (gitignored, kept locally), `[Debug] Probe1E=1`.

## (a) Identity draws (wind vobs)
- 8 visuals seen, all trees/grass: NW_NATURE_GRASSGROUP_01, TANNE_75P/100P, HOHETANNE_VERYHIGH_59P, SMALLTREE_79P/103P, BIGTREE_356P, OW_LOB_TREE_V11. fvf 112.
- Vertices are in camera space, not world space: the first vertex's distance from the origin
  matches the vob's distance from the camera (BIGTREE ~15 km away: |v| = 15.5 km; LOB_TREE: 7 km).
- Vertex counts were not compared with the ProgMesh. Not needed: g2render draws the vob's
  own ProgMesh with the vob trafo and adds its own wind, so the deformed CPU vertices are never used.

## (b) Wind values
- windAniMode 1 and 2 both seen. Strength 0.001 on most trees and grass, 0.01 on a grass group, 0.5 on BIGTREE_356P.
- The engine's sway in cm was not measured (one vertex per visual only).

## (c) Heads
- zCMorphMesh +0x38 is a zCProgMeshProto whose posList holds the CURRENT (morphed) positions:
  152-187 positions per head. They changed in 35 and 51 of 119 renders while talking, 0 of 119 when idle.
- +0x34 is not a ProgMesh (0 positions, RTTI unreadable).

## (d) Face texture
- The probe's material read returned null for every head, so the material offset used was wrong.
- The head is drawn by the game with its own surface each frame ("kept model draw HUMANS.MDS ... world-identity 1",
  4-5 draws per human: 16, 32, 94-188, 305-450 verts).

## (e) Previews
- Inventory/chest/trade cells: viewport 70x70 at 1080p in a grid with a 70 px pitch; the selected item: 163x163.
- Projection: proj[0] 2.414 (45 deg), near-plane term -10.02. Up to 41 previews in one frame (trader).
- 29 ordinary world vobs (trees, crates, windows, herbs) were also drawn outside the world BSP pass, full-screen viewport;
  these are not previews.

## (f) Other draws the game still makes
- No identity draws other than wind vobs.
- Rigid models (mobs) are kept by the game: STOVE, LAB_PSI, BEDHIGH, BOOK_CUPBOARD, THRONE, FIREPLACE, DOOR,
  CHESTBIG/SMALL, BSSHARP/BSFIRE/BSCOOL/BSANVIL, BAUMSAEGE, RMAKER, HERB, CAULDRON, BENCH, CHAIR, TOUCHPLATE,
  SMOKE_WATERPIPE, BOOK_BLUE. Also SHEEP.MDS/SHEEP_BODY parts and human heads (d).
