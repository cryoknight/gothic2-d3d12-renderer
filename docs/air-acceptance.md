# Mist, light shafts and forest light

Setting: `[Air] Mist` (0 to 2, default 1; F10 "Mist and Light Shafts"), RTX mode only. 0 also keeps the game's blue far fog.

## Rules
- The user, 2026-12-25: no mist inside buildings; caves count as outside; Gothic's colours, brown and gold.
- Inside a building = the first thing of the level straight above is neither natural ground or rock (`WorldMaterial::land`: 1 ground and rock, 2 other nature such as moss, crystal and roots) nor part of a tree. Under a bridge, gate or eaves there is no mist either - cost if wrong: a small clear patch.
- In caves the mist lies on the floor below, found by a ray down.
- Mist, thin haze and the game's far fog get one hue (`AirWarm`, `airGold`), equally bright as before; in rain most of it goes, else rain looks like a sandstorm.
- Mornings and evenings are misty, nights less so, noon is nearly clear. Haze thins out above 10 m, so the sky stays clear.
- Leaves take light from both sides; open ground under trees gets a little light that rays cannot find among the leaves (`Seeping`), but only where the highest surface is nature: not under roofs. Moonlight and the night sky are brighter and less blue.
- Fires: the game's own (pictures named HUMANBURN) were not known as flames and gave no light where the game had set none; a cold blue lamp beside one also kept it dark. Now each fire gives what the game's warm lamps within 1 to 3 m lack, fading, so nothing switches when a light is carried past; a camp fire (shpDim 20 and more) reaches 8 m, others 5 m.

## Review
- Fixed, each with a test that failed first: gold fog under water; seeping light in low houses; flicker of air cells cut by a roof's edge (up to 3.7 steps of 255, now 1); a fire that went out at once beside a carried light; moss and crystal ceilings taken for houses.
- Left: a frame that g2render misses is drawn by the game with its blue fog; glass and fading things take the mist of what lies behind them.

## Measured (RTX 4060 Ti, rays very high, DLSS Quality)
- Forest path at noon, standing still: 12.8 ms per frame without mist, 13.1 to 13.3 ms with it (600 frames each); the pass itself is about 0.7 ms.

## Seen in the game
Forest by day, dusk, night and rain; a cave with a fire; a house with candles (clear). Not seen: Jharkendar, the Valley of Mines, Irdorath, walking through a door.
