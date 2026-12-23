# Phase 1E acceptance (vegetation, previews, grass, see-through objects)

Checked on 2026-12-22 with unattended sessions (`tools/autotest.py`) in five places: a farm path, a forest meadow, the
harbour town, the monastery and a waterfall. The user checked trees, weapons, inventory and the 25 m grass in play.

| Check | Result |
|---|---|
| Ordinary, fading, glass and shiny objects | drawn by g2render; in steady play the game draws none (single frames after a teleport remain) |
| Trees and bushes | sway, including those built into the level mesh; leaf cards are lit on the side seen |
| Grass | reaches 120 m, thins with distance, no visible edge; patches of height and colour |
| Far rooms | textured, and dark instead of white or sky-coloured |
| Graphics card | 2.6 ms average, 8.8 ms at most, about 300 MB of video memory |

Not checked in these sessions: inventory, chest and trade screens after the see-through change, a
fight, and long play. They are on the list for the user's final pass.

Known limits: glass on held items and in inventory previews is still drawn by the game; sky, particles and water
belong to stages 1G, 1H and 1F.

Lesson: the engine holds its texture flag (0x9FC9F8) during `Flip`. Engine texture code called from Present waits for
itself forever.

After the final review (2026-12-22): five loads across two worlds in one unattended session, normal; the review's six findings are fixed, each with a test.
