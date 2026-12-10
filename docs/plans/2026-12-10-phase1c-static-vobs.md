# Phase 1C: static-mesh vobs from engine data, drawn by g2render.exe — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every vob whose visual is a static mesh (`zCProgMeshProto`, `.3DS`: rocks, trees, furniture, building parts, items on the ground, mobs) is read from the engine, sent to g2render once per mesh plus one instance per vob per frame, drawn there with Classic lighting into the world targets, and the game's own draws of those vobs are dropped — the next step of the user's goal that g2render takes over all rendering.

**Architecture:** Builds on Phase 1B (shared section, FramePacket, world targets, fence protocol, stream fallback). Meshes go into a new mesh region of the static blob, keyed by the visual pointer, written once per world. Instances go into a per-frame instance region (one slot per packet). The packet's world draw becomes "world + vobs": g2render draws the static world, then the instances, into the same targets before the DLL composites. The engine still walks its own scene (its culling decides which vobs it draws); the DLL marks which stream draws belong to a static-mesh visual render and drops exactly those in composited frames. Skinned models (NPCs, animals), morph meshes, particles, decals, sky and UI stay on the stream (Phases 1D/1E).

**Tech Stack:** C++17, MSVC x86 (g2hook) and x64 (g2render), D3D12, Python 3 tools; tests: `test_g2hook`, `test_rd`, `test_d3d7`, `test_ipc`, `test_g2render` via `run_tests.bat`.

**Spec:** `docs/2026-12-08-gothic2-d3d12-renderer-design.md` (§6.1 vob registry, visuals; §6.2 scene mirror; §7 Phase 1 row: "world, vobs and characters from engine data with Classic lighting"). Phase 1B acceptance: `docs/phase1b-acceptance.md`.

**Deviation from spec (ruled here):** §6.1 wants the full vob list drawn regardless of the engine's culling. In 1C g2render draws the vobs the engine itself renders this frame (instances are collected at the engine's visual-render call), because Classic lighting needs the engine's per-vob light set, which exists only for rendered vobs. The full-scene list arrives with RT lighting (Phase 3), where lights come from the light registry instead. Cost if wrong: none visible (the engine's set is what the player sees today).

## Global Constraints

- Target exe: Gothic II NotR 2.6 fix + LAA (checksum 0x008A3EA9); every new address/offset verified against this exe (`tools/verify_addresses.py`, prologues in `src/g2_prologues.h`) or by a logged probe in Task 1.
- Classic mode must always work: `[Vobs] Source=stream` keeps Phase 1B behaviour; `engine` (default after Task 6 acceptance) makes g2render draw static-mesh vobs. Any frame g2render misses falls back to the stream for world and vobs together (one composite, one decision).
- Never hang the game: no unbounded waits; engine reads fault-safe (`__try`); a visual whose layout reads implausibly is skipped (stays on the stream) and counted once in the log.
- `ControlBlock`/`FramePacket` layout changes bump `G2IPC_VERSION`; both sides refuse a mismatch.
- New ini keys go in README until the F10 menu (Phase 2).
- The user drives the game: never send input or steal focus; install only while `Gothic2.exe` is closed; read `system\gothic_d3d12.log` and `g2render.log` before a relaunch; snapshot pairs with Ctrl+Shift+F12 (`<stem>-engine/-stream.bmp`, `-light.csv`), compared with `tools/imgdiff.py`.
- Copy no GD3D11 code (values only). Drakan/KotOR code is the user's and may be copied.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Branch `phase1c` off master; ask before merging.

## Review Focus

1. **Vob removed or its visual changed while g2render still holds the mesh** (item picked up, door/chest mob state change, level change) → instances reference only meshes sent for the current world; a freed visual pointer is never read after removal, and an id reused by a new visual gets its new mesh. Test: Task 2 `test_mesh_id_reused_after_world_change_resends`, Task 3 `test_instances_only_for_current_world_meshes`.
2. **Vob drawn by the stream in parts** (a mesh with several submeshes, some alpha-blended like glass or leaves) → blended submeshes stay on the stream, opaque/alpha-tested ones move; never both copies of one submesh. Test: Task 5 `test_only_covered_submesh_draws_dropped`.
3. **Instance overflow** (more rendered vobs than the instance slot holds) → the frame falls back to the stream for vobs, logged once; never a partial vob set with the rest dropped. Test: Task 3 `test_instance_overflow_falls_back`.
4. **Vob lighting differs from the stream** (torch-lit vobs, interiors, night) → Classic lighting from the engine's own per-draw light set and ambient, so the pair matches; snapshot pairs in Task 6 at day, night and an interior. Test: Task 4 `test_vob_lighting_matches_fixed_function`.
5. **Visual-render hook re-entry** (a vob whose visual renders other visuals, held items, nested models) → the "current static visual" marker is a stack, so draws are attributed to the innermost visual. Test: Task 1 `test_visual_marker_nests`.

---

### Task 1: What a static-mesh visual holds and how the engine draws and lights it (one user session)

**Files:**
- Create: `src/vob_probe.h/.cpp` (hook of the visual render virtual for `.3DS` visuals; mesh layout dump; per-draw light capture into the snapshot CSV), `tools/vobmesh_dump.py` (reads `system\gothic_d3d12_vobmesh.bin`: counts, plausibility, OBJ export of one mesh), `docs/logs/phase1c-vob-findings.md`
- Modify: `src/g2_addresses.h` (zCProgMeshProto offsets from the reference header: positions 0x34, normals 0x3C, submeshes 0xA4, count 0xA8; zCVisual vtable slot of GetFileExtension 17), `src/d3d7/d3d7.cpp` (SetLight/LightEnable/SetMaterial/AMBIENT already tracked by Phase 1A: expose the current state for the dump), `src/draw_origin.cpp` (phase marker "StaticVisual" from the hook), `build.bat`, `build_test.bat`, README
- Test: `tests/test_g2hook.cpp`, `tests/test_tools.py`

**Interfaces:**
- Produces: `struct ProgMeshView { uint32_t numPos; const float* pos; const float* nrm; uint32_t numSub; struct Sub { uintptr_t material; uint32_t numTri; const uint16_t* tri /*3 wedge ids*/; uint32_t numWedge; const uint8_t* wedge; uint32_t wedgeStride; } sub[32]; }` read by `bool ReadProgMesh(const void* visual, ProgMeshView* out)` (fault-safe, validates every index), used by Task 2. zCSubMesh layout hypothesis (ZenGin MRM format, to be confirmed by the dump): material +0x00, triangle list {ptr,count} +0x04 (3× uint16 wedge ids, 6 bytes each), wedge list {ptr,count} +0x0C (normal float3, uv float2, uint16 position index; stride 24), sizeof zCSubMesh 0x58.
- Produces: `void VisualMarkerPush(const void* vob, const void* visual)`, `VisualMarkerPop()`, `const void* CurrentStaticVisual()`, `const void* CurrentStaticVob()` — used by Tasks 3 and 5.
- Produces: the ruling (ledger + findings) on (a) the visual render vtable slot and the render-context offset of the vob pointer, (b) the confirmed zCSubMesh layout, (c) how a static vob is lit in Classic mode (LIGHTING on, AMBIENT, material, which lights and their D3DLIGHT7 fields), (d) which stream draws come from inside the marker (fvf, blend) — consumed by Tasks 2-5.

- [ ] **Step 1: Failing tests** — `test_visual_marker_nests` (push A, push B, current = B; pop → A; pop → none), `test_progmesh_reads_fake_mesh` (a fake zCProgMeshProto with 4 positions, 1 submesh of 2 triangles / 4 wedges reads back positions, uvs and wedge→position mapping; a triangle referencing wedge 9 of 4 → false), `tests/test_tools.py::VobMeshDumpTests.test_reads_header_and_mesh`.
- [ ] **Step 2: Run, expect FAIL** — `run_tests.bat` → missing functions.
- [ ] **Step 3: Implement** with `[Debug] VobProbe=1`: hook (vtable patch on the first `.3DS` visual seen through the world's vob set) the render virtual (hypothesis: slot 4, `Render(zTRenderContext&)`; log the first context dwords that equal a registered vob pointer to find the vob offset); `ReadProgMesh`; at the first published world, dump up to 300 distinct `.3DS` visuals to `gothic_d3d12_vobmesh.bin` (header `G2VM` v1); in the snapshot stream frame, write `#vob` rows (vob, visual, fvf, blend, alphatest, LIGHTING, AMBIENT, material diffuse/ambient, each enabled light's type/diffuse/position/range/attenuation, WORLD matrix row 3) to the `-light.csv`.
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit, install with VobProbe=1**, ask for one session: outdoors by day, a house interior, one snapshot pair in each, quit.
- [ ] **Step 6: Findings** — `python -I tools/vobmesh_dump.py system/gothic_d3d12_vobmesh.bin --summary --obj build/vob0.obj`; write `docs/logs/phase1c-vob-findings.md`; ledger rulings (a)-(d).
  Expected: positions within ±5000 units of 0, |normal| ≈ 1, uv mostly in [-4, 4], every wedge's position index < numPos; static vob draws are fvf 0x112 with LIGHTING 1 inside the marker.

### Task 2: Mesh extraction into the blob

**Files:**
- Create: `src/vob_mesh.h/.cpp` (ProgMeshView → `MeshRecord`), `tests` additions
- Modify: `src/ipc/g2ipc.h` (`MeshHeader { meshId, vtxCount, idxCount, subCount }`, `MeshVertex { float pos[3]; float nrm[3]; float uv[2]; }`, `MeshSub { uint32_t texId, alphaMode, firstIndex, indexCount; }`; a mesh ring in the blob between the texture ring and the world region, same record rules as the texture ring; `G2IPC_VERSION` 2), `src/texture_feed.cpp` (track mesh textures), `src/world_extract.cpp` (region offsets)

**Interfaces:**
- Consumes: `ReadProgMesh`, `ReadMatInfo` (Phase 1B material → `WorldMaterial` rules incl. blended = skipped submesh).
- Produces: `uint32_t MeshFeedRequest(const void* visual)` (returns meshId = visual pointer, 0 if unreadable; queues the record once per world), `void MeshFeedFlush()` (after Present), `void MeshFeedReset()` (new world: forget sent ids).

- [ ] **Step 1: Failing tests** — `test_mesh_record_from_fake_progmesh` (wedges become vertices, triangles indices, one MeshSub per non-blended submesh with its texId), `test_mesh_sent_once_per_world`, `test_mesh_id_reused_after_world_change_resends`, and in `test_g2render` `test_mesh_ring_loads_mesh` (g2render consumes a record; `HasMesh(id)`).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement** the record writer, ring and g2render's consumer (`g2r::ConsumeMeshes`, VB/IB per mesh, released like textures when a new world loads and the mesh is unused).
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat`.
- [ ] **Step 5: Commit.**

### Task 3: Instances per frame

**Files:**
- Create: `src/vob_frame.h/.cpp`
- Modify: `src/ipc/g2ipc.h` (`VobInstance { uint32_t meshId; float world[12] /*3x4 object->world*/; uint32_t ambient; uint32_t numLights; VobLight lights[4]; }` with `VobLight { uint32_t type, diffuse; float pos[3], range, att[3]; }`; an instance region after the packets: 3 slots × `[Vobs] MaxInstances` (default 8192); `FramePacket.instanceCount`, `instanceSlot`), `src/world_frame.cpp` (the packet goes out at the first world draw as today; instances collected during the previous frame's bsp render are sent with it — one frame of latency is ruled acceptable because vobs move slowly and the camera matrix is still the current frame's), `src/d3d7/d3d7.cpp`

**Interfaces:**
- Consumes: `CurrentStaticVob/Visual`, `MeshFeedRequest`, the d3d7 light state.
- Produces: `void VobFrameNote(const VobDraw&)` (called for each 0x112 draw inside the marker: records the instance once per vob with its ambient/lights), `uint32_t VobFrameCommit(VobInstance* slot, uint32_t cap)` (returns count, or `UINT32_MAX` on overflow).

- [ ] **Step 1: Failing tests** — `test_one_instance_per_vob_per_frame` (three draws of one vob's submeshes → one instance), `test_instance_world_matrix_from_vob` (object→world from `Vob_TrafoObjToWorld`, not the draw's WORLD*VIEW), `test_instance_overflow_falls_back` (cap 2, 3 vobs → overflow; the packet's vob part is off and the stream keeps the vob draws), `test_instances_only_for_current_world_meshes`.
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.** Latency ruling as above; if Task 1 shows the marker is entered before the first world draw of the frame, send the current frame's instances instead and ledger it.
- [ ] **Step 4: Run, expect PASS.**
- [ ] **Step 5: Commit.**

### Task 4: g2render draws the instances with Classic lighting

**Files:**
- Create: `g2render/vobs.hlsl`, `g2render/vobs.cpp`
- Modify: `g2render/world.cpp` (after the world: instanced draws per mesh submesh, same targets, alpha test at the packet's alphaRef, fog), `build_render.bat`

**Interfaces:**
- Consumes: instance region slot named by the packet, mesh cache, texture cache.
- Produces: `bool g2r::DrawVobs(const FramePacket&, const VobInstance*, uint32_t n)`.
- Lighting (D3D7 fixed function, per vertex, as the engine sets it — exact form confirmed by Task 1): `colour = saturate(ambient * matAmbient + Σ lights diffuse * matDiffuse * max(0, N·L) * atten(d))`, `atten = 1 / (a0 + a1 d + a2 d²)` within range, 0 outside; then × texture.

- [ ] **Step 1: Failing tests** (`test_g2render`): `test_vob_instance_drawn_at_world_matrix` (a cube mesh at a translated matrix covers the expected pixels with the right depth), `test_vob_lighting_matches_fixed_function` (one point light at known position/attenuation: centre pixel within 2 of the formula), `test_vob_alpha_test_uses_reference`, `test_vobs_occluded_by_world_depth`.
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, expect PASS.**
- [ ] **Step 5: Commit.**

### Task 5: Drop the stream's copies

**Files:**
- Modify: `src/world_frame.h/.cpp` (`WorldDrawInfo.staticVisual`; drop a 0x112 draw inside the marker when this frame composited vobs and its submesh was sent), `src/d3d7/d3d7.cpp`, `src/g2hook.cpp` (`[Vobs] Source`), README

**Interfaces:**
- Consumes: Task 3 frame state (`VobFrameCovered(visual, texture)`).

- [ ] **Step 1: Failing tests** (`test_rd`): `test_static_vob_draws_dropped_when_composited`, `test_only_covered_submesh_draws_dropped` (a blended submesh draw of the same vob stays), `test_vob_draws_kept_on_fallback_frame`, `test_model_draws_never_dropped` (0x112 outside the marker stays).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, expect PASS.**
- [ ] **Step 5: Commit, install with `[Vobs] Source=engine`.**

### Task 6: In-game acceptance (user sessions)

**Files:**
- Create: `docs/phase1c-acceptance.md`, `docs/logs/phase1c-session*.log`
- Modify: `src/g2hook.cpp` (default `[Vobs] Source=engine` only after acceptance), README

- [ ] **Step 1:** Snapshot pairs: outdoor day (trees, rocks), night, a house interior (furniture, torches), the harbour (crates, boats), an item on the ground. `imgdiff` per pair; findings fixed RED→GREEN.
- [ ] **Step 2:** Checks: pick up an item, open a door/chest, level change and back, save load, ~10 min play: no fallback beyond the expected, g2render under the deadline.
- [ ] **Step 3:** Default `[Vobs] Source=engine`; acceptance doc; commit.
