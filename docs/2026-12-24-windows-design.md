# Real windows: glass, curtains, shutters

Asked for by the user, 2026-12-24: all window glass see-through; painted curtains and wooden shutters lifted off the glass and made
real; they open by day and close at night, and the player can open and close each one.

## What the game has (Khorinis)
- 210 window models: 86 outside (stone or wooden frame), 124 inside with cloth curtains. They are stuck onto closed walls; 34 outside
  ones have an inside one within 1.5 m. Behind every one there is real space, behind 46 cm of wall (median; 90 %: 89 cm).
- Windows painted on the level's walls: NW_CITY_RICH_WINDOW_01 (glass and one shutter), NW_CITY_WINDOW_03 (two shutters). Behind many
  of them there is no room. NW_CITY_FACHWERKBASEMENT_WINDOW_01 is a hole with bars.

## Approaches
1. Discard the wall's pixels inside a box: simple, but light rays still meet the wall, and every wall pixel pays for it.
2. Fake rooms painted on the glass: no light comes in, and the room behind is a lie although there is a real one.
3. **Cut the walls' triangles when the level loads** (chosen): the picture and the light rays both see the opening, at no cost per pixel.

## Stages
1. **Openings.** ddraw.dll sends a table of the level's window models (kind, place). g2render cuts the wall's triangles there into a second
   set, used in Enhanced and RTX with High-Detail Models on, lines the opening with wall, and gives the other side a frame where it has none.
2. **Glass.** Clear, with its lead lattice and a reflection; drawn after the solid picture like the game's other glass.
3. **Curtains and shutters.** Two states with a movement between them of about a second. By the clock: open 6:00-20:00, each one a few
   minutes earlier or later. By hand: the game's action key when the player stands before one and the game itself has nothing to act on;
   it then stays as it is until the clock's next change.
4. **Painted windows.** The pane is cut out of the wall, shutters become models; where there is no room behind, a dim simple one.

## Limits
- Characters and arrows still meet the closed wall: only the picture and the light change. People do not see through windows.
- What stands in a room seen from outside is only shown if the game keeps it near.
- Budget: within the 2 ms for all high detail.
