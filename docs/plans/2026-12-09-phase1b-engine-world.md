# Phase 1B: the static world from engine data, drawn by g2render.exe — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The level's static world mesh (zCBspTree polygons) is read from the engine at level load, sent to a new 64-bit `g2render.exe`, drawn there with Classic lighting from the engine's camera, and composited into our D3D12 frame in place of the game's own world-polygon draws, so the world looks like the original while its geometry now comes from the whole loaded scene, not the CPU-clipped D3D7 stream.

**Architecture:** g2hook (32-bit `ddraw.dll`) launches `g2render.exe` in a job object and talks to it through a named section (control block, static blob, per-frame packet) plus two auto-reset events, Drakan helper style. The 32-bit backend `rd` creates the shared world colour and depth targets and a shared fence on its adapter; g2render opens them by name and renders into them. The engine's world-render point (`zCWorld::Render` → `zCBspTree::Render`) triggers the frame: the camera goes out, the 32-bit queue GPU-waits on the fence, then composites (colour + depth) before vobs are drawn; stream draws that Task 1 proves are world polygons are dropped. Vobs, characters, particles, sky, water and UI stay on the stream (Phases 1C/1D).

**Tech Stack:** C++17, MSVC x86 (g2hook) and x64 (g2render), D3D12 + DXGI, d3dcompiler_47, Python 3 tools; tests: headless exes in `tests/` (`test_g2hook`, `test_rd`, `test_d3d7`, new `test_ipc` x86 and `test_g2render` x64).

**Spec:** `docs/2026-12-08-gothic2-d3d12-renderer-design.md` (§6.1 engine hooks: level load / world mesh / camera; §6.2 g2render; §7 Phase 1 row).

**Deviation from spec (ruled here):** §6.2 puts the swap chain in g2render; Phase 1A's ruling keeps presenting in the 32-bit DLL, so g2render renders into shared targets that the DLL composites. §6.1 says 3D world draws are dropped; in 1B only the static-world polygons are dropped (vobs follow in 1C/1D). Cost if wrong: one extra full-screen composite per frame.

## Global Constraints

- Target exe: Gothic II NotR 2.6 fix + LAA (checksum 0x008A3EA9). Engine hooks only on that build; every address is verified against our exe (`tools/verify_addresses.py`, prologue bytes in `src/g2_prologues.h`).
- "Classic mode must always work": `[World] Source=stream` (default until Task 7's acceptance) renders exactly as Phase 1A. If g2render is missing, fails, or misses a frame deadline, the frame falls back to the stream for that frame and the reason is logged once.
- g2render dies with the game (job object, kill-on-close) and never owns a window or takes focus.
- Shared objects are named with the game's process id and a generation: `Local\g2r_<pid>_...`, resources `..._g<gen>_...`. The control block has `magic` and `version`; both sides refuse a mismatch.
- Every shared resource is in `D3D12_RESOURCE_STATE_COMMON` when it changes hands. g2render opens resources on the adapter with the LUID the DLL sends.
- New ini keys (`[World] Source`, `[Debug] DrawOrigins`) go in README until the F10 menu exists (Phase 2).
- The user drives the game: never send input or steal focus; install only while `Gothic2.exe` is closed; read `system\gothic_d3d12.log` before any relaunch. Snapshot hotkey Ctrl+Shift+F12.
- Copy no GD3D11 code (values only). Drakan/KotOR code is the user's own and may be copied.
- Files: g2hook sources `src/`, IPC shared header `src/ipc/`, g2render sources `g2render/`; binary installed as `system\g2render.exe`.

## Review Focus

1. **Level change and save load** (DisposeWorld → LoadWorld, several times per session, also small inventory worlds) → the old world is dropped and the new one sent; never a frame with the previous level's mesh. Test: Task 3 `test_world_change_replaces_blob`, Task 5 `test_no_composite_without_current_world`.
2. **g2render crash, hang or missing exe** → the game keeps running on the stream world within one frame, logs once. Test: Task 2 `test_missing_renderer_falls_back`, Task 5 `test_deadline_miss_uses_stream`.
3. **Resolution change / window resize** → shared targets recreated under a new generation, g2render reopens; no stale size. Test: Task 4 `test_generation_reopen`.
4. **Textures cached out or re-filled by the engine** (Lock/Unlock reuse, CacheOut) → g2render receives the new pixels for that texture id, never draws freed data. Test: Task 3 `test_texture_refill_resends`.
5. **Indoor (portal) worlds and alpha-tested world polygons** (fences, foliage cards in the world mesh) → drawn with the alpha test; alpha-blended world materials (water) stay on the stream. Test: Task 6 `test_alpha_test_material_cuts_out`, Task 1 ruling on which materials are blended.

---

### Task 1: Where the world is drawn, and what a world polygon holds (one user session)

**Files:**
- Create: `src/draw_origin.h/.cpp` (per-draw caller scan: the first two return addresses on the stack inside Gothic2.exe's code section, counted per (fvf, prim, caller1, caller2, inBspRender)), `src/world_dump.h/.cpp` (at `zCWorld::LoadWorld` exit: walks `BspTree_PolyArray/NumPolys`, writes `system\gothic_d3d12_world.bin`), `tools/world_dump.py` (reads it: counts, materials, texture names, OBJ export), `docs/logs/phase1b-world-findings.md`
- Modify: `src/g2_addresses.h` (zCBspTree, zCPolygon, zCMaterial, zCTexture, zCBspTree::Render, zCRenderManager flush, values from `reference/GothicMemoryLocations2_6_fix.h`), `src/g2_prologues.h`, `src/d3d7/d3d7.cpp` (call `NoteDrawOrigin` in each Draw*), `build.bat`, `build_test.bat`, README
- Test: `tests/test_g2hook.cpp`, `tests/test_tools.py`

**Interfaces:**
- Produces: `struct WorldPoly { uint8_t n; float pos[8][3]; float nrm[8][3]; float uv[8][2]; uint32_t lightStat[8]; uint32_t material; float lmOrigin[3], lmUp[3], lmRight[3]; uint32_t lmTexture; }` read by `bool ReadWorldPoly(const void* poly, WorldPoly* out)` (fault-safe), used by Task 3. File format of `gothic_d3d12_world.bin` (header `G2WD`, version 1, poly records, material table with texture names) read by `tools/world_dump.py`.
- Produces: the ruling (in the ledger and `phase1b-world-findings.md`) naming exactly which stream draws are static-world polygons (caller addresses / inBspRender) and which world materials are alpha-blended — consumed by Task 5.

- [ ] **Step 1: Failing tests** — `test_draw_origin_finds_exe_callers` (a fake stack array with return addresses inside a given code range is scanned; the first two in range are returned, ours skipped), `test_world_poly_reads_fake_polygon` (a `FakeObj` polygon with 3 vertices, features and material: positions, uv, lightStat and material pointer come back; a polygon with n=0 or n>8 returns false), and in `tests/test_tools.py` `WorldDumpTests.test_reads_header_and_polys` on a 2-poly file written by the test.
- [ ] **Step 2: Run, expect FAIL** — `run_tests.bat` → compile errors / missing functions.
- [ ] **Step 3: Implement** `NoteDrawOrigin(uint32_t fvf, int prim)`, `DrawOriginDump()` (log top 40 by count at exit and every 3000 frames), `ReadWorldPoly`, `DumpWorld(void* world)`, the `zCBspTree::Render` entry/exit hook setting `inBspRender`; all only when `[Debug] DrawOrigins=1`. Offsets for zCVertex (position at 0), zCVertFeature (normal 0, lightStat 0xC, texu 0x14, texv 0x18 — ZenGin layout, to be confirmed by the dump) and zCLightMap are logged raw for the first 4 polys so the session confirms them.
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit**, install with `DrawOrigins=1`, ask the user for one session: load a save outdoors, walk ~1 min, enter a building, open the inventory, quit.
- [ ] **Step 6: Findings** — run `python -I tools/world_dump.py system/gothic_d3d12_world.bin --obj build/world.obj --summary`; write `docs/logs/phase1b-world-findings.md`: poly/vertex/material counts, layout confirmations (positions match the camera position scale; uvs in 0..n), how lighting is stored (vertex lightStat vs lightmap, per world part), which callers issue world draws, blended materials. Ledger a ruling for each.
  Expected: Khorinis ~100k–600k polygons; world draws come from a small set of callers inside `zCBspTree::Render` / the render-manager flush.

### Task 2: g2render.exe and the link

**Files:**
- Create: `src/ipc/g2ipc.h` (POD shared by both builds: `#pragma pack(push, 8)`, fixed-width types, `G2IPC_MAGIC 'G2RI'`, `G2IPC_VERSION 1`; `ControlBlock { magic, version, parentPid, gen, adapterLuidLo/Hi, rtW, rtH, worldSeq, frameSeq, rendererState, rendererFrameDone, message[256] }`, `FramePacket { frameSeq, worldSeq, view[16], proj[16], viewport[4], fog{enabled, color, start, end}, farPlane, fenceWait, fenceSignal }`, section layout: control 4 KB, 3 frame packets, static blob region of `[World] BlobMB` (default 256 MB)), `src/render_link.h/.cpp` (32-bit: create section + events `Local\g2r_<pid>_req/ack`, launch `g2render.exe <pid>` in a kill-on-close job, `bool LinkAlive()`, `LinkSendFrame`, `LinkWaitAck(timeoutMs)`), `g2render/main.cpp` (open section by parent pid, check magic/version, exit when the parent process ends, loop on req → ack), `build_render.bat` (x64), `tests/test_ipc.cpp` (x86)
- Modify: `build.bat` (also build g2render via `build_render.bat`; install copies `g2render.exe`), `run_tests.bat`, `src/g2hook.cpp` (start the link when `[World] Source=engine`), README

**Interfaces:**
- Produces: `bool LinkStart(const wchar_t* exeDir)`, `bool LinkAlive()`, `ControlBlock* LinkControl()`, `uint8_t* LinkBlob(size_t* size)`, `FramePacket* LinkNextPacket()`, `void LinkSendFrame()`, `bool LinkWaitAck(DWORD ms)`, `void LinkStop()`.

- [ ] **Step 1: Failing tests** (`tests/test_ipc.cpp`, launches the real x64 `build\g2render.exe`): `test_link_handshake` (LinkStart → within 2 s `rendererState == 1` and `version == G2IPC_VERSION`), `test_frame_ack_roundtrip` (100 frames: each `LinkSendFrame` gets an ack within 100 ms, `rendererFrameDone == frameSeq`), `test_renderer_dies_with_parent_job` (LinkStop closes the job; the child process handle is signalled within 2 s), `test_missing_renderer_falls_back` (exe dir without g2render.exe → `LinkStart` false, logs "g2render.exe not found" once), `test_version_mismatch_refused` (control block version 0 → renderer writes state −1 and a message, exits).
- [ ] **Step 2: Run, expect FAIL** — `run_tests.bat` → missing files.
- [ ] **Step 3: Implement** the header, link, renderer main loop and both build scripts.
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED (test_ipc included).
- [ ] **Step 5: Commit.**

### Task 3: World extraction into the static blob

**Files:**
- Create: `src/world_extract.h/.cpp` (32-bit: polygons → triangle fans → `WorldVertex { float pos[3]; float nrm[3]; float uv[2]; float lmuv[2]; uint32_t color; uint32_t lmIndex; }` + `uint32_t` indices + `WorldMaterial { uint32_t texId; uint32_t alphaMode; /*0 opaque, 1 test, 2 blend*/ uint32_t flags; }` sorted by material), `src/texture_feed.h/.cpp` (texture id = engine `zCTexture*`; pixels from our `Surface::mem` via the zCTexture → surface pointer at `zCTexture::Offset_Surface`, sent as `TexRecord { id, w, h, levels, fmt, bytes }` through a ring in the blob region; re-sent when the surface is re-filled)
- Modify: `src/ipc/g2ipc.h` (`WorldHeader { worldSeq, vtxCount, idxCount, matCount, offsets }`), the LoadWorld/DisposeWorld detours (from Phase 0) call `WorldExtract(world)` / `WorldForget()`, `src/d3d7/ddraw7.cpp` (Unlock of a texture notifies `TextureFeedDirty(surface)`)

**Interfaces:**
- Consumes: `ReadWorldPoly` (Task 1), `LinkBlob`, `LinkControl` (Task 2).
- Produces: `bool WorldExtract(void* world, uint8_t* blob, size_t cap, WorldHeader* out)`, `void TextureFeedDirty(void* surface)`, `void TextureFeedFlush()`; blob layout in `WorldHeader`, consumed by Task 4.

- [ ] **Step 1: Failing tests** (`tests/test_g2hook.cpp`, fake BSP tree with `FakeObj`): `test_quad_becomes_two_triangles` (one 4-vertex poly → 4 vertices, 6 indices, winding kept), `test_materials_grouped` (polys of materials A,B,A → index ranges per material, 2 materials), `test_blob_too_small_fails_cleanly` (cap smaller than needed → false, header untouched, logged), `test_world_change_replaces_blob` (extract world 1 then world 2 → `worldSeq` increments, counts are world 2's), `test_texture_refill_resends` (dirty a surface twice → two records with the same id, second has the new pixels).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.** Lighting attributes are carried exactly as Task 1 found them (vertex lightStat colour, lightmap uv from origin/up/right projection, lightmap texture id).
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 4: g2render draws the world into shared targets

**Files:**
- Create: `g2render/device.h/.cpp` (D3D12 device on the adapter with the sent LUID, queue, fence opened from the shared handle name), `g2render/world.h/.cpp` (blob → default-heap VB/IB per worldSeq; textures from TexRecords, BC1/2/3 and RGBA8), `g2render/world.hlsl` (VS: `pos * view * proj` with the frame's matrices; PS: texture × vertex colour (× lightmap when present), alpha test at the material's ref, linear fog), `tests/test_g2render.cpp` (x64)
- Modify: `src/rd/renderer.h/.cpp` (shared world targets: `bool CreateWorldTargets(UINT w, UINT h, uint32_t gen)` — colour `R8G8B8A8_UNORM` and depth `R32_FLOAT` render targets plus a `D32` depth buffer private to g2render, all `D3D12_HEAP_FLAG_SHARED`, named `Local\g2r_<pid>_g<gen>_color|depth`; shared fence `Local\g2r_<pid>_fence`; `uint64_t AdapterLuid()`)

**Interfaces:**
- Consumes: blob layout (Task 3), link (Task 2).
- Produces: g2render renders frame N when it receives req with `FramePacket.frameSeq == N`, GPU-waits `fenceWait`, renders, signals `fenceSignal`, then acks. `rd::CreateWorldTargets`, `rd::WorldColor()`, `rd::WorldDepth()` used by Task 5.

- [ ] **Step 1: Failing tests** (`tests/test_g2render.cpp`, renderer library linked in, offscreen): `test_triangle_world_renders` (one red triangle covering the centre, identity view, perspective proj → centre pixel red, depth in (0,1) equal to the projected z within 1e-5, corner pixel cleared: colour alpha 0, depth 1), `test_vertex_colour_modulates` (texture white × vertex colour 0x80404040 → ~0x40 grey), `test_fog_linear` (fog start 0, end 2×distance → half fog colour), `test_generation_reopen` (targets at gen 1 then gen 2 of another size → renderer reopens, output size follows), plus x86 `test_rd.cpp` `test_shared_world_targets_open_in_x64` (rd creates targets, x64 g2render clears colour to green via the link, rd reads green).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 5: Composite the engine world and drop the stream's world polygons

**Files:**
- Create: `src/world_frame.h/.cpp` (32-bit per-frame driver: at `zCWorld::Render` entry fill the FramePacket — view from the camera vob's `Vob_TrafoObjToWorld` inverted, proj = the device's current PROJECTION, viewport, fog render states, far plane — and send; at `zCBspTree::Render` entry wait for the ack (`[World] DeadlineMs`, default 20), GPU-wait the fence and composite; set `suppressWorldDraws` for the draws Task 1's ruling names; clear it at exit)
- Modify: `src/rd/renderer.h/.cpp` (`void CompositeWorld()` — fullscreen pass: colour where world depth < 1, `SV_Depth` = world depth, depth test LESS_EQUAL, depth write on), `src/d3d7/d3d7.cpp` (Draw*: return D3D_OK without drawing when `WorldDrawSuppressed(fvf, …)`), `src/g2hook.cpp`, README (`[World] Source`, `DeadlineMs`)

**Interfaces:**
- Consumes: link (Task 2), blob/world (Task 3), shared targets (Task 4), Task 1 ruling on world draws.
- Produces: `void WorldFrameBegin(void* world, void* camera)`, `bool WorldFrameComposite()`, `bool WorldDrawSuppressed(uint32_t fvf, const void* caller)`.

- [ ] **Step 1: Failing tests** (`tests/test_d3d7.cpp` with a fake link): `test_composite_writes_depth` (composite a world depth 0.5 then draw a stream quad at z 0.7 → hidden; at z 0.3 → visible), `test_composite_keeps_sky_where_no_world` (pixels with world depth 1 keep what was drawn before), `test_no_composite_without_current_world` (worldSeq of the blob ≠ current world → no composite, stream draws not suppressed), `test_deadline_miss_uses_stream` (renderer never acks → after DeadlineMs the frame draws stream world polygons, logs once), `test_view_from_camera_vob` (camera vob trafo with position (1,2,3), identity rotation → view matrix translates by (−1,−2,−3)).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 6: Classic lighting fidelity

**Files:**
- Modify: `g2render/world.hlsl`, `g2render/world.cpp`, `src/world_extract.cpp`, `src/world_frame.cpp` (whatever Task 1 found drives outdoor vertex light over the day — e.g. the sky controller's light table — sent per frame in `FramePacket`), `tests/test_g2render.cpp`

- [ ] **Step 1: Failing tests:** `test_lightmap_modulates` (lightmap texel 0x808080 → half brightness), `test_alpha_test_material_cuts_out` (texel alpha 0 on an alpha-test material → depth stays 1), `test_day_light_scales_vertex_light` (the per-frame light value Task 1 identified applied to lightStat).
- [ ] **Step 2: Run, expect FAIL.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run, expect PASS** — `run_tests.bat` → ALL PASSED.
- [ ] **Step 5: Commit.**

### Task 7: In-game acceptance (user session)

**Files:**
- Create: `docs/phase1b-acceptance.md`, `docs/logs/phase1b-session*.log`
- Modify: build.bat default ini (`[World] Source=engine` only after acceptance)

- [ ] **Step 1:** Install with `Source=stream`; user takes snapshots at 5 places (outdoor day, outdoor night, building interior, cave, near water). Then `Source=engine`, same places.
- [ ] **Step 2:** `python -I tools/imgdiff.py` per pair; differences limited to vobs/edges; record in the acceptance doc. Fix findings with RED→GREEN tests.
- [ ] **Step 3:** User checks: level change, save load, alt-tab, resolution change; log has no fallback lines except where expected.
- [ ] **Step 4:** Default `Source=engine`, commit.
