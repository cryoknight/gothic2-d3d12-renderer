# Phase 1C acceptance (static objects drawn by g2render, `[Vobs] Source=engine`)

Exe: community 2.6 fix + LAA (checksum 0x008A3EA9). GPU: RTX 4060 Ti. 1920x1080 borderless.
Method as Phase 1B: Ctrl+Shift+F12 snapshot pairs (`-engine.bmp`, `-stream.bmp`, `-light.csv`; the CSV now also
holds one `#vob` row per object draw in that frame). Session logs are kept in `docs/logs/phase1c-*.log`.

## What g2render draws now
Static-mesh objects (zCProgMeshProto visuals owned by the vob itself, drawn inside the published world's
zCBspTree::Render): rocks, fences, furniture, barrels, crates, items lying in the world. Lit with the engine's
vertex-light formula (static light x sky colour, up to 8 point lights + 1 directional per object).
Left to the game (stream): characters and animals, objects whose vertices the game moves itself (WORLD = identity,
e.g. wind-swayed trees), alpha-blended parts, inventory/chest item previews, held items.

## User checks
| Check | Result |
|---|---|
| Trees, rocks, fences by day | match the stream; nothing follows the camera (after the WORLD = identity fix) |
| Farm, sheep, house interior with candle | match; no flicker, no doubled objects |
| Dusk / night ground | user: darkens evenly (after the sky-colour and median fixes) |
| Item on the ground, picked up | disappears on both sides, nothing left behind |
| Inventory and chest | user: works fine, no previews in the world (after the bsp-pass check) |
| Save load | session 1C-9: menu -> load, world and objects composited from the first second |
| Level change | user: looked good (session 1C-8 changed level while g2render was in fallback; see gap below) |
| Long play | session 1C-9: ~57 min, 493142/493200 frames composited, 144 fps flat, g2render done 3.8 ms flat |

## Fixes found in the sessions
| Finding | Fix | Test |
|---|---|---|
| Probe off: engine class names empty at DLL init | vtable checked by MSVC RTTI name + slot address | test_vtable_rtti_name |
| Tree bark glued to the camera | draws with WORLD = identity stay with the stream | test_pretransformed_draw_not_instanced |
| Bright ground at dusk/night | renderer learns the sky colour; levels follow it together | test_light_unseen_levels_follow_the_sky |
| World going black outdoors | sky scale = per-channel median, not the darkest sample | test_light_scale_ignores_outlier_samples |
| Interior walls tinted orange | lightmapped set uses the vertex's static light, no learning | test_lightmapped_uses_static_light |
| Inventory/chest items behind the player | vob draws taken only inside the world bsp pass | test_inventory_preview_not_instanced, test_in_world_bsp_only_inside_published_pass |
| Texture resend storm (64 MB batches, g2render fell back) | content hash; identical pixels are not resent (919199d) | test_texture_unlock_same_pixels_not_resent |

## Default
`[Vobs] Source=engine` is the code default from this phase on (needs `[World] Source=engine`); `stream` keeps
Phase 1B behaviour. A frame g2render cannot deliver within `[World] DeadlineMs` falls back to the stream.

## Known gaps
- Level change with g2render objects active is confirmed by the user only; no log shows a level change while
  g2render was compositing objects (session 1C-8's change happened during a fallback).
- Session 1C-8 slowdown: g2render's GPU completion time grew to the 20 ms deadline over ~6 min, then fell back.
  Not reproduced in 57 min (1C-9); cause unknown. Per-stage profiling stays in the log every 3600 frames.
- Alt-tab: once (1C-7) the game rebuilt its DirectDraw objects ~44 times in the background and then sat in a
  modal message loop. Not reproduced since; rebuild callers and hang dialogs are now logged.
- Dynamic light (torches, fires) on the g2render world and objects: next lighting work (must fade, never pop).

## Later
Camera bob removal (DLL vertical smoothing, user choice), transparent window glass, sharpness vs the stream,
German strings, alt-tab mouse, remaining takeover phases (characters, sky, water, particles, UI).
