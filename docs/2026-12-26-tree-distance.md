# Trees and land seen from far away

Asked for on 2026-12-26: large trees stay solid farther out, as a slider up to 500 m, and a scroll bar for the F10 menu.

## What the game does
Trees that are objects of their own fade out at about 75 m, and beyond that they are not drawn. In open country the haze is complete
at about 85 m (less in misty places: 35 to 60 m) and the game's far plane lies just behind it, at about 90 m.
So trees drawn farther away alone changed nothing: they stood inside the haze. That showed only in views chosen for it
(build/4e/vista.py finds the places with the most far trees in clear sight).

## What `[Vegetation] Distance` does (75 to 500 m, default 300; off in Vanilla)
- **Trees** (`src/ray_vobs.cpp`): the ones the game leaves out are added, lit as the game lights its objects: ambient 0.3 x static light x
  day colour, plus the directional light 0.885 x (static light / 255)^2 x day colour. The game's own fading trees are made solid.
  Over the last 15 % of the distance a tree dissolves pixel by pixel instead of turning see-through.
- **Haze and far plane** (`WorldFrameSeeFar`): the haze's end moves back by distance / 85 m, its start by the square root of that, so what is
  near keeps its haze; a misty place stays mistier than others. The far plane moves by the same share, at most to 1 km. Not under water.
- **Depth**: the game still has its own far plane. The picture's depth is converted when it is laid into the game's scene
  (both are a + b / z, so the conversion is linear); what lies beyond the game's far plane is just in front of its end.
- At 75 m everything is as before.

## Menu
18 rows a page. The bar at the right can be dragged, a click beside its thumb brings it there, and Page Up / Page Down and the wheel work too
(over a value the wheel still changes that value).

## Cost (RTX 4060 Ti, RTX mode, very high rays, DLSS Quality; hill at 48544,6533,234, midday)
Graphics card 10.3 ms at 75 m, 11.4 at 300 m, 11.9 at 500 m. Recording 1.4 / 1.6 / 1.85 ms.

## Seen
Khorinis: two open views at 75, 150, 300 and 500 m, night, dawn, midday, Enhanced mode, a forest path. Valley of Mines: before the haze moved.
Not seen: walking, Jharkendar and Irdorath, the new haze in the Valley of Mines, heavy rain.

## Known limits
- Objects other than trees (carts, fences, creatures) still end where the game ends them; the haze no longer hides that.
- From places no player reaches, holes and stretched pictures at the back of the land can be seen.
