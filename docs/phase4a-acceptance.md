# Phase 4A acceptance: graphics modes

Tested unattended on an RTX 4060 Ti, 2026-12-23.

- The same place in RTX, Enhanced, Vanilla; a load in Vanilla; Enhanced and RTX again: each picture is the mode's own, nothing of the old mode remains.
- A start in Vanilla, then RTX and Enhanced from the settings screen: works; the rows grey out and come back as the design says.
- After switching to a mode g2render draws, the game draws a few frames itself until the first answer.
- In Vanilla nothing is sent to g2render (review finding: its queues would have filled). After a level change in Vanilla, Enhanced is on screen within 0.2 s, without white surfaces.
- When the game was started in Vanilla, the first switch takes about 4 seconds: g2render starts DLSS and loads the level. The game draws meanwhile.
- Not tested: a card without ray tracing (automatic tests only), long play in Vanilla.
