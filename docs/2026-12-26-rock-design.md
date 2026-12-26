# Rock with cracks and ledges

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
- Full on cliffs, none where one can walk (by the ground's slope): feet, arrows and items meet the game's own surface.
- Shape goes inwards only and within the limit the rays already allow for (12 cm, `kLandSunk`); everything larger is light and shade.
- Gothic's colours stay: the function darkens cracks and turns the light, it adds no colour of its own.
- Fades out with distance before its details get smaller than two pixels: no shimmer.
- At most 0.5 ms more at 1080p.

## Tests
Names of rock and of what is not rock; ground one can walk on is pixel for pixel as before; a cliff gets shade that a flat colour did not
have; the divided surface stays closed; off with High-Detail Models off and in Vanilla.
