# Cauldrons: fires you can light, broth you can see through, steam

The user asked for see-through broth, fires that go on and off by using the cauldron, a cauldron with more polygons, and steam in the broth's colour while the fire burns.

## What it does

- **Use** (the action key, facing the pot, within 2.3 m): the fire under it goes out, or on. What belongs to the fire is found around the logs: flames, smoke, light, its glow, the crackling. They are switched off and on, never removed. The game saves that, except for lights, which it loads at full range: those of a fire that is out are put out again within half a second (`PotsKeepDark`). Torches in hands, items and spells are not a pot's fire.
- **Logs without a fire**: the first use kindles the game's own camp fire there (`FIRETREE_MEDIUM.ZEN`, as the game's fire places do).
- **No logs and no fire**: nothing to light, nothing happens.
- **Steam** rises from the broth while the fire burns: it takes about 4 s to come and 3 s to go. Its colour is the broth's.
- **Broth**: the last part of the two pot models is drawn see-through, with slow ripples (`HasBroth` in `g2render/world.cpp`).
- **Models**: `tools/hd/kettle.py` turns both pots round, with a wall, a lip and an inside, chains of links, round timbers.

## Which pots

- Hanging from three timbers: `OC_FIREPLACE_V5*`.
- Standing on the ground: `CAULDRON_OC*`, a jointed model (its mesh is `PART_10C6F174`). The hero may also start to stir it, as before.
- Left as they are: wells and smiths' water buckets.

## Rulings

- No setting for it. It works where g2render draws the picture, so not in Vanilla mode.
- No name is shown over a hanging pot, which the game does not know as usable.
- A pot in reach takes the key before a shutter does.
- A candle standing within about a metre of the logs, lower than the broth, goes out and on with the fire.
- A fire that is out stays out until used again; people of the game do not light it.

