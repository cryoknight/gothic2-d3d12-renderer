# Gothic II D3D12 renderer (in progress)

Design: `docs/2026-12-08-gothic2-d3d12-renderer-design.md`. Current phase: 1A done (our Direct3D 12 renderer, `[Renderer] Mode=d3d12`, is the default for new installs).

## Install (game closed)
1. Install the community patch **Gothic2_fix-2.6.0.0-rev2** into the game folder.
2. Run `install.bat`. It backs up the GOG 2.7 exe (`system\Gothic2.exe.v27-backup`), verifies the engine
   addresses (nothing is changed if that fails), zips your saves to `backups\saves-<date>-<time>.zip`,
   applies the 4GB flag, and installs `system\ddraw.dll` (GOG's is kept as `ddraw.dll.gog-backup` and
   loaded as `ddraw_gog.dll`). Building needs Visual Studio with C++ tools (found automatically)
   and Windows SDK 10.0.26100.0.

Installed files: `system\ddraw.dll`, `system\ddraw_gog.dll`, `system\gothic_d3d12.ini`; log: `system\gothic_d3d12.log`
(overwritten each launch). Save-game backups: `backups\saves-*.zip` (one per install).

## Snapshots
Keypad minus (or Ctrl+Shift+F12) writes the picture and recordings of the moment to `system\gothic_d3d12_snapshots`. **Every launch of the game deletes the snapshots of earlier sessions**; copy the ones to keep to another folder first.

## Settings (`system\gothic_d3d12.ini`)
Most of these are on the settings screen (F10) as well; the others are set by editing the ini with the game closed.

| Section | Key | Values | Meaning |
|---|---|---|---|
| `[Graphics]` | `Mode` | `rtx` (default), `enhanced`, `vanilla` | the look (Phase 4A). `vanilla`: the game draws its original picture, through our Direct3D 12 layer. `enhanced`: g2render's modern water, sky, grass, wind and effects with the original baked light. `rtx`: the same with ray-traced light from sun, moon, lamps and fires instead of the baked light. All settings work in both, except Ray Tracing Quality and Mist, which need the rays. Without DXR 1.1 (GeForce RTX, Radeon RX 6000 or newer) or without `[Sky] Source=engine`, `rtx` is `enhanced` |
| `[HighDetail]` | `Models` | `1` (default), `0` | round towers in place of the eight-sided ones (Xardas' and those built like it); real hair and beards on people; real fur on animals, orcs, trolls and fur-trimmed armour; detailed models in place of the simple firs and big broad-leaved trees (also those that are part of the level), small trees, bushes, ferns, rocks, stumps, logs, weapons, wooden fences, tables, shelves, cupboards, bookshelves, beams, planks, chests, doors, beds, chairs, curtains, tufts of grass, roots, signs, carts, cannons, burnt huts, armour on the ground and many other things with worn edges, runes, scrolls, books, barrels and crates, the goods on market stalls, a firewood stack, enlarged textures with relief, and round things drawn round, in Enhanced and RTX. The models and textures come from `system\gothic_d3d12_hd\`, which `tools\hd\build.bat` makes from your own game files. For the textures, first unpack [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases) (the ncnn/Vulkan build for Windows) and [texconv.exe](https://github.com/microsoft/DirectXTex/releases) below `build\tools\`; the first run takes a while and can be stopped and continued. Without the folder things are still drawn round, the rest stays as it is. With it, the windows of Khorinis are real: clear glass, curtains and shutters that open in the morning and close in the evening. Stand before one and press the action key to open or close it. Hills, cliffs and rocks are rounded, at most a few cm where one walks. |
| `[Renderer]` | `Mode` | `d3d12` (new installs), `gog` | `d3d12` renders through our Direct3D 12 renderer (2.6 fix exe only; otherwise `gog` is used) |
| `[Renderer]` | `VSync` | `1` (default), `0` | wait for vertical blank when presenting (d3d12 mode) |
| `[World]` | `Source` | `engine` (default), `stream` | `engine`: the static world is drawn by `g2render.exe` (64-bit, installed next to `ddraw.dll`) from the engine's own mesh, falling back to the game's draws for any frame it cannot deliver in time; `stream`: the game's draws only (as Phase 1A) |
| `[Vobs]` | `Source` | `engine` (default), `stream` | with `[World] Source=engine`: g2render also draws static objects (rocks, trees, furniture, items; Phase 1C) from the engine's meshes; `stream` leaves every object to the game's own draws |
| `[Models]` | `Source` | `engine` (default), `stream` | with `[World] Source=engine`: `engine` has g2render animate and draw characters and animals (Phase 1D) from the engine's skeletons and meshes; see-through parts and inventory previews stay with the game; `stream` leaves them all to the game |
| `[Vegetation]` | `Source` | `engine` (default), `stream` | `engine` has g2render draw the trees, bushes and grass the game sways in the wind (Phase 1E), from their own meshes with its own wind; `stream` leaves them to the game |
| `[Previews]` | `Source` | `engine` (default), `stream` | `engine` has g2render draw the items of the inventory, chest and trade screens into a picture atlas the game then shows (Phase 1E; needs `[World] Source=engine`); items larger than 192 px, or not yet rendered, stay with the game |
| `[Wind]` | `Amplitude` | `1.0` (0 to 3) | how far g2render's wind bends swaying plants (0 = still); 1 bends the weakest plants about 3 cm and the strongest about 70 cm at the top |
| `[Clutter]` | `Enable` | `1` (default), `0` | grass scattered by g2render on meadow and forest ground around the player (Phase 1E; visual only) |
| `[Clutter]` | `Density` | `6` (1 to 20) | grass meshes per square metre close to the player |
| `[Clutter]` | `Radius` | `120` (10 to 200) | grass distance: how far the grass reaches, in metres; it gets thinner with distance and shrinks to nothing over the last fifth |
| `[Clutter]` | `Materials` | `GRASS,WIESE,MOOS,WALDBODEN,FOREST` | parts of the ground texture names that grass grows on |
| `[Sky]` | `Source` | `engine` (default), `stream` | `engine` has g2render draw the sky from the game's clock and weather (Phase 1G): atmosphere, sun, moon, stars, clouds, rain, snow; `stream` shows the game's own sky (needs `[World] Source=engine`) |
| `[Sky]` | `Clouds` | `1.0` (0 to 1) | how strong the clouds are; 0 = clear sky |
| `[Effects]` | `Source` | `engine` (default), `stream` | `engine` has g2render draw particles, fire, smoke, spells, decals and see-through level polygons, with soft edges (Phase 1H; needs `[Sky] Source=engine`); `stream` leaves them to the game |
| `[Effects]` | `Glow` | `1.0` (0 to 3) | light around bright effects; 0 = none |
| `[Water]` | `Source` | `engine` (default), `stream` | `engine`: `g2render.exe` draws the water (waves, foam, reflections, shore spray); `stream`: the game draws it, without mist over it, and tree and creature distance stay as in the original game. Needs `[Sky] Source=engine` |
| `[RayTracing]` | `Enable` | `1` (default), `0` | from before the graphics modes: `0` means `[Graphics] Mode=enhanced` as long as that key is not in the file |
| `[RayTracing]` | `Quality` | `medium` (default), `low`, `high`, `veryhigh`, `ultra` | how many rays look for light: `low` asks fewer lamps per pixel, updates bounced light half as often and leaves reflections in water to what is on the screen; `high` asks more lamps and updates the bounced light near you every frame; `veryhigh` follows bounced light from every pixel (soft shading where things touch) and traces reflections in polished metal; `ultra` does that with twice the rays and two bounces, for the strongest cards |
| `[Vegetation]` | `Distance` | `300` (75 to 500) | tree distance in metres: how far away trees and other objects (carts, fences, chests) are drawn, small ones less far; they dissolve over the last 15 %. The haze moves back with it, so the land can be seen from farther away too. `75`: both as in the original game. Not in Vanilla mode, and not with `[Water] Source=stream`: the original water ends where the game's own view does |
| `[Creatures]` | `Distance` | `45` (45 to 100) | creature distance in metres: how near the player creatures and people come to life. `45` is as in the original game. This changes the game itself: farther ones also move, hunt and fight there. Never farther than the tree distance, and not with `[Water] Source=stream` |
| `[Floor]` | `Plants` | `1.0` (default), `0`..`2` | the forest floor: ferns, sprouts, tall grass, twigs and fallen leaves under trees, and fireflies in dry nights; `0`: none. Not in Vanilla mode |
| `[RayTracing]` | `Full` | `1` (default), `0` | `1`: all light is found by rays; where none reaches it is black. `0`: a faint light is added in caves, rooms and under trees. Only in RTX mode |
| `[Water]` | `Clarity` | `1.0` (default), `0.4`..`3` | how far one sees into the modern water, from above and from under it |
| `[Air]` | `Mist` | `1.0` (default), `0`..`2` | haze and mist that show the light of sun, moon, lamps and fires, with shafts where something stands in it; `0`: none. Only in RTX mode |
| `[Upscale]` | `Mode` | `auto` (default), `off`, `dlss`, `fsr` | makes a larger, steadier picture from a smaller one (Phase 2): NVIDIA DLSS or AMD FSR; `auto` takes DLSS, or FSR if this PC has no DLSS; `off` = no upscaling and no smoothing of edges. Needs the libraries, see "Upscaling" |
| `[Upscale]` | `Quality` | `native` (default), `quality`, `balanced`, `performance`, `ultra` | size the scene is drawn at: full, 1/1.5, 1/1.7, 1/2, 1/3 of the screen's width; `native` only smooths edges |
| `[Upscale]` | `FrameGen` | `off` (default), `dlss`, `fsr` | frame generation: a made-up picture between each two real ones, for smoother motion below your screen's refresh rate. It adds a little delay to the controls. `dlss` needs an RTX 40 card or newer and Windows' hardware-accelerated GPU scheduling |
| `[Upscale]` | `Model` | `0` (default), `11` to `13` | DLSS model: 0 = DLSS chooses, 11 = K, 12 = L, 13 = M (DLSS 4.5) |
| `[Camera]` | `SmoothVertical` | `1` (default), `0` | removes the camera's up-and-down bounce with each step (the game aims the camera at the bouncing head): the render sees a smoothed camera height and tilt, the game itself keeps its own camera; `0` = the game's camera unchanged |
| `[World]` | `DeadlineMs` | `60` (default), number | how long a frame waits for `g2render.exe`, in ms; a frame that misses it draws the game's own world instead. A smaller number counts as 1000 (a picture between two frames: 60, or 150 with `ultra` ray tracing); the first picture after loading is waited for up to a minute, behind the loading screen; `0` turns `g2render.exe`'s world off |
| `[World]` | `BlobMB` | `256` (default), 128..1024 | shared memory for the world mesh and textures sent to `g2render.exe` |
| `[Window]` | `PauseInBackground` | `0` (default), `1` | after alt-tab, the game waits until it is in front again (experimental: the mouse cannot move while it waits) |
| `[Window]` | `FocusGuard` | `1` (default), `0` | after alt-tab, Gothic cannot pull focus back while another program is in front (both modes) |
| `[Debug]` | `EngineProbe` | `1` (default), `0` | read-only engine probe (camera, vobs, lights) |
| `[Debug]` | `ProbeEveryFrames` | number | how often the probe logs |
| `[Debug]` | `InputTrace` | `1` (default), `0` | record the keys and mouse movement the game reads (snapshot `-camera.csv`); read-only |
| `[Gameplay]` | `LootArmor` | `1` (default), `0` | the armour a defeated person wears is among their belongings, whether they are dead or knocked out; once taken, their body is shown without it. `0`: as in the original game, where it cannot be taken. Works in every graphics mode |
| `[Gameplay]` | `Experience` | `1` to `10`, default `5` | all experience, for fights and quests, times this number; `1` is as in the original game. Works at once and in every graphics mode, but only with `[Renderer] Mode=d3d12`; there it replaces the number that `tools/script_patch.py --xp` wrote into the scripts |
| `[Movement]` | `Diagonal` | `1` (default), `0` | holding forward (or back) together with strafe left/right runs diagonally: the hero turns 45 deg toward the combined direction with the normal run animation, and the camera keeps facing where you aim; also with a weapon drawn. Strafe alone still side-steps. Bindings are read from Gothic.ini `[KEYS]`. Needs the d3d12 mode and the 2.6 fix exe |
| `[Debug]` | `TraceD3D7` | `0` (default), `1` | count DirectDraw / Direct3D 7 calls; totals in the log at exit |
| `[Debug]` | `DrawOrigins` | `0` (default), `1` | log which engine code issues each draw, and write the level's world mesh to `gothic_d3d12_world.bin` (read it with `tools/world_dump.py`) |
| `[Debug]` | `VobProbe` | `0` (default), `1` | Phase 1C probe: hook static-mesh rendering, log how objects are drawn and lit, write up to 300 object meshes to `gothic_d3d12_vobmesh.bin` (read it with `tools/vobmesh_dump.py`); snapshot pairs gain `#vob` rows in `-light.csv` |
| `[Debug]` | `WaterProbe` | `0` (default), `1` | Phase 1F probe: at each world load, log every blended material the world leaves to the game (water and others): texture, material group, wave and flow values, polygon count, bounds; read-only |
| `[Debug]` | `Probe1E` | `0` (default), `1` | Phase 1E probe: log the draws the game sways itself (wind mode and strength, vertices), inventory/chest preview draws (viewport, projection), model draws the game still draws, and how heads store their current shape and face texture; read-only |
| `[Debug]` | `ModelProbe` | `0` (default), `1` | Phase 1D probe: hook skeletal model rendering, log each model type once (nodes, soft-skin meshes, which node fields hold visuals) and write up to 8 models before and after rendering to `gothic_d3d12_modeldump.bin` (read with `tools/modeldump.py`); read-only |
| `[Look]` | `Tonemap` | `filmic` (default), `off` | Phase 1F: g2render renders in HDR and tonemaps its image with a filmic curve (unchanged below 85% brightness, highlights roll off); `off` clamps instead |
| `[Look]` | `Exposure` | `1.0` (0.5 to 2) | Brightness multiplier applied before the tone curve |
| `[Debug]` | `D3D12DebugLayer` | `0` (default), `1` | D3D12 validation layer (needs Graphics Tools) |

### Cupboards and the stove
Look at a door of a wooden cupboard from close by and press the action key: that door opens, or closes again. The iron stove's door works the same way when you have nothing to cook; if you do, the key starts cooking, and pressing it again while you stand at the stove moves the door. Needs High-Detail Models. Which doors are open is not saved.
### Cauldrons
Face a cauldron and use it (action key): the fire under it goes out, or is lit if there are logs. Its broth is see-through and steams while the fire burns. Not in Vanilla mode.

### Settings screen
Press F10 in the game for the Enhanced Settings: graphics mode (Vanilla, Enhanced, RTX), upscaling, frame generation, grass and its distance, tree distance, wind, clouds, glow, water and
more. Arrow keys or the mouse change them (the list scrolls: page keys, mouse wheel, or its scroll bar), at once and visible in the scene beside the panel; Esc or F10 closes it and
`system\gothic_d3d12.ini` keeps them. The game is not paused meanwhile.

### Upscaling
DLSS and FSR are not part of this repository. To build with them, put these files in `third_party` (without them the renderer builds and runs, only without upscaling):
- `third_party/dlss`: from the NVIDIA DLSS SDK 310 or newer: `include/`, `lib/nvsdk_ngx_s.lib`, `bin/nvngx_dlss.dll`, `bin/nvngx_dlssg.dll`
- `third_party/ffx`: from the AMD FidelityFX SDK 2: the `api`, `framegeneration` and `upscale` headers, `bin/amd_fidelityfx_loader_dx12.dll`, `bin/amd_fidelityfx_upscaler_dx12.dll`, `bin/amd_fidelityfx_framegeneration_dx12.dll`

### Gothic's own settings that matter (`system\Gothic.ini`)
- `[INTERNAL] extendedMenu=1`: the video menu lists every resolution. With `0`, Gothic hides modes above
  1600x1200 or with an aspect ratio outside 1.2-1.6 (so no 16:9 such as 1920x1080).
- `[GAME] scaleVideos=1`: in the d3d12 renderer, videos are stretched to fill the screen (aspect kept).

Alt-tab: Gothic pulls focus back to itself (SetForegroundWindow + AttachThreadInput). On the 2.6 fix exe, in both
modes, those calls are refused while another program is in front (`focus: ... ignored` in the log); `[Window] FocusGuard=0` turns this off.
In the d3d12 renderer the guard also keeps Gothic from leaving fullscreen after alt-tab: its window stays borderless, and
the switch used to repeat every few seconds and rebuild the renderer each time. The game keeps running in the background.
While another program is in front the game no longer re-centres the mouse cursor. Known issue: the mouse can still be
held by the game in the background (open; `[Window] PauseInBackground=1` pauses the game but freezes the mouse).

Modification: 
Updated controls so now you can strafe while running forward (aka Diagonal) like in every other game.

## Uninstall (game closed)
`uninstall.bat` restores GOG's ddraw.dll. To restore the GOG 2.7 exe, copy `Gothic2.exe.v27-backup` over `Gothic2.exe`.

## Tests
`run_tests.bat` (Python tool tests + C++ tests).
