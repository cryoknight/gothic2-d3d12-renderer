# Heavier ray tracing levels: what was measured and seen

2026-12-25, RTX 4060 Ti, 1920x1080, High-Detail Models on, averages of 600 frames standing still (`g2render.log`, "graphics card avg").
The tour does not mark in the log where a level starts, so averages that hold two levels are left out of the comparison.

| place | High | Very High | Ultra |
|---|---|---|---|
| street in Khorinis | 11.4 ms | 14.5 ms | 22.6 ms |
| library | 14.9 ms | 18.3 ms | 30.8 ms |

The levels that were there before, old build (before this branch and the review of group 16) and new one, same tour: street, Medium 10.0 and 10.0 ms, High 11.4 and 11.4 ms; library, Medium 12.3 and 12.6 ms, High 14.7 and 14.9 ms.
The table above was measured before the mirrors got their shadows; Very High and Ultra were not measured again.

- Goal: Very High at most 5 ms over High. Measured: 3.1 and 3.4 ms. Ultra has no goal; it costs 11 and 16 ms.
- Brightness stays the same from level to level; Ultra has deeper, softer shade under furniture; armour takes on the colours of the room, without stripes or visible noise in still pictures.
- A frame is now waited for at least 60 ms (Ultra 150), not 20: after a jump to another place frames took 20 to 36 ms, and the game's own picture came in between six times in one tour. Now once, right after loading.

Not looked at: noise while moving, with each upscaler; leaves and grass up close at the new levels; other graphics cards.
