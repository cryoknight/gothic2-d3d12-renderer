# Phase 1B acceptance (static world drawn by g2render, `[World] Source=engine`)

Exe: community 2.6 fix + LAA (checksum 0x008A3EA9). GPU: RTX 4060 Ti. 1920x1080 borderless.
Method: Ctrl+Shift+F12 with `Source=engine` saves `<stem>-engine.bmp` (g2render's world, composited) and, the next
frame, `<stem>-stream.bmp` (the game's own draws, same camera); `tools/imgdiff.py` compares them (mean error 0..255).
Since 02a2b1e a pair also writes `<stem>-light.csv` (per sampled vertex: stream colour, lightStat, lightDyn, and every
world-format draw's state).

## Final pairs (after all fixes)
| Place | Pair | Mean error | Brightness engine / stream |
|---|---|---|---|
| Cave mouth meeting daylight | 20261210-063144-505 | 1.34 | 16.6 / 16.5 |
| Cave wall, close up | 20261210-063203-656 | 1.69 | 12.2 / 12.1 |
| Forest path, morning | 20261210-063751-459 | 1.94 | 19.4 / 19.9 |
| Fir tree by the path (after fd15c18) | 20261210-070508-360 | 3.81 | 23.7 / 24.7 |

The remaining difference on the tree pair is sharpness: the stream image is softer overall (texture filtering /
mip choice), the fir slightly darker and crisper on the engine side. User: no flicker, no wrong patches.
Not covered by a pair: night, a building interior, water (user played through these areas without findings).

## Checks (step 3)
| Check | Result |
|---|---|
| Save load | world kept (same world: no re-extraction), composites resume; `phase1b-session-final.log` 114 s |
| Resolution change 1920x1080 -> 1680x1050 -> 1920x1080 | device and targets recreated, composites resume (128 s, 136 s) |
| Alt-tab | user: fine |
| Level change (after the final-review fixes, 0e391c7) | Khorinis -> other level -> back: worlds 2 and 3 extracted and published (16 / 79 ms), g2render loaded each and released the previous level's textures (265, 81); user: works fine |
| Long play | ~10 min cave session: 79080/79200 frames composited, 0 late fence signals, g2render ~4 ms/frame |

## Fixes found in the sessions
| Finding | Fix | Test |
|---|---|---|
| Game hang: GPU queue wait on a fence g2render never signalled | CPU-bounded fence wait, late signal parks packets, dead fence recreated (b69391a) | test_missing_fence_signal_does_not_hang |
| Trees: black texels that should be transparent | cut-out decided by the texture's own texels (6e36d60) | test_transparent_texels_cut_out_without_material_flag |
| Caves nearly black | lightmapped stages combined in the engine's order: texture * (lightmap + vertex light) (46f41f2) | test_lightmapped_stages_add_lightmap_and_vertex_light |
| Whole world fell back to the stream after ~2.5 min | deadline measured with QueryPerformanceCounter, not GetTickCount (~15.6 ms steps) (46f41f2) | none possible (timer granularity); session logs show 0 late signals since |
| Cave walls ~20% dark | world positions shared by differently lit polygons teach the light learner nothing (cac4287) | test_light_ignores_positions_shared_by_different_levels |
| Tree flicker, bright ground patches | ONE/ZERO "blending" counts as opaque, so the stream no longer redraws g2render's foliage (fd15c18) | test_rd onePlusZero case |
| Foliage denser / darker | cut-out at the engine's ALPHAREF (176), sent in the frame packet (fd15c18) | test_alpha_test_uses_engine_reference |

## Default
`[World] Source=engine` is the code default from this phase on; `stream` keeps Phase 1A behaviour. Any frame
g2render cannot deliver within `[World] DeadlineMs` (20) falls back to the stream for that frame.

## Known gaps
- Dynamic light (torches, fires, spells) is not on the g2render world: it draws the static light (day/night table)
  only, so a torch in a cave lights NPCs and objects (stream) but not the walls. The engine's per-vertex `lightDyn`
  holds it (light CSVs); carrying it, or computing dynamic lights per pixel, is next-phase lighting work.

## Later (not Phase 1B)
- Sharpness difference against the stream (texture filtering / mip selection).
- User feature request: transparent window glass (one window seen in a snapshot).
- g2render re-sends ~1 texture per frame (~1.5 ms); within budget.
- Long-term user goal: g2render takes over all rendering (vobs, NPCs, sky, water, particles, UI).
