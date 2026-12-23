# Phase 3 acceptance: ray-traced light (2026-12-23)

Unattended sessions on an RTX 4060 Ti, 1920x1080, 144 Hz, DLSS at native size, quality medium unless stated.

| Check | Result |
|---|---|
| Forest and town at noon, 19:00 and night | hour recognisable at a glance; soft sun shadows, no blotches |
| Harbour tavern, merchants' inn, candle-lit cell, gate at night | lit by their own fires, lamps and candles; warm, with shadows |
| Walk towards the harbour tavern's door at night, 2 m steps | the room behind the door gets clearer evenly, no jump |
| Monastery at night, Jharkendar temple | readable, a little brighter than the original |
| Waterfall in the rain, harbour, diving in the harbour at noon | daylight goes on under water, posts cast shadows |
| Seven loads over two levels | no light of the old place in the new one |
| Quality low, medium, high | same look by day; the graphics card needs 8.1 to 10.9 ms a frame on average, high about 1.5 ms more than low |

Known limits
- A load is followed by a few slow frames; the game then draws the world itself for about 10 frames.
- After a teleport or a load, light that has bounced around a closed room takes two to three seconds to settle.
- Water and glass have hard shadow edges: nothing smooths what is drawn after the picture is lit.
- Glass on held items and the inventory's previews keep the present light.
- Without a card for DXR 1.1, or with `[RayTracing] Enable=0`, the light is that of the earlier phases.
- Not tested by hand: fights, spells and long play with ray-traced light; the fallback on a card without ray tracing.
