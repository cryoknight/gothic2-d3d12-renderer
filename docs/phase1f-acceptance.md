# Phase 1F - water: what was checked

Unattended sessions, g2render's picture next to the game's own, 2026-12-23: harbour (day, dusk, night), open sea by the ship, quay walls
with spray, the pond at the waterfall (day, dusk, rain), a shallow stream, a steep river, seven other places for side effects.
Graphics time in the sea session: 2.2 ms on average, 9.1 ms at most (RTX 4060 Ti, 1920x1080).

What it does: swell on seas (tessellated), irregular drifting ripples, light swallowed with depth, refraction, mirrored sky and
surroundings (screen space), sun, moon and lamp glints, caustics on shallow ground, foam at the shore and on crests, spray where a wave
hits a steep shore, water running downhill where its surface slopes, rings of raindrops.

Known limits: reflections only show what is on the screen; foam can edge the parts of a character just under the surface; what floats
exactly in the surface (some lily leaves) may show foam. The underwater picture is the game's look (fog, light shafts); the surface seen
from below is drawn but was not seen in a picture. Not checked: swimming and diving by hand, most of Jharkendar's and the ship level's waters.

After the review (2026-12-23): water shows behind fading objects, no pale outline beside objects, the game's own water is recognised
by its texture (all animation frames) and anything else it draws late stays. Seen: the harbour, a lake in Jharkendar. Also fixed: black
sky and sea seen from inside a room (the game draws the room first, with black fog).
