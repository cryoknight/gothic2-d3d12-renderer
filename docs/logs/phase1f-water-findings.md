# Phase 1F water probe findings (session 2026-12-16, Khorinis world, night)

Blended materials the world leaves to the game, from `[Debug] WaterProbe=1` (709165 world polygons, 30519 skipped):

| Material | Texture | matGroup | alpha | flags | wave mode / amp / grid | flow | polys | Y range |
|---|---|---|---|---|---|---|---|---|
| NW_WATER_LAKE01__OCEAN_CLOSE_01 | NW_WATER_LAKE01_A0.TGA | 5 | 2 | 0x149 | 1 / 30 / 500 | 0,0 | 19744 | -702 (flat sea) |
| NW_MISC_SWAMPWATER_SEA_01 | NW_MISC_SWAMPWATER_01.TGA | 5 | 2 | 0x141 | 0 | 0,0 | 4128 | 3142..6475 (many lakes/ponds) |
| NW_MISC_SWAMPWATER_01_SEA_01 | NW_MISC_SWAMPWATER_01.TGA | 5 | 2 | 0x149 | 0 | 0,0 | 1974 | 1397..2817 |
| NW_MISC_SWAMPWATER_PUDDLE_01 | NW_MISC_SWAMPWATER_01.TGA | 5 | 2 | 0x149 | 0 | 0,0 | 84 | -965..2232 |
| OWODWFALL_A0 (waterfall) | OWODWFALL_A0.TGA | 0 | 2 | 0x11D | 0 | 0,-0.0003 | 508 | vertical |
| OWODWFALL_HITSURFACE_A0 | same family | 0 | 2 | 0x119 | 0 | 0,0 | 407 | foam at falls |
| GHOSTOCCLUDER | - | 0 | 1 | - | - | - | 2544 | (already skipped by name) |
| P:* portals | - | 0 | 2 | - | - | - | few each | never drawn |

- Water is exactly matGroup 5 (zCMaterial WATER); every such material is blended (alpha 2).
- No water material has a texture flow: the sea's motion is the engine's vertex wave mode 1 (30 cm, 500 cm grid). There is no river material in this world; `kind` river stays unused until a world has one.
- Snapshots 20261216-131209-911 / 131213-313 / 131217-631 (night, sea, swimming, at the surface): dark blue sea, the hero's light shows as a bright wake on the water.

- Correction (user, 2026-12-16): Khorinis has small rivers. They use the same water materials (no texture flow), so river bodies must be found by shape and slope, not by material.
