# Group 13: fur

Design: docs/2026-12-24-fur-design.md. `tools/hd/fur.py` grows it, `VSFur` (models.hlsl) moves it, `DrawFur` (world.cpp) draws it.

- Who: wolves, wargs, ice wolves, boars, shadowbeasts, giant and swamp rats, sheep, rams, trolls, orcs, harpies, and the fur on
  mercenaries' and bandits' armour: 28 bodies, 300 to 39,000 blades.
- A blade follows up to four bones. Where those rest is worked out from the game's weights and fits to 0.1 cm.
- It is called after a checksum of the body's uvs and bones, because bodies come without a name, and the same armour comes with two ways
  of counting its bones. In the game the bodies met so far found theirs.
- Colour: the game's own picture, followed along the painted hair. With one spot of it a blade the sheep looked speckled.
- Checks at every build: blades off the body, unknown bones, wrong sizes, standing up, not in random order. Seven made-up damages must be
  noticed (self-test, three bodies).
- New steps for unattended tests: `who` lists everybody in the level, `meet <number>` goes there.

Looked at in the game: wolf, warg, shadowbeast, giant rat, orc warrior and shaman, sheep, bandit, mercenaries in heavy and light armour.
Graphics card there 12.1 ms on average with everything on. Not met: trolls, boars, ice wolves, swamp rats, harpies.

Not done: claws, horns, quills and buckles stay bare. Feathers of harpies are blades as well. The rays do not see fur, so it throws no
shadow of its own.
