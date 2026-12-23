# Phase 1H: particles, effects and lamp light - acceptance (2026-12-23, unattended, judged from picture pairs)

| Check | Result |
|---|---|
| Town lamps at 22:30, two places | flames with a glow; warm light on street, stairs and walls, close to the original |
| Town at 08:00, 12:00 and 19:00 | matches the original |
| Waterfall at 10:00, 13:00 and 01:00 | whole, with its spray |
| Rain on the hillside, monastery at dusk, Jharkendar temple with its light shafts | correct |
| Graphics card, 1920x1080, seven places | 4.1 ms average, 338 MB video memory |

Known limits: lamp light passes through walls until Phase 3 traces it; the detail and shine passes of two-texture level polygons are
not drawn; an effect whose texture g2render does not have yet is drawn by the game for a few frames; the game draws water over
g2render's effects in front of it until stage 1F; effects blended ONE/ONE have no soft edge.

Not checked: spells, blood, fights, campfires close up, long play.

Independent review: no critical findings. Fixed: effects cut off where nothing solid is behind them under water; an animated flame
drawn twice for a frame at each new picture; a crash on level load with `[World] BlobMB` below 24 (the minimum is now 128); lamp
light no longer depends on the probe's own hooks.
