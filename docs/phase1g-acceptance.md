# Phase 1G: sky and rain - acceptance (2026-12-22, unattended, judged from picture pairs)

| Check | Result |
|---|---|
| Ten times of day on an open hillside | atmosphere, sun, stars, clouds, dawn and dusk; far land stands out against the horizon as in the original |
| Town, monastery, waterfall, Jharkendar temple, four level loads in one session | sky, haze and rooms correct; 3533 of 3600 frames from g2render |
| Rain on the hillside, in the monastery and in town | streaks and splashes, none under roofs; overcast sky; far doorways no longer black |
| Snow on the hillside and in town (weather kind set by the test) | soft flakes, no splashes; snow does not settle on the ground |
| Graphics card, 1920x1080 | 4.2 ms average, 307 MB video memory |

Found and fixed on the way: after one late frame every later wait for g2render ended at once, so the game drew the world itself for
the rest of the session (the "stall" seen in Phase 1E).

Independent review: no critical findings. Fixed: rain moved in 16 ms steps; snow was drawn as rain; the original sky could return
when no level polygon is in view (covered by a test, not reproduced in the game).

Known limits: tents and awnings that are objects do not stop the rain; splashes land on the bed of lakes, not on the water (stage 1F);
a frame g2render misses shows the game's own sky for that frame.

Not checked: thunder, swimming and diving, fights in the rain, long play.
