# Faults from the first long play, and windows on both sides of a wall

Asked for on 2026-12-25: the inside of the player's face is seen in first person; trees change their version a few steps away; the anvil and some
textures flicker; windows outside have none inside; shutters hang in rooms.

## Causes and changes
- **First person.** The camera sits 13 cm behind the middle of the head. The game draws nothing of the player then; we drew all of them. Now a model
  whose head is within 25 cm of the camera is left out of the picture (it still throws its shadow). `CopyModels`, `kInHead`.
- **Versions.** The pack's distances were 9-15 m for trees and 5-9 m for most things, from the camera, which is 3 m behind the player.
  `HdReach` stretches them: x 2.5 up to 15,000 triangles, x 2 up to 45,000, x 1.5 above. The change is spread over the last quarter of the distance, not
  the last 15 %. What a character carries keeps its 15 m.
- **Brown patch in the tavern's attic.** The small room behind a painted window is 87 cm deep; the attic's own wall lies at 85-88 cm: both in one
  place. The room is now made up to a fifth flatter where a wall is that near, and is not drawn at all for a camera behind the window's wall.
- **Windows.** `EndsOf` (openings.cpp) looks at both ends of every opening: is a wall there that carries a window (7 of 9 places of the pane), does one
  hang there already, and is it a room (none of 35 rays gets 30 m far; one or two may, through a door, if the rest end within 10 m)? A bare end in a room gets the game's inner window with
  curtains, a bare end in the street one with shutters; both move with the window they belong to. A window with shutters that is in a room is drawn as an
  inner one, a painted one without shutters (`..._BARE` in the pack).

## Rulings
- The anvil: not seen to flicker while standing still; its versions changed at 5-6 m, the usual viewing distance, which is taken for the cause.
- Two or more windows' ends that only half lie on a wall get nothing: a frame would hang in the air.
- Windows with a small made-up room keep a closed wall inside the house: no second wall is within 1.5 m, so there is no matching place.
- A window is added, and the wall opened there, only in a level that has such a model itself. The game's side has it sent at once, whether one is near or not.
- The added ones are drawn by the level's table alone: `FramePacket::windowClosed` has every window's position, `ControlBlock::windowBoth` tells the
  game's side which can be opened and closed by hand from both sides.
- With only a part of the pack's window models there, a window could be added over the game's own simple one: the pack is made as a whole.

## Seen in the game (Khorinis)
- 138 windows added on the room's side, 40 on the street's; 157 are in rooms. By day and night, with ray tracing and without. Loading takes 0.3 s longer.
- Graphics card: 9-10.6 ms per frame; all high detail costs up to 1 ms in two forests.
- The anvil from 6 m with a slowly moving camera: the same in six frames. The tavern's attic wall: no patch.
- Not seen in the game: first person (a test only), opening an added window by hand, the other levels.
- Without ray tracing an added inner window has an even light: a candle beside it does not reach it.
