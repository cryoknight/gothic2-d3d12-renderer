# Graphics modes and high-detail models: design

Status: approved by the user 2026-12-23. Follows the finished takeover plan (`2026-12-16-full-takeover-design.md`, section 11).

## Why

The player wants Gothic II to look clearly more realistic without losing its tone, and to switch between looks: the
original, an enhanced one and a ray-traced one.

## Goals

- A graphics-mode choice: Vanilla, Enhanced, RTX.
- A High-Detail Models switch that works in Enhanced and RTX (user, 2026-12-23).
- More detail on everything: landscape, trees, plants, buildings, items, animals, characters.
- The sample fir's style (user, 2026-12-23: "that looks great"), its colour matched to its neighbours.

## Not goals

- No change to collision, levels, saves, animations or game rules. The game never sees the detailed models.
- No lower detail than today for players who leave the switch off.
- No redesign: a thing keeps its size, outline, main colours and purpose.

## What would make it a failure

- Old and new styles clashing side by side, or things popping as you walk.
- g2render missing its 20 ms deadline because of detail (the sample did at first).
- Files made from the game's art, or other people's libraries, in the public repo.

## Graphics modes

One new row at the top of the settings screen, changed while playing.

| | Vanilla | Enhanced | RTX |
|---|---|---|---|
| Who draws the 3D picture | the game (through our D3D12 layer) | g2render | g2render |
| Light | the game's | baked light plus the game's lamps | ray-traced |
| Water, sky, grass, wind, glow, tonemapping | original | as set | as set |
| Ray Tracing Quality | grey | grey | as set |
| High-Detail Models | grey | as set | as set |
| DLSS / FSR, frame generation | grey | as set | as set |
| VSync | as set | as set | as set |

- Choosing a mode never loses the other mode's settings; grey rows keep their values and say why they are grey.
- The row replaces today's Ray-Traced Light row. Default: RTX if the card can, otherwise Enhanced. An existing
  `[RayTracing] Enable=0` becomes Enhanced.
- Camera steadiness and diagonal running are not graphics: they stay in every mode.
- (Until 2026-12-27; since then the settings apply in RTX too, and only those that cannot work with another are grey.)
- My call: water, sky, grass and wind stay modern in RTX at their defaults. Turning them off with the other Enhanced
  settings would put the old water and sky under ray-traced light.

## High-detail models

### Approaches considered

- A: improve everything automatically. Covers all, but shapes stay simple.
- B: replace everything by new models. Most realistic, but far too many to do well, and half done it clashes.
- **C (chosen by the user): A for everything, then new models where they count most.**

### The parts

1. **Names.** ddraw.dll sends each mesh's and texture's name with it. Replacements are found by name, never by counts.
2. **Pack folder.** `system\gothic_d3d12_hd\` holds the results: one file per mesh or texture. A missing or broken file
   means the original is used for that one thing. Loading happens in the background; until a file is there the original
   is drawn, and the change fades over a moment.
3. **Builder.** `tools\hd\build.bat` makes the pack on the player's PC from the player's own game files. It can be
   stopped and continued, and redoes only what changed. It never writes into the game's archives.
4. **Rays meet the original mesh**, the eye sees the detailed one. The sample showed that anything else is too slow.
   Smoothed shapes that differ by more than a few centimetres get a simple stand-in of their own.
5. **Distance versions.** Each new model has three or more: full, about a quarter, and one near the original's size. They
   dissolve into each other; no switch may be visible.
6. **Budget.** At 1080p on the RTX 4060 Ti, at most 2 ms more than without the switch in the forest and the harbour, and
   at most 4 GB more video memory. Past the memory budget the farthest things keep their original textures.

### Automatic improvement (everything)

- **Textures:** enlarged with an AI upscaler: up to 256 pixels four times, 512 and 1024 twice, larger ones not. Edges that
  must tile keep tiling; holes keep their share. Menu art and fonts stay as they are. About 3 GB.
- **Relief:** a second picture per texture with its bumps and roughness, derived from the enlarged one. Sun, lamps and
  rays all react to it. About 3 GB more.
- **Shapes:** round things are rounded by subdividing them, sharp edges stay sharp, decided by the angle between faces
  with a list of exceptions by name. Also characters and animals: weights are carried over to the new points, and heads
  keep their talking faces. The level mesh gets relief, not new shapes: characters would sink into or float over it.

### New models (in this order, one group at a time)

1. Firs, then broad-leaved trees, bushes, ferns and grass
2. Rocks, stumps, roots
3. Weapons the player sees most, then other items
4. Furniture, barrels, crates, lamps
5. Common creatures, then the player's armours. Only if a sample convinces the user; otherwise they keep the automatic
   improvement.

They are made by scripts in Blender, which is already installed. Scripts and purely generated pictures are our own work
and may go into the repo.

**Trees merged into the landscape.** 1,158 trees in Khorinis are part of the level mesh. Each is compared with the known
tree models, turned and scaled; where one fits, the detailed model stands in its place. Where none fits, the tree keeps the
automatic improvement. If fewer than 80 % fit, I report that before going on.
Measured 2026-12-23: 88 % of the fir needles and 53 % of the broad leaves can be matched. The user decided: a fir without a
match gets a detailed fir of the same height and width on the same spot.

## Stages

Each stage is planned, built, tested, looked at in the game, reviewed, merged and pushed on its own.

| Stage | Result |
|---|---|
| 4A | Graphics modes |
| 4B | Names, pack folder, loader, switch, distance versions; the firs, also those in the landscape |
| 4C | All textures enlarged, with relief |
| 4D | All shapes rounded |
| 4E | The other new models, group by group, each starting with a sample picture for the user |

## Tests

- Automatic: every mode's effective values; grey rows; missing, broken and outdated pack files; a level change while
  loading; matching of turned and scaled trees; weights of subdivided skins; coverage of holes in every texture level.
- In the game: the same spots before and after, by day and night, near and far; a walk towards a forest looking for
  popping; graphics card time and video memory in the forest, the harbour and Jharkendar.

## Needs the user's yes

- **Downloads for 4C** (not needed before): Real-ESRGAN (upscaler, ncnn/Vulkan build) and Microsoft's texconv (texture
  compression). Both are run from their own folder, without an installer, and are not put into the repo.
- **Disk:** about 7 GB for the pack and as much again while building. C: has about 87 GB free.

## Left to the builder

File formats, the exact number of triangles and distance versions within the budget, how the background loading is
scheduled, and the thresholds for sharp edges.
