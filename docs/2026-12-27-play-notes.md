# Notes from playing, 2026-12-27

| Seen | Cause | Change |
|---|---|---|
| Furniture comes and goes with the view | The game lists only the objects of rooms whose door it takes for in view | `ray_vobs`: they stay |
| Dark panels in far doorways, rooms fade to black | The game's own portal polygons; its black room fog | Left out (`world_extract`, `effect_frame`); far rooms fade as the land does (with rays) |
| Sewer pipe flickers, has lines | Shining iron was drawn a second time by the game, over an upscaled depth | `WorldFrameOnDraw`: g2render's alone |
| Slow pointer in the F10 menu | The game reads mouse records one at a time until none is left; the menu gave none back, so one step a frame | `input_gate.h` |
| The wheel changed sliders | - | It only scrolls |
| People narrower after a conversation | The camera starts at 90 x 67.5 degrees, made for 4:3 (people too wide); a conversation sets 90 x 50.6 (too narrow), which stays. Right at 16:9: 58.7 | `D_SetFov` at 0x54A960, the way every change takes: the height always follows from the width and the screen. In every mode |
| Water from below is dull | See below | |

## Under water
The game draws its late polygons there *before* the level's pass ends, so the rule that leaves out its water missed them: all three passes
lay over g2render's picture. It also laid a sheet of 66 % teal (A9003131) over everything. Both stay off now when the water is modern
(`WorldFrameLevelShown`, `WorldFrameWaterSheet`; a fade to black still shows). In their place (`PSUnder`): haze that takes red first, sun shafts with
shadows, light nets on the ground, specks, and the surface as a round window with a mirror around it.

## Settings
- `[RayTracing] Full` (default on): no light that rays did not find: no faint base light, no guess at light through crowns, no baked mark for caves in the water.
  Painted and stained windows still shine: they stand for lamps and daylight behind them.
- `[Water] Clarity` (0.4 to 3): the usual water is some 40 % clearer than before.

## Known
- For about a second after a jump to a far place (teleport) water is too bright, until the light there is worked out.
- In deep shade (under the quay) shallow water shows black ground beside blue deep water.
- Bubbles and wakes under water are still drawn by the game, without the haze.
- If g2render cannot load the level's water (out of memory only), the game's teal sheet stays off all the same.
- Not photographed: the camera before and after a real conversation, and anything while walking.
