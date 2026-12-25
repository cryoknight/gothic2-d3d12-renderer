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
