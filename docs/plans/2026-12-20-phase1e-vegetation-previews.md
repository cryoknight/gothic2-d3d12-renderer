# Phase 1E: faces, wind-animated vegetation, inventory previews and grass clutter — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** g2render draws the last 3D things the game still draws outside water, sky and effects: heads and faces (left over from 1D), wind-animated trees, bushes and grass (with a modern GPU wind instead of the engine's CPU sway), any other draw the engine pre-transforms (WORLD = identity), and the item models shown in the inventory, chest and trade screens; and it adds denser grass clutter around the player.

**Architecture:**
- **Heads** finish the 1D path: the hook builds the head's morph-base mesh once (`MESH_MORPH_BASE`) and writes its current vertex positions into the existing per-frame morph region; g2render's `VSRigid` already draws a head from those positions.
- **Wind vobs:** an identity draw belongs to a vob whose visual the engine swayed on the CPU. The hook sends that vob like a 1C vob, using its real object→world matrix read from the vob plus its wind strength. g2render sways the mesh in `vobs.hlsl`: height-weighted, gusting, with the base fixed.
- **Previews:** g2render renders each preview into a cell of a shared preview atlas. The D3D7 path replaces the preview's draws with one textured quad at the same place in the 2D order, one frame behind, and falls back to the game's own draws whenever the cell is not ready.
- **Clutter:** clutter is g2render-only. Grass instances are scattered on world triangles whose material is marked as clutter ground, using the world's own grass meshes as prototypes, swayed by the same wind.

**Tech Stack:** C++17, MSVC x86 (g2hook) / x64 (g2render), D3D12, HLSL 5.0, Python 3 tools; tests `test_g2hook`, `test_rd`, `test_d3d7`, `test_ipc`, `test_g2render` via `run_tests.bat`.

**Spec:** `docs/2026-12-16-full-takeover-design.md` (§2 step 1E, §3, §8, §9) on top of `docs/2026-12-08-gothic2-d3d12-renderer-design.md`; heads are 1D's deliverable (§2 row 1D), carried over.

## Global Constraints

- Target exe: Gothic II NotR 2.6 fix + LAA (checksum 0x008A3EA9). Reference offsets (values only, verify in Task 1):
  - zCVob windAniMode 0xD4, windAniModeStrength 0xD8, visual 0xC8, flags 0x104;
  - zCMorphMesh proto 0x34, morphMesh 0x38;
  - morph head Render is zCMorphMesh vtable 0x8324D4 slot 4 = 0x5A6370.

  Every hook checks the RTTI name and the slot's current target before patching.
- Ini switches, each in the README:
  - `[Vegetation] Source=engine|stream` (wind vobs and other identity draws);
  - `[Previews] Source=engine|stream`;
  - `[Clutter] Enable=0|1`, `Density` (instances per m², default 6), `Radius` (m, default 25), `Materials` (comma-separated name parts, default `GRASS,WIESE,MOOS,WALDBODEN,FOREST`).

  Defaults stay `stream` and `Enable=0` until Task 8 acceptance, then `engine` and `1`. Heads follow `[Models] Source`. `stream` means today's behaviour exactly.
- Looks:
  - heads and previews look identical to the stream (Classic lighting, same textures);
  - wind is modern (stage design §2): smooth, gusting, base fixed, no popping;
  - clutter is visual only (no collision).
- Frame rate: 1E must hold today's 144 fps at native 1080p (stage design §8). The clutter budget is ≤ 1.0 ms g2render GPU time at the default density.
- Fallback: anything g2render cannot draw this frame is drawn by the stream, whole; nothing is ever drawn by both or by neither.
- Process rules:
  - never hang the game; engine reads are fault-safe (`__try`);
  - bump `G2IPC_VERSION` (now 5) on any layout change;
  - snapshot key = Keypad minus;
  - install only while the game is closed; read both logs before a relaunch;
  - copy no GD3D11 code;
  - commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`;
  - work on branch `phase1e` off `master`; ask before merging.

## Review Focus

1. **A preview the first frame it appears** (opening the inventory, scrolling, a new item in a chest) → the game draws it until its atlas cell has been rendered once; the cell is never shown empty. Test: Task 6 `test_preview_without_rendered_cell_left_to_stream`.
2. **A preview larger than a cell** (a zoomed or large item view) → stays on the stream whole. Test: Task 6 `test_preview_larger_than_cell_left_to_stream`.
3. **An identity draw whose vob world or mesh cannot be read** (a vob deleted mid-frame, an unsent mesh) → the stream keeps drawing it; never both. Test: Task 3 `test_identity_draw_without_vob_world_left_to_stream`.
4. **Level change or savegame load** → clutter ground, clutter prototypes and preview cells belong to the world they were built for; nothing from the old world is drawn. Test: Task 7 `test_clutter_rebuilt_for_new_world`.
5. **Many talking heads at once** (crowd, cutscene) → a head whose morph positions don't fit the per-frame morph budget stays on the stream for that frame while its body stays with g2render. Test: Task 2 `test_morph_budget_overflow_leaves_head_to_stream`.

---

### Task 1: What heads, wind vobs and previews are (one user session, read-only)

**Files:**
- Modify: `src/model_probe.cpp` (head logging), `src/vob_frame.cpp` (identity-draw logging), `src/d3d7/d3d7.cpp` (preview-draw logging), `src/g2hook.cpp` (`[Debug] Probe1E=1`), README
- Create: `docs/logs/phase1e-findings.md`
- Test: `tests/test_g2hook.cpp`

**Interfaces:**
- Produces: `bool ReadVobWind(const void* vob, uint32_t* mode, float* strength)` (fault-safe; vob+0xD4 / +0xD8; null → false). Used by Task 3.
- Produces: ledger rulings on:
  - (a) the identity draw's vertex space (camera or world) and that its vertex count matches the vob's ProgMesh;
  - (b) the windAniMode and strength values seen, and the engine's largest sway in cm, which sets `kWindAmp`;
  - (c) the head morph ProgMesh: where the current positions live, whether they change every frame while talking, and their count per head;
  - (d) where a head's per-NPC face texture comes from (texAniState on the morph mesh or the material);
  - (e) how a preview is drawn: its world pass (`WorldFrameInWorldBsp` false), viewport rect, projection, depth clear, and largest size at 1920x1080;
  - (f) a list of any other identity draws that are not vobs with wind.

- [ ] **Step 1: Failing test** — `test_vob_wind_reads_fake_vob`: a fake vob with mode 2 at 0xD4 and strength 0.75 at 0xD8 gives (2, 0.75); null gives false.
- [ ] **Step 2: Run** `run_tests.bat`. Expected: FAIL.
- [ ] **Step 3: Implement** the reader. With `Probe1E=1`, log the following, once per distinct visual name, ≤ 200 lines:
  - every identity draw: vob, visual name, wind mode and strength, vertex count, its first 3 transformed vertices next to the vob's world position;
  - every head render: posList pointer, vertex count, a position checksum per frame for 60 frames;
  - every non-world-pass draw: viewport, PROJECTION, fvf, visual name.
- [ ] **Step 4: Run** `run_tests.bat`. Expected: ALL PASSED.
- [ ] **Step 5: Commit, install with `Probe1E=1`**, and ask the user for one session:
  1. stand among trees and grass in wind;
  2. talk to an NPC;
  3. open the inventory, a chest and a trader;
  4. press Keypad minus at each, then quit.
- [ ] **Step 6: Findings** — write `docs/logs/phase1e-findings.md`, add ledger rulings (a)–(f), and set `kWindAmp` from (b).

### Task 2: Heads and faces

**Files:**
- Modify: `src/model_mesh.h/.cpp` (`BuildMorphBase`), `src/vob_mesh.cpp` (ring writer for `MESH_MORPH_BASE`), `src/model_frame.cpp` (morph positions into the packet), `src/model_probe.cpp` (head texture swap, head draws marked), `src/world_frame.cpp` (head draws dropped)
- Test: `tests/test_g2hook.cpp`, `tests/test_rd.cpp`

**Interfaces:**
- Consumes: rulings (c), (d); 1D's `ModelMeshSet.morph/morphNode`, `ModelInstance.morph/morphNode/firstMorphVert/morphVertCount`, `kG2MaxMorphVerts` = 65536.
- Produces:
  - `bool BuildMorphBase(const void* morphMesh, std::vector<MeshVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs)`;
  - `uint32_t ModelFrameMorphPositions(const void* model, const float* pos, uint32_t count)`: copies this frame's head positions and returns 0 when the budget is full.

- [ ] **Step 1: Failing tests:**
  - `test_morph_base_from_fake_morph_mesh`: 4 positions, 2 triangles, 1 sub; uvs as given, indices 0..3.
  - `test_morph_positions_reach_the_instance`: a model with a head of 4 positions gives `morphVertCount == 4`, and the positions appear in the packet at `firstMorphVert`.
  - `test_morph_budget_overflow_leaves_head_to_stream`: with 65534 positions used, a 4-position head gives `morph == 0`; the body stays covered and the head surface is not dropped.
  - `test_head_texture_variant_swapped`: a head material shown with texture B instead of prototype A puts {A, B} in `texRemap`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - Fill `set.morph` in `ModelFeedEnsure` from the head node's visual when its RTTI is `zCMorphMesh`.
  - Copy positions in `RecordModel` after the head's positions are current (ruling c).
  - Add the face texture to the swap list (ruling d).
  - Head draws drop through the existing surface rule.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 3: Wind vobs and other identity draws to g2render

**Files:**
- Modify:
  - `src/ipc/g2ipc.h`: `VobInstance.pad` becomes `float wind` (0 = no sway; `G2IPC_VERSION` 6); `MeshHeader` gains `float minY, maxY` (object-space height range, set by the hook when building a static mesh);
  - `src/vob_frame.h/.cpp`: identity draws accepted when `[Vegetation] Source=engine`;
  - `src/g2hook.cpp`, README
- Test: `tests/test_g2hook.cpp`, `tests/test_rd.cpp`, `tests/test_ipc.cpp`

**Interfaces:**
- Consumes: `ReadVobWind`, `ReadVobWorld(const void* vob, float world[16])` (1D), rulings (a), (f).
- Produces: `void VobFrameEnableVegetation(bool on)`. An identity `VobDraw` with a readable vob world becomes a `VobInstance` with `world` = the vob's object→world matrix and `wind` = strength (0 for mode 0). Its stream draws are covered and dropped exactly like 1C vobs.

- [ ] **Step 1: Failing tests:**
  - `test_identity_draw_becomes_wind_instance`: an identity draw of a vob with world translation (100, 0, 50) and strength 0.5 gives an instance whose world matrix equals the vob's and `wind == 0.5`.
  - `test_identity_draw_without_vob_world_left_to_stream`: a vob whose world is unreadable gives no instance, and the draw is not dropped.
  - `test_vegetation_stream_switch`: with `Source=stream`, identity draws stay on the stream exactly as before.
  - `test_ipc`: `sizeof(VobInstance)` is unchanged and `G2IPC_VERSION == 6`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.** For a non-vob identity draw (ruling f), either it stays on the stream or a ruling decides it.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 4: Modern wind in g2render

**Files:**
- Modify: `g2render/vobs.hlsl` (sway), `g2render/world.cpp` (per-mesh height range into the instance constants, wind time and gust constants per frame)
- Create: `g2render/wind.h` (CPU mirror of the shader function for tests)
- Test: `tests/test_g2render.cpp`

**Interfaces:**
- Produces: `float3 WindOffset(float3 objPos, float minY, float maxY, float strength, float3 vobWorldPos, float time)`, in HLSL and mirrored in C++ as `g2r::WindOffset`. The amplitude follows this sketch:
  ```
  h = saturate((objPos.y - minY) / max(maxY - minY, 1));
  phase = dot(vobWorldPos.xz, float2(0.0021, 0.0017));
  gust = 0.6 + 0.4 * sin(time * 0.37 + phase * 0.5);
  sway = gust * (0.65 * sin(time * 1.3 + phase) + 0.35 * sin(time * 3.1 + 1.7 * phase));
  offset = kWindDir * (kWindAmp * strength * h * h * sway);
  ```
  `kWindDir` = normalize(1, 0, 0.4); `kWindAmp` comes from ruling (b). Plus a small vertical drop `-0.15 * |offset|`, so bending stays about the length of the plant.

- [ ] **Step 1: Failing tests:**
  - `test_wind_base_fixed`: h = 0 gives offset 0.
  - `test_wind_top_bounded`: h = 1 over 200 time samples gives |offset| ≤ `kWindAmp * strength` and > 0.
  - `test_wind_smooth`: consecutive samples 1/144 s apart differ by ≤ 2% of `kWindAmp`.
  - `test_wind_zero_strength_still`: strength 0 gives offset 0.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** in the shader and the mirror. Sway the normal with the same bend so lighting follows.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 5: Preview atlas in g2render

**Files:**
- Modify:
  - `src/ipc/g2ipc.h`: the packet gains `previewCount` and a `PreviewInstance[kG2MaxPreviews]` region, where `kG2MaxPreviews = 256` and `PreviewInstance { uint32_t meshId, cell, ambient, numLights; float objToView[16]; float proj[16]; VobLight lights[kG2MaxVobLights]; }`;
  - `src/d3d7/ddraw7.cpp`: creates the shared atlas `Local\g2r_<pid>_g<gen>_preview`, 2048x2048 R8G8B8A8, with 16x16 cells of 128 px, beside the color/depth targets;
  - `g2render/world.cpp`, `g2render/world.h`: opens the atlas and renders the previews.
- Test: `tests/test_g2render.cpp`, `tests/test_ipc.cpp`

**Interfaces:**
- Produces: `void RenderPreviews(ID3D12GraphicsCommandList* cl, const PreviewInstance* p, uint32_t n)`, which clears each used cell to (0,0,0,0) and draws into it premultiplied, with the cell's own depth.
- Produces: the cell rule: cell `c` covers pixels (`(c % 16) * 128`, `(c / 16) * 128`, 128, 128).

- [ ] **Step 1: Failing tests:**
  - `test_preview_cell_rect`: cell 17 is (128, 128, 128, 128).
  - `test_preview_renders_into_its_cell`: a quad mesh rendered into cell 3 leaves cell 3's centre opaque and cells 2 and 4 at alpha 0.
  - `test_ipc`: the region sizes and `G2IPC_VERSION` match.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.** The `proj` the hook sends is already remapped to the cell (Task 6), so g2render uses it as given.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 6: Previews replaced by an atlas quad

**Files:**
- Create: `src/preview_frame.h/.cpp`
- Modify: `src/d3d7/d3d7.cpp` (preview draws checked, quad drawn), `src/world_frame.cpp` (previews packed into the packet), `src/g2hook.cpp`, README
- Test: `tests/test_rd.cpp`, `tests/test_d3d7.cpp`

**Interfaces:**
- Consumes: ruling (e); the `PreviewInstance` layout and cell rule from Task 5.
- Produces:
  - `bool PreviewFrameNote(const VobDraw& d, const float proj[16], const RECT& viewport)`: records a non-world-pass static-mesh draw and gives it a cell keyed by (vob, visual); returns whether this draw should be replaced now.
  - `bool PreviewFrameReplace(const void* vob, const void* visual, uint32_t* cell, RECT* rect)`: true only if that cell was rendered in the last delivered packet.
  - `uint32_t PreviewFrameCommit(PreviewInstance* slot, uint32_t cap)`.

  The projection is remapped so the viewport maps onto the cell: scale by viewport/128 and offset to the cell.
- [ ] **Step 1: Failing tests:**
  - `test_preview_without_rendered_cell_left_to_stream`: the first frame gives no replace, and the draws are not dropped.
  - `test_preview_replaced_after_cell_rendered`: in the next frame the first draw becomes one quad at the viewport rect, its UVs are the cell's, and the other draws of the same preview are dropped.
  - `test_preview_larger_than_cell_left_to_stream`: a 200x90 viewport is never recorded.
  - `test_preview_cells_freed_when_unused`: a preview absent for 2 frames frees its cell.
  - `test_previews_stream_switch`: with `Source=stream`, nothing changes.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - The quad uses premultiplied blend (ONE, INVSRCALPHA), z disabled, and is drawn at the position of the preview's first draw, so the 2D order is kept.
  - Previews whose visual isn't a static mesh (models) stay on the stream.
  - Snapshot `#vob` rows get drawn-by `g2render-preview`.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 7: Grass clutter

**Files:**
- Modify:
  - `src/ipc/g2ipc.h`: `WorldMaterial` gains `uint32_t clutter` (0 none, 1 ground for grass); the packet header gains `uint32_t clutterMesh[4]`;
  - `src/world_extract.cpp`: `Materials` list matched against material and texture names, case-insensitive substring;
  - `src/vob_frame.cpp`: the first 4 distinct static vob visuals whose name contains `GRASS` become clutter prototypes for the world;
  - `g2render/world.cpp`;
  - `src/g2hook.cpp`, README.
- Create: `g2render/clutter.h/.cpp`
- Test: `tests/test_g2hook.cpp`, `tests/test_g2render.cpp`

**Interfaces:**
- Produces:
  - `void ClutterBuild(const WorldVertex* v, const uint32_t* idx, const WorldGroup* groups, uint32_t groupCount, const WorldMaterial* mats, uint32_t worldSeq)`: indexes clutter triangles with normal.y ≥ 0.7 in 8 m cells.
  - `uint32_t ClutterGather(const float camPos[3], float radius, float density, ClutterInstance* out, uint32_t cap)`: area-weighted points hashed from (cell, triangle, i), so they don't move between frames; random yaw and scale 0.8–1.2; light from the triangle's interpolated vertex colour; prototype = hash % the number of prototypes; fades by scale over the last 20% of the radius.
- Draws use the vob pipeline with wind strength 0.5.

- [ ] **Step 1: Failing tests:**
  - `test_clutter_material_flag_from_names`: a material `NW_GROUND_GRASS_01` gives clutter 1; `NW_CITY_WALL` gives 0.
  - `test_clutter_points_stable`: two gathers from cameras 1 m apart return the same points inside the overlap.
  - `test_clutter_density`: a flat 20 m x 20 m clutter quad at density 6 within the radius gives 2400 ± 5%.
  - `test_clutter_skips_steep_and_other_ground`: a wall and a non-clutter floor give 0.
  - `test_clutter_rebuilt_for_new_world`: after `ClutterBuild` for world 2, a gather gives no points from world 1's triangles.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.** Gather on the CPU in g2render once per camera move of more than 2 m, into an upload buffer; draw instanced. Log the instance count and GPU time once per 3600 frames.
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 8: In-game acceptance (user sessions)

**Files:**
- Modify: `src/g2hook.cpp` and README defaults (`[Vegetation] Source=engine`, `[Previews] Source=engine`, `[Clutter] Enable=1`) after acceptance
- Create: `docs/phase1e-acceptance.md`

- [ ] **Step 1: Install** with all switches on in `system\gothic_d3d12.ini`.
- [ ] **Step 2: Sessions.** The user checks:
  - talking NPCs and the hero's face, against the stream;
  - trees, bushes and grass swaying smoothly (no snapping when walking up to them);
  - inventory, chest and trade screens: items look identical, rotate, never vanish or blink, including when scrolling;
  - clutter: it looks like Gothic, doesn't pop, and the frame rate holds at 144 fps;
  - level change and save load.

  The user presses Keypad minus where anything looks wrong. Read the logs after each session and fix by TDD.
- [ ] **Step 3: Defaults** to engine/on, then commit.
- [ ] **Step 4: Write** `docs/phase1e-acceptance.md` and keep the session logs in `docs/logs/phase1e-*.log`.
- [ ] **Step 5: Final whole-branch review** (fresh reviewer, most capable model), one fix pass, then ask the user before merging.
