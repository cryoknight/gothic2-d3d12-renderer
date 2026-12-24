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

## As built
- 210 window models and 323 painted windows in Khorinis (`painted_windows.cpp` finds them by the pane's place in the wall's picture; windows cut off by the wall's edge stay painted).
- **Each window opens only its own side of the wall** in the picture: a wall's other side is a surface of its own and is not seen from behind. Outside and inside windows rarely line up; opened through, there were bare holes beside the curtains and in the streets. The rays get openings through both sides, so light falls in.
- Curtains and shutters are models in nine positions of the same triangles (`shade.py`, `paint.py`); g2render moves the corners between two of them. For the rays a window is open or shut (from 60 %).
- By the clock: open from about 6 to about 20 h, each window up to 24 (morning) or 42 minutes (evening) earlier or later. By hand: the game's action key within 2.3 m, looking at it, with nothing of the game's in focus; holds until the clock's next change. Not saved in savegames.
- Painted ones without a wall within 1.5 m behind them bring a small room of 80 cm.
- Glass is drawn as clear panes in a lattice of lead; the monastery's and the ship's stained glass stay stained glass; the basement holes have bars, no glass.
- Needs High-Detail Models (Enhanced or RTX).
- Tests: `test_openings_are_cut`, `test_window_shows_what_is_behind`, `test_windows_are_listed`, `test_windows_open_and_close`, `test_painted_windows_are_found`; pack: `shades`.


## After the review
Independent review of dcfc125: two critical, two important, nine minor findings.
- **C1, fixed:** after a savegame of the same level was loaded, no window model closed or reacted. Windows are now known by their place, not
  by the object's address. Test: `test_windows_open_and_close`; seen in the game after loading.
- **C2, fixed:** a painted window whose model was missing left a hole. The wall is opened only for windows whose model is in the pack, and
  until it is loaded the wall's own picture stands in. Test: `test_painted_window_without_its_model`.
- **I1, fixed:** the action key does nothing to windows with a weapon or spell drawn, in a conversation, dead, or while items are shown
  (inventory, chest, trade). The drawn weapon was tried in the game; the others were not.
- **I2, fixed:** painted windows come before what only casts shadows, so a full list no longer drops them.
- **M1-M7, fixed:** holes while switching the detail off; the clock is read whoever draws the sky; a replaced window's shut entry is
  forgotten; a missing position takes the nearest one; absurd coordinates are skipped; the self-test expects the 4 + 4 models and compares
  the pane numbers.
- **M8, M9, left:** a new action key counts after a restart; moving shutters have no motion vectors (slight ghosting possible).
- The pack's self-test failed for the made-up windows: they could not be copied between its processes. Fixed in `mrm.py`.
