# Forest floor

Setting: `[Floor] Plants` (0 to 2, default 1; F10 "Forest Floor"), Enhanced and RTX. Fallen leaves, ferns, sprouts, tall grass and twigs, and
fireflies on dry nights.

## Rules
- Ground: what carries grass (`clutter` 1) and the dark forest soil (2, `IsForestGround`), which had nothing on it before. Paths, rock and houses stay bare.
- Leaves, ferns, sprouts, twigs and fireflies need crowns of the level's trees above them, or forest soil; tall grass also stands in the open.
- In groups with free ground between (`Share`). The first version stood everywhere and read as a flat green carpet that hid the leaves.
- Thins out and shrinks to nothing with distance; a plant always stands in the same place. Not in the ray scene: the plants cast no ray-traced shadow.
- Shapes are made by the program (`FloorMeshOf`): no files, nothing from the game.

## Found on the way
- Things that dissolve into each other (trees changing their version, leaves close to the camera) showed as a grid of dots when DLSS or FSR enlarges the
  picture. The pattern now moves every frame and the upscaler makes a smooth veil of it: dots 48 -> 13 of 255 with DLSS, 53 -> 11 with FSR.
  Without an upscaler it stands still as before.

## Review
- Fixed: all fireflies jumped every 4096 s when their clock started again (test failed first); plants were gathered twice per 8 m walked (also the grass).
- Checked and no fault: whether the moving pattern makes ray-traced light noisy (test with rays: flicker 14 of 255 with DLSS, 21 without rays).

## Measured (RTX 4060 Ti, rays very high, DLSS Quality, 1080p)
Maple wood with ferns, standing still, windows of 600 frames, off, on, off, the same view each time: 14.09 to 14.17 ms in all three, solid things 1.75 to
1.79 ms off and 1.78 to 1.81 ms on. So under 0.1 ms there; a wood of dark soil, with many more leaves, was not measured cleanly (a creature moved the hero).

## Seen in the game
Four woods of Khorinis by day, two at night. Not seen: walking through them, Jharkendar (its trees are objects, so little grows under them), the Valley
of Mines.
