# Phase 1D: characters and animals drawn by g2render — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every skeletal model the engine renders (the hero, NPCs, animals, monsters) is drawn by g2render, identical to the game: skinned body and armour meshes skinned on the GPU from per-frame bone matrices (approach A1), heads and faces from morph meshes, rigid meshes hung on bones (helmets, held and sheathed weapons, torches), with Classic lighting; the stream's model draws are dropped in composited frames.

**Architecture:** zCModel::Render (zCModel vtable 0x83234C slot 4 = 0x57A4E0) is hooked. For each model rendered in a frame the DLL sends, once per mesh, the soft-skin meshes in bind form (per vertex up to 4 node weights with the node-local positions the engine stores) and rigid node meshes through the existing mesh ring; every frame it writes a model instance (world matrix, fatness, scale, lights like a 1C vob) plus that model's node matrices into a new per-frame model region, and the current morph-mesh vertex positions of visible heads. g2render skins in the vertex shader from a structured buffer of node matrices. Models within 30 m of the player are kept known with their last node matrices for 2 s after the engine stops rendering them (stage design §9 call; nothing is drawn off-screen in 1D). The 1F plan's HDR scene and tonemap (its Tasks 1–3) are already in: models render into the HDR scene like the world.

**Tech Stack:** C++17, MSVC x86 (g2hook) / x64 (g2render), D3D12, HLSL 5.0, Python 3 tools; tests `test_g2hook`, `test_rd`, `test_d3d7`, `test_ipc`, `test_g2render` via `run_tests.bat`.

**Spec:** `docs/2026-12-16-full-takeover-design.md` (§2 step 1D, §8, §9) on top of `docs/2026-12-08-gothic2-d3d12-renderer-design.md`.

## Global Constraints

- Target exe: Gothic II NotR 2.6 fix + LAA (checksum 0x008A3EA9). Known from the exe's RTTI (2026-12-16): zCModel vtable 0x83234C, slot 4 Render 0x57A4E0; zCMorphMesh vtable 0x8324D4, slot 4 Render 0x5A6370; zCMeshSoftSkin vtable 0x832964, slot 4 = zCProgMeshProto::Render 0x5C9470 (shared with static meshes). Every hook checks its vtable's RTTI name and the slot's current target before patching, as `VobProbeInstall` does.
- Reference offsets (values only, verify in Task 1): zCModel homeVob 0x60, nodeList 0x70, meshSoftSkinList 0x7C, attachedVobList 0x98, fatness 0x128, scale 0x12C, distanceToCamera 0x120; zCMeshSoftSkin vertWeightStream 0xFC; zCMorphMesh morphMesh 0x38, proto 0x34, aniChannels 0x6C (count = third dword); CalcVertexPositions 0x5A6480.
- `[Models] Source=engine|stream` (default `stream` until Task 8 acceptance). `stream` = today's behaviour exactly.
- Look identical to the stream at acceptance (Classic lighting, same textures, same alpha test); any visible difference is a bug unless ruled.
- Never hang the game; engine reads fault-safe (`__try`); `G2IPC_VERSION` bump on layout change; every ini key in the README; snapshot = Keypad minus; install only while the game is closed; read both logs before relaunch.
- Copy no GD3D11 code. Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Branch `phase1d` off `phase1f` (it carries the HDR scene); ask before merging.

## Review Focus

1. **More models than the per-frame budget** (town square, crowded tavern: 60+ NPCs) → models beyond the budget stay on the stream for that frame, never half-drawn by both. Test: Task 4 `test_model_budget_overflow_leaves_rest_to_stream`.
2. **Fat or scaled NPCs** (fatness ≠ 0, scale ≠ 1: ogres, trolls, fat citizens) → same silhouette as the stream. Test: Task 5 `test_skin_applies_fatness_along_normal`.
3. **A mesh the engine swaps mid-session** (armour change, equipping a weapon, picking up a torch) → the new mesh is sent before it is drawn; the old instance never draws with the new mesh's ids. Test: Task 3 `test_changed_softskin_list_resends`.
4. **Level change / save load with models in flight** → model meshes belong to their `worldSeq`, dropped with the world like 1C meshes. Test: Task 3 `test_model_meshes_dropped_with_world`.
5. **Inventory/chest previews and dialogue close-ups of the hero** → previews (another world) stay on the stream; the hero in a dialogue close-up is a normal model in the hero's world. Test: Task 6 `test_model_in_other_world_not_dropped`.

---

### Task 1: What a model is in memory (one user session, read-only)

**Files:**
- Create: `src/model_probe.h/.cpp`, `tools/modeldump.py`, `docs/logs/phase1d-model-findings.md`
- Modify: `src/g2hook.cpp` (`[Debug] ModelProbe`), README, `build.bat`, `build_test.bat`
- Test: `tests/test_g2hook.cpp`

**Interfaces:**
- Produces: `bool ModelProbeInstall(bool diagnostics)` (hooks zCModel Render slot after the RTTI check), `bool ReadModelHeader(const void* model, ModelHeaderInfo* out)` with `struct ModelHeaderInfo { const void* homeVob; uint32_t nodeCount, softSkinCount, attachedCount; float fatness, scale; uintptr_t nodes, softSkins; }` (fault-safe; used by Tasks 2–4).
- Produces: ledger rulings on (a) zCModelNodeInst layout: where each node's object→model matrix lives and whether it is current at Render time; (b) the vertex weight stream format (per vertex: weight count, then per weight {weight, node-local position, node index}); (c) how normals are skinned; (d) rigid node visuals (zCModelNodeInst visual pointer) vs attached vobs; (e) the head: zCMorphMesh on the head node, its posList after CalcVertexPositions; (f) which stream draws a model makes (fvf, WORLD matrix, lighting states) so Task 6 can drop them.

- [ ] **Step 1: Failing test** — `test_model_header_reads_fake_model` (fake zCModel: homeVob at 0x60, node array {ptr, alloc, count} at 0x70 with 3 entries, soft-skin array at 0x7C with 1, fatness 0.5 at 0x128, scale 1.1 at 0x12C → those values; null → false).
- [ ] **Step 2: Run** `run_tests.bat`. Expected: FAIL.
- [ ] **Step 3: Implement** the reader and, with `[Debug] ModelProbe=1`, the Render detour that logs, once per model prototype: proto name, node count and the first 4 nodes' raw 0x100 bytes, soft-skin count with each mesh's vertex/weight-stream header bytes, morph meshes found on nodes, attached vobs; and writes up to 8 models (nodes + soft-skin weight streams + morph posLists) to `gothic_d3d12_modeldump.bin`. `tools/modeldump.py` decodes the dump and reconstructs bind-pose positions to check the guessed formats (prints max error against the engine's skinned positions read after Render).
- [ ] **Step 4: Run** `run_tests.bat`. Expected: ALL PASSED.
- [ ] **Step 5: Commit, install with ModelProbe=1**, ask for one session: stand near the hero's camera, an NPC talking, a sheep/wolf, the hero with a drawn weapon; Keypad minus at each; quit.
- [ ] **Step 6: Findings** — `docs/logs/phase1d-model-findings.md`; ledger rulings (a)–(f); `tools/modeldump.py` reproduces the engine's skinned positions within 0.1 cm.

### Task 2: Skinned mesh records

**Files:**
- Create: `src/model_mesh.h/.cpp`
- Modify: `src/ipc/g2ipc.h` (`SkinVertex { float local[4][3]; float weight[4]; uint8_t node[4]; float nrm[3]; float uv[2]; }`, mesh-ring record `kind` field: 0 static, 1 skinned, 2 morph base; `G2IPC_VERSION` 4), `src/vob_mesh.cpp` (shared ring writer)
- Test: `tests/test_g2hook.cpp`, `tests/test_ipc.cpp`

**Interfaces:**
- Consumes: ruling (b), (c) from Task 1; `ReadModelHeader`.
- Produces: `bool BuildSkinMesh(const void* softSkin, std::vector<SkinVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs)` (weights beyond 4 dropped largest-first renormalised; logged once per mesh), `bool BuildMorphBase(const void* morphMesh, ...)` (topology, uv, subs; positions come per frame).

- [ ] **Step 1: Failing tests** — `test_skin_mesh_from_fake_softskin` (fake soft-skin: 3 vertices, weights {1}, {0.5, 0.5}, {0.2,0.3,0.5} on nodes 0/1/2 → SkinVertex weights/nodes/local positions as given, index list and one sub), `test_skin_weights_over_four_renormalised` (6 weights → top 4 kept, sum 1 ± 1e-5), `test_ipc` struct sizes.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 3: Model mesh feed

**Files:**
- Modify: `src/model_mesh.cpp`, `src/vob_mesh.cpp` (`MeshFeedReset` covers model meshes)
- Test: `tests/test_g2hook.cpp`

**Interfaces:**
- Produces: `bool ModelFeedEnsure(const void* model, uint32_t worldSeq, ModelMeshSet* out)` — returns the mesh ids (soft skins, rigid node visuals, morph bases) of this model, sending any not yet sent; `struct ModelMeshSet { uint32_t skin[16]; uint32_t skinCount; struct { uint32_t meshId; uint16_t node; } rigid[24]; uint32_t rigidCount; uint32_t morph; uint16_t morphNode; }`.

- [ ] **Step 1: Failing tests** — `test_changed_softskin_list_resends` (same model, soft-skin array replaced → new id sent before the next Ensure returns), `test_model_meshes_dropped_with_world` (MeshFeedReset(newSeq) → Ensure sends again with the new worldSeq), `test_ensure_sends_each_mesh_once`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 4: Per-frame model instances and node matrices

**Files:**
- Create: `src/model_frame.h/.cpp`
- Modify: `src/ipc/g2ipc.h` (`ModelInstance { uint32_t skin[16], skinCount, morph, morphNode, rigidCount; uint32_t firstNode, nodeCount, firstMorphVert, morphVertCount; uint32_t ambient, numLights; float world[16]; float fatness, scale; VobLight lights[8]; }`, per-packet model region: `kG2MaxModels = 256`, `kG2MaxNodes = 16384` float[12] matrices, `kG2MaxMorphVerts = 65536` float[3]; `FramePacket::modelCount`), `src/world_frame.cpp` (commit with the packet, like vobs), `src/draw_origin.cpp` (model Render detour: record instance, lights from the same D3D7 light state capture 1C uses)
- Test: `tests/test_g2hook.cpp`, `tests/test_rd.cpp`

**Interfaces:**
- Consumes: `ModelFeedEnsure`, ruling (a), (e).
- Produces: `bool ModelFrameRecord(const void* model, const ModelMeshSet&, const float world[16], ...)`, `uint32_t ModelFrameCommit(ModelInstance* slot, float* nodes, float* morph)`, `bool ModelFrameCovered(const void* model)` (this frame's model went into the packet).

- [ ] **Step 1: Failing tests** — `test_model_budget_overflow_leaves_rest_to_stream` (300 models recorded → 256 committed, the rest `!ModelFrameCovered`), `test_node_matrices_packed_per_model` (2 models of 3 and 5 nodes → firstNode 0 and 3, matrices in order), `test_models_kept_known_off_screen` (a model within 30 m not rendered this frame keeps its last matrices for 2 s, flagged not-drawn; beyond 30 m or after 2 s dropped).
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 5: GPU skinning pass in g2render

**Files:**
- Create: `g2render/models.hlsl`, `g2render/models.cpp/.h`
- Modify: `g2render/world.cpp` (consume skinned/morph mesh records; draw models after vobs into the HDR scene), `build_render.bat`
- Test: `tests/test_g2render.cpp`

**Interfaces:**
- Consumes: SkinVertex records (Task 2), ModelInstance + node/morph regions (Task 4).
- Produces: `float3 SkinPosRef(const SkinVertex&, const float (*nodes)[12], float fatness)` CPU twin of the shader (fatness moves along the skinned normal by fatness × the engine's factor from ruling (b)/(c)); Classic lighting identical to `vobs.hlsl`.

- [ ] **Step 1: Failing tests** — `test_skin_single_node_moves_with_node` (one vertex weight 1 on node 0 translated by (10,0,0) → rendered pixel moves accordingly), `test_skin_blend_of_two_nodes` (0.5/0.5 → midpoint), `test_skin_applies_fatness_along_normal`, `test_morph_positions_drawn_as_given`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 6: Drop the stream's model draws

**Files:**
- Modify: `src/world_frame.h/.cpp` (`WorldFrameDropModelDraw(const void* model)`), `src/d3d7/d3d7.cpp` (model draws identified per ruling (f) while inside the model Render detour), `src/g2hook.cpp` (`[Models] Source`), README
- Test: `tests/test_g2hook.cpp`, `tests/test_d3d7.cpp`

- [ ] **Step 1: Failing tests** — `test_model_draws_dropped_when_composited` (inside a covered model's Render in a composited frame: dropped; `Source=stream`: kept), `test_model_in_other_world_not_dropped` (inventory preview world → kept), `test_blended_model_submesh_kept` (blended parts stay on the stream).
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `run_tests.bat`. Expected: ALL PASSED.
- [ ] **Step 5: Commit, install with `[Models] Source=engine`.**

### Task 7: Snapshot comparison tooling for models

**Files:**
- Modify: `src/snapshot.cpp` (snapshot pair adds `#model` rows to `-light.csv`: model, proto name, node count, meshes, drawn-by), `tools/imgdiff.py` (mask by model rows' screen boxes)
- Test: `tests/test_tools.py`

- [ ] **Step 1: Failing test** — `test_imgdiff_model_mask` (two images differing only inside a listed box → reported per model).
- [ ] **Step 2: Run** `python -I tests/test_tools.py`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: PASS.
- [ ] **Step 5: Commit.**

### Task 8: In-game acceptance (user sessions)

**Files:**
- Create: `docs/phase1d-acceptance.md`, `docs/logs/phase1d-session*.log`
- Modify: `src/g2hook.cpp` (default `[Models] Source=engine` after acceptance), README

- [ ] **Step 1:** Sessions: the hero running, fighting (weapon drawn, bow, spell), swimming; dialogue close-ups; the town square crowd; animals and monsters; armour change; level change and save load. Keypad minus wherever a model looks different; compare engine vs stream snapshots with `tools/imgdiff.py`.
- [ ] **Step 2:** Log check per session: models per frame, budget overflows, mesh sends, g2render model pass time.
- [ ] **Step 3:** Default `[Models] Source=engine`; full `run_tests.bat` → ALL PASSED; commit.
