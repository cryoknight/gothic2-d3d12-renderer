# The landscape, rounded

The user (2026-12-24): "are you also able to tesselate the landscape while rendering in realtime, to add more polys and round it out more,
so there won't be harsh edges in the terrain?" Part of High-Detail Models; in Enhanced and RTX, not in Vanilla.

## As built
- **What:** natural ground only, told by the picture's name (`IsNaturalGround`: earth, grass, sand, rock, caves). Towns, walls, stairs,
  the monastery, trees and water stay as they are. An edge is bent only where exactly two natural triangles meet at less than a right angle.
  The game's levels hold about half of the ground triangles twice in one place; those count once.
- **How far** (`land.h`): 4 cm near the camera where one can walk, up to 20 cm from 45 m on, 35 cm on cliffs, inwards never more than 12 cm.
  The player, creatures, objects and rays keep meeting the game's own ground. Beyond 150 m nothing is bent; it fades from 110 m on.
- **How** (`land.cpp`, `land.hlsl`): each edge is a curve with two control points, the same for both triangles; the graphics card divides
  the triangles as finely as half a pixel asks for. The ground's direction at a corner is that of the triangles around it.
- **Cost:** the first version sent all 233,000 triangles through it: 4 ms. In cells of 30 m, only those in view and within 150 m: under
  0.3 ms at eight places at 1080p with ray tracing on medium. 23 MB; found in 0.5 s on another thread after the level is loaded, faded in.
- **Found on the way:** the limit inwards went by the game's own normals, which differ between triangles at an edge: a white crack in a
  mountain. Now by the surface's side. Test: `test_ground_is_rounded_and_stays_closed`.

## Known limits
- Near the player a ridge one can walk on stays nearly as sharp as it was: feet would sink in.
- Not looked at: the Valley of Mines, Jharkendar, caves, blood marks and other flat pictures on rounded ground, walking towards a hill.
