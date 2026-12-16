# Gothic II Gold – D3D12 ray-traced renderer: design

Date: 2026-12-08 · Status: draft for approval

## 1. Intent

Give the user's GOG copy of Gothic II Gold (Night of the Raven) a modern graphical overhaul while the original game keeps running underneath: DLSS 4.5, frame generation, ray-traced lighting that **replaces** the baked lighting, RT shadows and reflections, and a set of atmosphere and asset upgrades. The result should look modern but still clearly feel like Gothic — no change of art style.

The original engine (ZenGin) draws through DirectX 7 and does transform, clipping and lighting on the CPU, so the D3D7 call stream contains only screen-space, already-culled triangles. Ray tracing, off-screen reflections, GI and longer draw distance all need the **whole scene in world space**. The renderer therefore takes its data from the engine's own scene structures, hooked early — never from what the D3D7 stream shows.

## 2. Goals

Required features (user's list, plus the suggestions the user accepted):

| # | Feature |
|---|---|
| 1 | DLSS 4.5 super resolution (preset M default, L selectable; DLAA option) |
| 2 | Frame generation, 2x (DLSS-G; FSR 3 FG fallback). MFG 3x/4x exposed but only usable on RTX 50 |
| 3 | RT lighting **replacing** baked lighting: sun/moon direct, local lights (torches, fires, magic, windows), multi-bounce indirect (GI), interiors included |
| 4 | RT shadows from sun/moon and local lights |
| 5 | RT reflections (water, metal, wet stone, glossy surfaces) |
| 6 | Soft particles |
| 7 | Longer draw distance with generated LODs |
| 8 | Smoother models (automatic subdivision of low-poly meshes, per type: characters, creatures, props) |
| 9 | Volumetric fog and god rays |
| 10 | Physically based sky with dynamic time of day, driven by the game clock |
| 11 | HDR output and filmic tonemapping (SDR path too) |
| 12 | Better water: waves, shoreline foam, depth colour, RT reflection/refraction |
| 13 | Wind on grass and trees |
| 14 | Denser grass / ground clutter around the player (visual only) |
| 15 | AI-upscaled textures with generated normal and roughness maps, loaded from a replacement folder |
| 16 | In-game settings menu (F10): every effect toggle/strength; every ini key also in the menu |
| 17 | 4GB (Large Address Aware) patch on `Gothic2.exe` |
| 18 | "Classic lighting" mode: original baked lighting as a fallback and as the before/after reference |

## 3. Non-goals and anti-goals

Non-goals:
- Multiplayer, other game versions, Gothic 1, Spacer2.
- Working alongside other renderer/engine mods (GD3D11, Union, SystemPack, LeGo).
- Full path tracing.
- Hand-made replacement models (the loader can accept them later, but no art production here).
- Changing game logic: NPC spawn ranges, AI, routines, item placement.

Anti-goals (would be failure even if it technically works):
- Losing the Gothic look (oversaturated, plastic, "generic UE demo").
- A game that is not playable while the RT path matures — Classic mode must always work.
- Breaking saves or gameplay (menus, inventory, dialogue, cutscenes, video playback must keep working).
- Re-implementing the game as a new executable. The original `Gothic2.exe` keeps running all game logic; we only hook it.
- Any change that GOG "verify files" cannot undo, apart from our files and the LAA flag (which the installer re-applies).

## 4. Constraints and facts

- Target exe: **Gothic II NotR 2.6 fix** (`Gothic2_fix-2.6.0.0-rev2`), PE header checksum 0x008A3E89, or 0x008A3EA9 with the 4GB flag. The user switched from the GOG 2.7 exe (FileVersion "2.7 (eng)", timestamp 0x3FB4F445, checksum 0x008AE133, kept as `Gothic2.exe.v27-backup`) on 2026-12-08, because published engine research (GD3D11 address tables) only exists for 2.6 fix. The hook DLL installs hooks only on 2.6 fix and otherwise passes through.
- GOG ships its own `system/ddraw.dll` (1.6 MB) wrapper configured by `dxcfg.ini`. Back it up as `ddraw.dll.gog-backup`; `uninstall.bat` restores it.
- Hardware: RTX 4060 Ti (8 GB class, Ada: DLSS SR, RR and 2x FG supported; no MFG), driver 621.01, display 144 Hz at 1080p, SDR (confirmed 2026-12-08). Toolchain: Visual Studio 18, Windows SDK 10.0.26100.
- DLSS/NGX, Streamline and DXR are 64-bit only; the game is 32-bit.
- The user drives the game. Never send input or steal focus. Install only while `Gothic2.exe` is closed. Logs are overwritten per launch: read before relaunching. Snapshot = Keypad minus (or Ctrl+Shift+F12).
- Reusable code from the user's earlier projects: `C:\Games\Drakan\d3d12wrapper` (helper process, shared-texture IPC, DLSS SDK 310.9.16 with preset M, DLSS-G/FSR3 frame generation in `helper/framegen.cpp`, F10 overlay pattern, snapshot tooling) and `C:\Games\GOG Galaxy\Games\KotOR2Redux\d3d12wrapper`.
- Engine reference: GD3D11 (github.com/kirides/GD3D11) hooks this engine generation for world, vobs, skeletal meshes, lights, sky and water, and its sources name the structures and addresses for the G2 NotR exe. Use it as a **map only**; license unchecked, so copy no code from it. Verify every address against our exe before use.

## 5. Approaches considered

| | Approach | Trade-off | Verdict |
|---|---|---|---|
| A | Fork GD3D11, port to D3D12 | Fastest first image; but 32-bit in-process D3D11 raster design, so the 64-bit split and RT-first design mean rewriting most of it; license unknown | Rejected |
| B | New two-part renderer: 32-bit hook DLL extracts the full scene from engine structures → 64-bit D3D12 renderer exe renders and presents | Most upfront work before the first image; designed for RT/FG from day one, no 32-bit memory ceiling for assets, renderer crashes isolated | **Chosen by the user** |
| C | `ddraw.dll` stream-only wrapper (Drakan/KotOR style) | Stream is screen-space, CPU-clipped and culled: no world positions, camera, lights or off-screen geometry | Rejected |

The user's direction: "a 64-bit wrapper exe like the other projects", hooked early enough to get **full scene data, not just what is on screen**.

## 6. Architecture

```
Gothic2.exe (32-bit, LAA)                                     g2render.exe (64-bit)
 ├─ game logic, AI, animation, sound (unchanged)              ├─ scene mirror (meshes, textures, instances, lights)
 └─ ddraw.dll  = g2hook (ours)                                ├─ D3D12 raster: G-buffer / visibility buffer
     ├─ minimal DirectDraw7/D3D7 implementation               ├─ DXR: TLAS of the whole loaded scene
     │   (2D/UI draws captured, 3D world draws dropped)       ├─ lighting, GI, reflections, water, sky, fog
     ├─ engine hooks (world, vobs, models, lights,            ├─ DLSS 4.5 SR / RR, frame generation
     │   camera, sky, particles, textures, frame begin/end)   ├─ UI composite, HDR/SDR output
     └─ scene writer ──── shared memory + events ────────────►└─ swap chain on the game's HWND, F10 overlay
                       ◄── settings, status, input-capture ───
```

### 6.1 g2hook (32-bit `ddraw.dll`)
- Loaded by the game as `ddraw.dll`; it is the injection point and starts `g2render.exe` (named job object so the renderer dies with the game).
- Implements just enough DirectDraw7/Direct3D7 for the engine to run: device enumeration (one fake HAL device with the caps the engine wants), surfaces, textures (Lock/Unlock capture of texture uploads), DrawPrimitive variants, Present/Flip. It never draws.
- 3D world draws are dropped (the renderer redraws the world from engine data). 2D draws — HUD, menus, inventory, dialogue text, cursor, loading screens, the intro/Bink video blits — are captured as screen-space triangle lists with their texture ids, blend and clip state, and sent as the **UI layer**. Phase split: hook the engine's world-render begin/end; anything outside is UI. This gives frame generation a clean HUD-less frame.
- Engine hooks (inline jmp, prologue relocated, build-pinned):
  - **Level load/unload**: capture the complete world mesh (all polygons of the static world, with materials, UVs, normals, lightmap/vertex-light data kept for Classic mode), sectors/portals (indoor vs outdoor), water polygons by material flag.
  - **Vob registry**: the world's full vob list, not the camera-culled list. Add/remove hooks plus a per-frame transform diff; each vob → (visual id, world matrix, flags). Visuals: static meshes (`zCProgMeshProto`), skeletal models, morph meshes (heads/faces), decals, particle systems, poly-strip effects (lightning, trails), items held/equipped, vob lights.
  - **Skeletal models**: per model, node world matrices each frame plus the soft-skin mesh once; skinning happens on the GPU in the renderer. Engine detail to handle: ZenGin advances animation only for models it renders. Since we bypass its culling, models off-screen but within our draw distance must still be advanced (call the advance routine, or keep the engine's own render call alive with output suppressed). Builder verifies which.
  - **Camera**: world matrix, FOV, near/far, per frame, read inside the engine's frame (not reconstructed).
  - **Lights**: all `zCVobLight` in the world (static and dynamic): position, colour, range, animated range/colour; spell and fire lights. Static lights the engine baked into lightmaps still exist as vobs and become real RT lights.
  - **Sky/time**: game clock, sun/moon direction, weather (rain/snow intensity), fog colour/distance from the sky controller.
  - **Particles**: each emitter's live particle list (position, size, colour, texture, blend), sent per frame.
- Shared memory: one large section for static data (mesh/texture blobs, written at load, keyed by stable ids) and a triple-buffered frame packet (instances, bones, lights, camera, particles, UI list, settings). Events/fence handshake as in the Drakan/KotOR helper protocol.
- Input: when the F10 menu is open, game input is blocked (DirectInput IAT hook, as in Drakan).

### 6.2 g2render (64-bit exe)
- Swap chain on the game's window (flip model, borderless by default, exclusive fullscreen not used). Window size from the game's resolution setting.
- Scene mirror: GPU buffers for all meshes; static world split into BLAS chunks (spatial grid) so distant chunks can drop to LOD; one BLAS per mesh visual; skinned meshes skinned by compute and BLAS refit each frame; TLAS rebuilt per frame from instances within the draw-distance radius.
- Raster: G-buffer at render resolution (albedo, normal, roughness/metal, motion vectors, depth, material/flag ids). Alpha-tested foliage and cutouts handled with any-hit/alpha masks in RT too.
- Lighting (RT mode):
  - Sun/moon: RT shadow rays, soft by sun angular size.
  - Local lights: ReSTIR-style or clustered light sampling with RT shadow rays, so dozens of torches cost a bounded amount.
  - Indirect: probe-volume GI (DDGI-style cascades around the camera, RT-updated) plus a short-range screen/RT detail term. Indoors gets denser probes. This is what replaces baked light, so it is core, not optional.
  - Denoising: DLSS Ray Reconstruction where available (it replaces the separate denoiser and DLSS SR in RT mode); a conventional temporal denoiser + DLSS SR otherwise.
- Classic mode: original vertex/lightmap lighting rendered by us (needed anyway as the reference and fallback).
- Reflections: RT, half resolution, roughness-driven; water uses full RT reflection + refraction.
- Water: displaced surface (FFT or sum-of-waves), shoreline foam from depth difference, depth-based absorption, caustics optional.
- Sky: physically based atmosphere, sun/moon/stars, clouds; time and weather from the game. Volumetric fog/god rays: froxel volume lit by sun shadows and local lights.
- Particles: forward pass, soft depth fade, lit by the light grid.
- Vegetation: wind vertex animation (by material/visual list), grass clutter instanced on suitable ground materials near the player.
- Smoothing: subdivision at load time per visual, cached to disk; preserves hard edges, UV seams and the skinning weights; per-type strength. The same smoothed mesh is used for raster and RT (no raster/RT mismatch). Multi-part characters (body/head/armour) must stay crack-free.
- Draw distance: everything loaded is renderable; LODs generated with meshoptimizer at load, cached; distance slider. NPC presence beyond the game's spawn range is game logic and out of scope.
- Post: DLSS SR/RR (render scale presets), auto exposure, bloom, tonemap (filmic SDR / HDR10 scRGB), sharpening off by default.
- Frame generation: DLSS-G (via NGX as in Drakan's `framegen.cpp`, or Streamline if NGX FG is not practical with our own present), FSR 3 fallback; UI composited after interpolation.
- F10 overlay: tabs (Upscaling, Lighting, Reflections, Atmosphere, Water, World, Models, Textures, Debug), every ini key present, live apply, saved to `gothic_d3d12.ini`. Debug views: albedo, normals, lighting only, GI only, reflections only, motion vectors.

### 6.3 Assets pipeline (offline tool, `tools/`)
- Texture extraction from the game's VDFS archives (`Data/*.vdf`) and `_work/Data/Textures/_compiled` (`*-C.TEX`, DXT).
- AI upscale (4x) with a locally run upscaler (choice left to builder; must run offline on the user's GPU), then generate normal + roughness (+ metal mask) maps, BC7/BC5 compress, write to `system/gothic_d3d12/textures/<name>.dds` (+ `_n`, `_r`). The renderer prefers a replacement when one exists, falls back to the original.
- Personal use only; no redistribution of game-derived assets.

### 6.4 4GB patch
- `install.bat` copies `Gothic2.exe` to `Gothic2.exe.orig-backup` once, then sets IMAGE_FILE_LARGE_ADDRESS_AWARE (0x0020) in the PE header, and does not touch the PE checksum unless it was non-zero. It re-applies the flag if GOG restores the exe. `uninstall.bat` restores the backup.

## 7. Phases (each ends with something the user plays)

| Phase | Deliverable | User checks |
|---|---|---|
| 0 | Install/uninstall scripts, LAA patch, build pinning, engine probe (read-only hooks logging world/vob/light/camera/model data counts) | Game runs unchanged |
| 1 | g2hook D3D7 impl + UI capture; g2render draws the world, vobs and characters from engine data with **Classic lighting**, plus UI | "Looks like the original"; menus, inventory, dialogue, videos work |
| 2 | DLSS 4.5 SR + frame generation + F10 menu + snapshot | Sharpness, smoothness, no HUD smear |
| 3 | RT lighting replacing baked: sun/moon shadows, local lights, GI; Classic toggle | Day, night, interior, cave comparisons |
| 4 | RT reflections + water | Lakes, sea, wet surfaces, armour |
| 5 | Sky/time of day, volumetrics, HDR, soft particles | |
| 6 | Draw distance + LODs, wind, grass clutter | View from the top of Khorinis, Onar's farm |
| 7 | Smoothing | Characters, creatures, props, seams |
| 8 | Texture pipeline + replacements, normal/roughness maps | |

## 8. Decisions made by the user
- Approach B: 64-bit renderer exe, full scene data from engine hooks.
- All features in §2, including replacing baked lighting with RT and smoother models.
- 4GB patch included.
- Target the community 2.6 fix exe instead of GOG 2.7 (2026-12-08).

## 9. Calls made by me (correctable)
- Classic lighting kept as a fallback mode.
- D3D7 stream used only for UI/2D and texture uploads; never for the 3D world.
- Subdivision done at load time, shared by raster and RT (not GPU tessellation).
- DLSS Ray Reconstruction as the RT denoiser when on; probe-volume GI as the main indirect method.
- Frame-generation target 2x on the RTX 4060 Ti.
- Borderless window, game's own resolution setting drives output size.
- No code copied from GD3D11; its source is a map of engine structures only.
- Files: project in `C:\Games\GOG Galaxy\Games\Gothic 2 Gold\gothic_d3d12\`, installed binaries in `system\`, config `system\gothic_d3d12.ini`, log `system\gothic_d3d12.log`.

## 10. Left to the builder
- Exact hook addresses and struct layouts (verify each against this exe; probe first).
- Whether off-screen models are advanced by calling the engine's animation routine or by keeping its render call alive with output suppressed.
- GI and light-sampling algorithm details, probe densities, denoiser fallback.
- Water wave model; cloud technique.
- Upscaler model for textures; normal/roughness generation method.
- LOD thresholds, chunk sizes, memory budgets (VRAM ~8 GB).

## 11. Answers from the user (builder check)
- Output **1080p**, target **~72 fps real → 144 fps with 2x frame generation** (matches the 144 Hz display). Default DLSS Quality; RT settings tuned to hold 72 fps at 1080p on the RTX 4060 Ti.
- **No HDR monitor**: filmic SDR tonemapping is the default and is tuned first; HDR10 output remains an option.

Minor items settled by me during the check:
- The game's own "visibility range" option is ignored by our renderer; our Draw Distance slider governs (the engine's value still affects its own logic).
- Bink videos and loading screens go through the UI layer unchanged.
- Saves are untouched; nothing we write goes into `saves/`.
