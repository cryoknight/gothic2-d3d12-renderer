# Rims of bodies, moving models, orcs' manes (group 16)

- Bodies: hard rims (hems, boot tops, rosettes) are bent along themselves by g2render, by the bones that their points hang on (`RoundSkin`, 52 bytes a triangle).
  Test: 32 rim edges are off the circle by 0.09 cm (straight: 2.28), none apart, also over two bones.
- Orcs: strands on the warrior's and the shaman's head (23,300 each), from outlines on their own pictures; the shaman's feathers stay free.
- WATERPLANT_1 (120 in the Valley of Mines): stems and curved leaves, 11,760 and 3,656 triangles, the game's own from 40 m. Each leaf goes with the
  spot of the game's strip where it grows, further out with the strip's edge. Six planted damages, each noticed.
- Flags, fish and rays: rounded live as heads are. New: also where the picture has holes, and where the game draws cloth once for each side.
- Ruling: armour plates and scales are not raised from their pictures' brightness. Tried: almost no gain close up, and dents where shine is painted.
- Ruling: TENTACLE01, BUSH(2,4,7,8), BUSHWATER and FLAG stand in no level and get the live rounding only. Cost: a script that sets one down shows the game's shape.

## Seen in the game (2026-12-25)

- Valley of Mines (`level 1`): the water plant with detail on and off; orc shaman, warrior and elite with manes, in the light and from above; lizard man, swampshark, skeleton. No gaps, no errors in the log.
- Jharkendar (`level 2`): Greg's camp. The pirate flags were outside the picture, so bent flags are only proven by the test.
- Found there, older than this group: the trail of a swung weapon was pure white. The glow meant for flames adds twice what an effect adds,
  over a wide faint strip that is white. Strips that lean (trails, lightning) now glow by the square of their own brightness (`EFFECT_STRIP`).
- Not seen: golems up close (they stood in the dark or were not placed yet), fish and rays in this build.
- Test script: `meet <Name_of_it> <number>`, as numbers change with every load.

## Independent review (2026-12-25): nothing critical

- Fixed: morphed things made in detail (water plant, bows, heads) did not tell the shader how far they lie inside the game's shape; with ray tracing the plant's leaves were black where a strip lay before them (test: 0.000 instead of 1.47).
- Fixed: a single sheet bent away from the viewer lay in its own shadow (test: 0.01 instead of 2.16).
- Fixed: glow of strips drawn ONE/ONE ignores alpha; the orc eye check and the check for missing directions now can fail.
- Ruling: `EFFECT_STRIP` is set for a whole draw - the game draws trails, bolts and sparks separately - if wrong, sparks in a mixed draw glow less.
- Ruling: the self-test takes any complaint as noticed; each damage was looked at by hand and is caught by its own check - if wrong, one check could go dead unseen.
- Left: the plant changes its version at 14 m and 40 m at once, as everything drawn whole.
