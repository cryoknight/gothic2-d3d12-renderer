# Phase 1F: modern water drawn by g2render — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** All water (sea, lakes, rivers, ponds) is taken out of the game's drawing and drawn by g2render in a modern form: moving wave surface, depth-based colour and transparency with refraction, foam along shores and around objects, occasional spray where waves meet the shore, screen-space reflections with a sky fallback, and a modern underwater view; HDR rendering with filmic tonemapping is introduced for everything g2render draws.

**Architecture:** Water polygons are the world mesh's blended water materials, today skipped by `world_extract` and left to the stream. They go into a new water region of the world blob (per water body: polygons, material wave/flow values, texture). g2render renders the world and vobs into a new HDR scene target (R16G16B16A16_FLOAT), copies colour+depth, draws water as a GPU-tessellated displaced surface reading those copies (refraction, depth absorption, foam, SSR), spawns spray particles on the GPU, applies the underwater pass when the camera is below a surface, then tonemaps into the existing LDR composite target. The DLL drops the stream's water draws in composited frames. Out of scope: characters (1D plan), sky (1G: until then the sky colour for reflections is the game's fog/sky colour), RT reflections (Phase 3/4).

**Tech Stack:** C++17, MSVC x86 (g2hook) / x64 (g2render), D3D12, HLSL 6.x, Python 3 tools; tests `test_g2hook`, `test_rd`, `test_d3d7`, `test_ipc`, `test_g2render` via `run_tests.bat`.

**Spec:** `docs/2026-12-16-full-takeover-design.md` (§4 water, §3 decisions, §8 constraints, §9 calls) on top of `docs/2026-12-08-gothic2-d3d12-renderer-design.md` (§6.2 water line).

**Ruling in this plan (deviation from the stage design, correctable):** the stage design wants filmic tonemapping "for the whole frame" now. Until characters, sky and particles move to g2render (1D, 1G, 1H) the game still draws those in LDR on top of g2render's image, so they cannot go through the same HDR tonemap. The tonemap is therefore applied to everything g2render draws (world, objects, water), with a curve tuned near-identity in the midtones so the game-drawn parts still sit naturally next to it; each later step brings its part under the same tonemap. Cost if wrong: a slight contrast difference between g2render's parts and game-drawn characters/sky until 1D/1G.

## Global Constraints

- Target exe: Gothic II NotR 2.6 fix + LAA (checksum 0x008A3EA9); every new offset verified against this exe or by the Task 1 probe. Known from the reference header: zCMaterial matGroup +0x40, texAniMapDelta +0x94 (flag 0x4 at +0x70), wave mode/speed/max amplitude/grid size +0x7C/+0x80/+0x84/+0x88, alpha func +0x74.
- `[Water] Source=engine|stream` (default `stream` until Task 8 acceptance). `stream` = today's behaviour exactly.
- Modern sections never fall back to the game's drawing for single frames (stage design §9): with `[Water] Source=engine`, a frame g2render misses re-presents the last delivered g2render image instead of the stream world.
- Frame rate may dip toward 72 fps at native 1080p during this stage (stage design §3); log g2render GPU time per pass.
- Keep the Gothic look: no oversaturated or glassy-plastic water; murky greens/blues of the original as the base colours.
- Never hang the game; engine reads fault-safe; `G2IPC_VERSION` bump on layout change; every ini key in the README; snapshot = Keypad minus; install only while the game is closed; read both logs before relaunch.
- Copy no GD3D11 code. Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Branch `phase1f` off master; ask before merging.

## Review Focus

1. **Camera crossing the surface** (diving in/out, swimming at the surface line) → no flicker between above and below views; the surface seen from below never vanishes. Test: Task 6 `test_underwater_state_has_hysteresis`.
2. **Water body touching nothing or with no ground under it in view** (open sea to the horizon, depth copy = far plane) → depth absorption and foam clamp; no NaN, no white foam band at the horizon. Test: Task 4 `test_water_depth_far_plane_is_deep_not_foam`.
3. **Water polygons that are not water** (blended non-water materials: glass, ghosts, decals in the world mesh) → only water-group materials move to g2render; other blended materials stay on the stream. Test: Task 2 `test_only_water_materials_extracted`.
4. **Level change / world reload while water is in flight** → water region belongs to its `worldSeq`; no draw with a previous world's water. Test: Task 2 `test_water_region_tied_to_world_seq`.
5. **Deadline miss with `[Water] Source=engine`** → last g2render frame re-presented, never the stream's water for one frame; a run of misses (g2render gone) still falls back after the existing timeout. Test: Task 7 `test_miss_represents_last_frame_in_modern_mode`.

---

### Task 1: What the game's water is (one user session, read-only)

**Files:**
- Create: `src/water_probe.h/.cpp`, `docs/logs/phase1f-water-findings.md`
- Modify: `src/world_extract.cpp` (report every skipped blended material once: name, matGroup, alphaFunc, texture name, flags, texAniMapDelta, wave fields, polygon count, bounds), `src/g2hook.cpp` (`[Debug] WaterProbe`), README
- Test: `tests/test_g2hook.cpp`

**Interfaces:**
- Produces: `struct MaterialWaterInfo { uint32_t matGroup, alphaFunc, flags, waveMode; float waveSpeed, waveMaxAmp, waveGrid; float flow[2]; char texName[64]; }`, `bool ReadMaterialWaterInfo(const void* mat, MaterialWaterInfo* out)` (fault-safe) — used by Task 2.
- Produces: ledger rulings on (a) how water materials are recognised (matGroup value, alpha func, names), (b) flow direction/speed source, (c) how the game knows the camera is under water (sky controller underwater state or `FindFloorWaterCeiling` at 0x550E20) and the underwater fog colour/distance, (d) which stream draws are water (fvf, blend, texture ids).

- [ ] **Step 1: Failing test** — `test_material_water_info_reads_fake_material` (a fake zCMaterial with matGroup 5 at +0x40, alphaFunc 2 at +0x74, flag 0x4 at +0x70 and delta {0.01, -0.02} at +0x94 reads back those values; a null pointer → false).
- [ ] **Step 2: Run** `run_tests.bat`. Expected: FAIL (missing function).
- [ ] **Step 3: Implement** the reader and, with `[Debug] WaterProbe=1`, the per-material log lines at world extraction plus one log line per second with the camera's under-water state and the sky controller's underwater fog values.
- [ ] **Step 4: Run** `run_tests.bat`. Expected: ALL PASSED.
- [ ] **Step 5: Commit, install with WaterProbe=1**, ask for one session: harbour sea, a lake or river, a dive under water; Keypad minus at each; quit.
- [ ] **Step 6: Findings** — write `docs/logs/phase1f-water-findings.md`; ledger rulings (a)-(d).

### Task 2: Water region in the world blob

**Files:**
- Create: `src/water_extract.h/.cpp`
- Modify: `src/ipc/g2ipc.h` (`WaterHeader { uint32_t magic, worldSeq, vtxCount, idxCount, bodyCount; uint64_t vtxOffset, idxOffset, bodyOffset; }`, `WaterVertex { float pos[3]; float uv[2]; }`, `WaterBody { uint32_t texId, firstIndex, indexCount, kind /*0 sea,1 lake,2 river,3 pond*/; float flow[2], waveSpeed, waveAmp; float boundsMin[3], boundsMax[3]; }`; `G2IPC_VERSION` 3), `src/world_extract.cpp` (water materials per ruling (a) go to the water region, other blended materials stay skipped), `src/texture_feed.cpp` (water textures sent)
- Test: `tests/test_g2hook.cpp`, `tests/test_ipc.cpp`

**Interfaces:**
- Consumes: `ReadMaterialWaterInfo` (Task 1).
- Produces: `bool ExtractWater(const WorldSource& src, uint8_t* region, size_t cap, uint32_t worldSeq, WaterHeader* out)`; bodies are connected polygon sets of one material, `kind` from extent and flow (river = flow set; sea = extent > 100 m; pond < 20 m; else lake).

- [ ] **Step 1: Failing tests** — `test_only_water_materials_extracted` (fake world: 2 water polys, 1 blended glass poly, 1 opaque poly → 1 body of 2 triangles), `test_water_bodies_split_by_connectivity` (two separate water quads of one material → 2 bodies), `test_water_region_tied_to_world_seq` (header worldSeq equals the extraction's; written last), `test_ipc` size/offset checks for the new structs.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 3: HDR scene target and filmic tonemap in g2render

**Files:**
- Create: `g2render/post.hlsl`, `g2render/post.cpp/.h`
- Modify: `g2render/world.cpp` (world and vob passes render into an R16G16B16A16_FLOAT scene target; Classic lighting values unchanged), `g2render/main.cpp`, `build_render.bat`, `src/g2hook.cpp` + README (`[Look] Tonemap=filmic|off`, `[Look] Exposure` default 1.0)
- Test: `tests/test_g2render.cpp`

**Interfaces:**
- Produces: `float3 Tonemap(float3 hdr, float exposure)` in `post.hlsl` (filmic, near-identity for 0.05..0.6 input) and its CPU twin `void TonemapRef(const float in[3], float exposure, float out[3])` for tests; `void PostTonemap(ID3D12GraphicsCommandList*, SceneTargets&)`.

- [ ] **Step 1: Failing tests** — `test_tonemap_midtones_near_identity` (inputs 0.1, 0.3, 0.5 → within 4% of input at exposure 1), `test_tonemap_highlights_compress` (input 4.0 → output < 1.0 and > 0.9; monotonic over 0..16), `test_tonemap_off_is_identity_clamped`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** (shader and CPU twin share constants in one header).
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit, install**; one snapshot pair (Keypad minus) at day and night to confirm the world still matches the stream within the midtone tolerance (`tools/imgdiff.py`, mean abs difference ≤ 3/255 outside highlights).

### Task 4: Water surface: waves, colour, refraction, foam, reflections

**Files:**
- Create: `g2render/water.hlsl`, `g2render/water.cpp/.h`
- Modify: `g2render/world.cpp` (after world + vobs: copy scene colour and depth, draw water bodies, before tonemap), `src/world_frame.cpp` (packet carries `waterTime`, fog colour/distance), `src/ipc/g2ipc.h`
- Test: `tests/test_g2render.cpp`

**Interfaces:**
- Consumes: water region (Task 2), scene targets and `PostTonemap` (Task 3).
- Produces: `struct WaveParams { float amp, length, speed; float dir[2]; }`, `void WavesForBody(const WaterBody&, WaveParams out[8], int* n)` (sea: 6–8 Gerstner waves, up to the material's max amplitude or 40 cm; lake 3–4 small; river: ripples moving along `flow`; pond: ripples only), CPU twin `float WaveHeightRef(const WaveParams*, int n, float x, float z, float t)`; `float WaterFoamRef(float waterDepthCm, float crest)`; `float3 AbsorbRef(float3 refracted, float depthCm)`.
- Surface: GPU tessellation (hull/domain or a camera-centred grid projected onto each body), finest within 30 m, displaced by the waves, normals from the analytic wave derivatives plus two scrolling detail normal maps generated at start (no new texture files).
- Colour: refraction from the colour copy offset by the normal, depth absorption toward the original water texture's tint (keeps the Gothic look), Fresnel blend with reflection.
- Reflections: SSR against the scene copy (max 64 steps, fades at screen edges), fallback the fog/sky colour from the packet.
- Foam: from water depth (scene depth − surface depth) < ~60 cm and wave crests (sea only), textured by a generated noise.

- [ ] **Step 1: Failing tests** — `test_waves_sea_bounded_by_material_amp` (max |height| ≤ body amp over a 50 m × 50 m grid at 10 times), `test_waves_river_move_along_flow` (phase advances along `flow`), `test_water_depth_far_plane_is_deep_not_foam` (depth at far plane → foam 0, absorption finite), `test_foam_at_shore` (depth 10 cm → foam > 0.7; depth 300 cm → foam < 0.05 without crest), `test_absorb_deep_darkens_monotonic`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** shader + CPU twins (shared constants header).
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 5: Shore spray

**Files:**
- Create: `g2render/spray.hlsl`, `g2render/spray.cpp/.h`
- Modify: `g2render/water.cpp`
- Test: `tests/test_g2render.cpp`

**Interfaces:**
- Produces: GPU particle pool (8192), spawn compute that samples shore points (water depth < 40 cm where a sea/lake wave crest arrives), `float SpraySpawnChanceRef(float crest, float depthCm, uint32_t kind)` (0 for pond/river, rises with crest height; "occasional": ≤ 1 burst per 2 m of shore per 3 s on the sea), soft-faded sprites drawn before tonemap.

- [ ] **Step 1: Failing tests** — `test_spray_only_where_waves_hit_shore` (deep water or no crest → 0; pond → 0), `test_spray_is_occasional` (simulated 60 s over 20 m of sea shore: bursts between 5 and 20 per 2 m).
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 6: Underwater view

**Files:**
- Modify: `g2render/water.hlsl/.cpp` (surface from below: refraction/total-internal-reflection look, no foam), `g2render/post.hlsl` (underwater absorption + fog + slight distortion before tonemap), `src/world_frame.cpp` + `src/ipc/g2ipc.h` (`underwater` flag and fog values per ruling (c))
- Test: `tests/test_g2hook.cpp`, `tests/test_g2render.cpp`

**Interfaces:**
- Produces: `bool UnderwaterUpdate(UnderwaterState*, bool engineSaysUnder, float camY, float surfaceY)` with hysteresis (switch only when the camera is > 5 cm past the surface or the engine's state agrees for 2 frames).

- [ ] **Step 1: Failing tests** — `test_underwater_state_has_hysteresis` (camera bobbing ±3 cm at the surface for 100 frames → no toggles; going 20 cm under → under within 2 frames), `test_underwater_fog_thickens_with_distance`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 7: Drop the stream's water; late frames re-present the last image

**Files:**
- Modify: `src/world_frame.h/.cpp` (in composited frames with `[Water] Source=engine`, drop stream draws whose texture/material is a water texture per ruling (d); on a deadline miss re-present the previous g2render image while misses in a row < the existing g2render-gone threshold), `src/d3d7/d3d7.cpp`, `src/g2hook.cpp` (`[Water] Source`), README
- Test: `tests/test_g2hook.cpp`, `tests/test_d3d7.cpp`

- [ ] **Step 1: Failing tests** — `test_stream_water_dropped_when_composited` (water texture draw in a composited frame dropped; a glass blended draw kept; with `Source=stream` nothing dropped), `test_miss_represents_last_frame_in_modern_mode` (miss → previous image composited, stream world not drawn; after the gone-threshold → stream as today).
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `run_tests.bat`. Expected: ALL PASSED.
- [ ] **Step 5: Commit, install with `[Water] Source=engine`.**

### Task 8: In-game acceptance (user sessions)

**Files:**
- Create: `docs/phase1f-acceptance.md`, `docs/logs/phase1f-session*.log`
- Modify: `src/g2hook.cpp` (default `[Water] Source=engine` after acceptance), README

- [ ] **Step 1:** Sessions with the user at the harbour sea (day, sunset, night), a river, a pond, swimming and diving, a level change and a save load; Keypad minus wherever it looks wrong; tune wave/foam/colour values from the snapshots and the user's words.
- [ ] **Step 2:** Log check per session: g2render pass times (water, spray, post), composite count, misses; record in `docs/phase1f-acceptance.md`.
- [ ] **Step 3:** Default `[Water] Source=engine`; full `run_tests.bat` → ALL PASSED; commit.
