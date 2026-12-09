# Phase 1B world findings (Task 1)

Sessions: `phase1b-session1.log` (world dump), `phase1b-session2.log` (phase counts + drop-mode snapshots,
Khorinis harbour market, outdoors, camera still).

## World mesh (NEWWORLD.ZEN, Khorinis)

- 739,684 polygons (12 unreadable), 2,241,407 vertices, 1,399 materials.
- Vertex counts: 3 → 724,242; 4 → 11,879; up to 14 (kMaxPolyVerts 16 is enough).
- Bounds (-55912,-22966,-82036)..(99559,17599,88573): engine units (cm), same scale as the camera position.
- Layout confirmed (plausible positions, normals of unit length, uv in small ranges):
  zCPolygon vertices +0x00, material +0x18, lightmap +0x1C, features +0x2C, numVerts +0x30;
  zCVertFeature normal +0, lightStat +0xC, u +0x14, v +0x18; zCLightMap origin +0x24, up +0x30, right +0x3C, texture +0x48.

## Lighting storage

- 87,732 polygons carry a zCLightMap (interiors / caves); all others light from the per-vertex `lightStat`
  (ARGB, 270 distinct values, most common FF181818, FF4F4F4F, FF545454).

## Which stream draws are the static world (drop-mode snapshots)

Counts per 3000 frames (session 2):

| fvf | prim | phase | n | what (snapshot evidence) |
|---|---|---|---|---|
| 0x112 | tri list | bsp | 2,205,826 | vobs: characters, props, trees (mode 6 removes them, the world stays) |
| 0x142 | tri list | bsp | 1,159,330 | **static world** (mode 5 removes all terrain and buildings; vobs stay) |
| 0x144 | tri list | flush | 344,610 | sky clouds / layered effects (mode 1 removes only the cloud layer) |
| 0x112 | tri list | flush | 176,915 | blended vob parts deferred to the flush |
| 0x252 | tri list | flush | 100,043 | no visible change outdoors (mode 2) |
| 0x1C4 | fan | outside | 85,145 | 2D: HUD, menus, text |
| 0x242 | tri list | bsp | 40,521 | not isolated outdoors; two-texture world → lightmapped polygons (indoor) |
| 0x252 | tri list | bsp | 5,772 | small; unclassified |

Mode 4 (everything inside zCBspTree::Render dropped) leaves only the sky, blob shadows and flush effects:
both the world and the vobs are drawn inside the bsp phase, and the world draws are fvf 0x142 (lightmapped: 0x242).
The world is submitted with XYZ positions (not XYZRHW), so the engine transforms it with matrices.

## Blended world materials

- 324 materials with alphaFunc 2 (blend): water (`NW_WATER_LAKE01*`, `NW_MISC_SWAMPWATER*`, waterfalls `OWODWFALL*`)
  and portal polygons named `P:...` with no texture.
- Portals are invisible markers: never drawn by g2render.
- Water / waterfalls stay on the stream in Phase 1B.

## Rulings (also in the ledger)

1. Static-world stream draws = fvf 0x142 or 0x242 in the Bsp phase with alpha blending off. Task 5 drops exactly these
   when the engine frame is composited; blended ones (water) stay on the stream.
2. Vobs (0x112) stay on the stream.
3. g2render skips `P:` portal materials and blended materials; lightmapped polygons need Task 6 (until then they draw
   with vertex lightStat).
