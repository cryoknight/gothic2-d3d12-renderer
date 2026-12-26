# Rock with ledges and grain

Stage 4 of "closer to example.png, in Gothic's own tone" (user, 2026-12-25; go-ahead 2026-12-26). Part of High-Detail Models.

## Today
Khorinis has about 4.6 million m2 of natural rock (pictures NATURE_STEIN, CAVEWALL, SURFACE_MOUNTAIN, DARKWOOD_FELS) in triangles with
edges of 5 to 80 m. The pictures are stretched over them, so a cliff is a smooth slope with a photo on it.

## Approaches
1. **One height function of the place in the world (chosen).** Layers (ledges) that follow slightly tilted, wavy beds, and cracks across them.
   The pixel shader takes light direction and dark cracks from it; near the camera the triangles are also divided and pushed in by it.
   No seams between triangles or pictures, no memory, works in every level.
2. New rock models placed on the cliffs. Best outline, but they would stand where the player walks or shoots, and thousands are needed.
3. Height maps made from the pictures. The pictures are stretched and turned differently per triangle: ledges would not meet.

## Rules
- Natural rock only (`IsRock`, by the picture's name; must also be `IsNaturalGround`). Earth, grass, sand, paths and walls stay as they are.
- Full on cliffs, 40 % where one can walk (it is only light and shade: feet, arrows and items meet the game's own surface).
- Shape goes inwards only and within the limit the rays already allow for (12 cm, `kLandSunk`); everything larger is light and shade.
- Gothic's colours stay: the function darkens cracks and turns the light, it adds no colour of its own.
- Fades out with distance before its details get smaller than two pixels: no shimmer.
- At most 0.5 ms more at 1080p.

## Tests
Names of rock and of what is not rock; other ground and rock 400 m away as before; a cliff gets shade that a flat colour did not have; a stretched
picture gets grain, and it changes slowly while the enlarged picture comes in; off with High-Detail Models off.

## As built
- **Ledges** (`Rock`, `rock.hlsli`): beds of 130 and 37 cm, tilted and wavering, bulging out and cut back underneath; as light direction and a little
  shade. Weaker where one can walk.
- **Grain** (`RockGrain`): where the game stretches a picture so far that one of its points covers more than about 1 cm, the same picture is laid on
  again at its true size (2.6 m) from three sides, only its light and dark. This does more than the ledges: near cliffs were a blur.
- **Cracks: tried twice and dropped.** Lines where a noise crosses its middle looked like scribbles; borders between irregular blocks looked like a web
  drawn on the rock and cost 4 ms. The picture's own cracks, at their true size, do it better.
- **No change of shape:** the rays allow 12 cm inwards, which hardly shows on a cliff; outwards would hide feet, items and arrows.
- Material mark `rock` (`IsRock`, packet version 31); comes and goes with High-Detail Models within a second.
- **Cost** (RTX 4060 Ti, rays very high, DLSS Quality, facing a cliff): solid things 1.36 and 1.63 ms without, 1.55 and 1.71 ms with.
- **Seen in the game** (also mist and forest floor): three cliffs and a slope of Khorinis, the pass in the Valley of Mines, one jungle place in Jharkendar by day and night. Not seen: Irdorath.

## Review
Fixed: the grain went at once when the enlarged picture of a rock came in (up to a 4 times finer one), and changed with the angle one looks from where
a picture is stretched one way only; without ray tracing, rock was darker beyond the ledges, with a line where they end (test: 58 instead of 77 of 255);
the lower edge of a ledge was a hard step at any distance; smaller points (missing pictures, normals of length 0, sharpness with an upscaler).
