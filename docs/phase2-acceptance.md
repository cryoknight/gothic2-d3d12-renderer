# Phase 2 acceptance: upscaling, frame generation, settings screen (2026-12-23)

Unattended sessions on an RTX 4060 Ti, 1920x1080, 144 Hz.

| Check | Result |
|---|---|
| Six saves, two worlds, seven loads, DLSS Quality + DLSS frame generation | clean pictures, also while turning and strafing; 0 of 4200 made-up pictures late, 7.0 to 7.3 ms apart |
| The same with FSR | clean; 0 of 4200 late, 7.0 to 7.2 ms apart |
| Graphics card time of g2render, Quality | 2.5 ms on average over a route with loads |
| F10 screen | opens, changes at once, saved to the ini, closes; look matches the game's menus |
| Empty places (under water, the game's own sky) stay the game's with an upscaler | unit test only, not yet seen in the game |

Known limits
- A load is followed by a few slow frames; the game then draws the world itself for about 10 frames.
- The depth used for what the game still draws in 3D (glass on held items) is that of the drawn size: such edges may shimmer slightly below Native.
- Seen once, not explained: a test session stayed at the loading picture of a savegame.
- Not tested by hand: F10 on a real keyboard, the mouse in the settings screen, fights and dialogue with frame generation.
