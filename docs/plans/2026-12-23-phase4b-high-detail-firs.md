# Phase 4B: High-Detail Models switch and the firs - Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A High-Detail Models switch that shows every fir of the game, also those merged into the landscape, as a detailed tree.

**Architecture:** ddraw.dll sends names with meshes and textures. g2render loads replacements by name from a pack folder on a
worker thread, draws them in distance versions that dissolve into each other, and lets rays meet the original meshes. A
second worker matches the level's own firs with the pack's originals; those are then drawn as instances. A builder makes
the pack from the player's own game files.

**Tech Stack:** C++17, D3D12, HLSL (fxc/dxc as now), Python 3 + numpy, Blender 5.1 (headless, builder only).

**Spec:** docs/2026-12-23-modes-and-high-detail-design.md (4B). User decision 2026-12-23: a fir that matches no model gets a
detailed fir of the same height and width on the same spot.

## Global Constraints

- Nothing made from the game's art is committed or pushed; the pack lives in `system\gothic_d3d12_hd\` on the player's PC.
- A missing, broken or outdated pack file means the original is drawn for that one thing; nothing else changes.
- The switch works in Enhanced and RTX and is greyed in Vanilla. Collision, levels and saves are untouched.
- Rays meet the original mesh. No version switch may be visible.
- At most 2 ms more card time at 1080p (forest, harbour) and at most 4 GB more video memory.
- The new ini key gets its own README line and a settings row. No GD3D11 code. Execution: native, as for the earlier stages.

## Review Focus

1. The level changes while pack files load or trees are matched: no result of the old level may appear (Task 5 test).
2. A pack file cut off in the middle, or made for another version of the model: original drawn, one log line (Task 2 test).
3. The switch is turned while playing, repeatedly: no hole and no double tree, nothing loaded twice (Task 6 test).
4. A level without firs, or with no pack folder: no cost and no log noise (Task 5 test).
5. A fir standing among broad-leaved branches of the same tree group: only its own triangles vanish (Task 5 test).

---

### Task 1: Names travel with meshes and textures

**Files:** Modify `src/ipc/g2ipc.h`, `src/vob_mesh.cpp`, `src/texture_feed.cpp`; Test `tests/test_g2hook.cpp`, `tests/test_ipc.cpp`

**Interfaces - Produces:** `char name[64]` at the end of `MeshRecord` and `TexRecord` (96 bytes each, zero-terminated,
upper case, without extension; empty when unknown); `G2IPC_VERSION 23u`.

- [ ] Tests: `test_mesh_record_has_name` (fake visual "NW_NATURE_TANNE_100P.3DS" -> `!strcmp(r.name, "NW_NATURE_TANNE_100P")`),
  `test_texture_record_has_name` ("NW_NATURE_BARK_02.TGA" -> "NW_NATURE_BARK_02"), `test_long_name_is_cut` (80 characters -> 63 and a zero);
  sizes asserted in test_ipc. Run `build_test.bat`; expected: does not compile / FAIL.
- [ ] Implement with the existing `ReadZString` (object name at +0x10). Run; expected: ALL PASSED. Commit.

### Task 2: Pack files and the loader

**Files:** Create `g2render/hd_pack.h`, `g2render/hd_pack.cpp`; Modify `build_render.bat`; Test `tests/test_g2render.cpp`

**Interfaces - Produces:**
```cpp
struct HdLod { float until; std::vector<MeshVertex> v; std::vector<uint32_t> i; std::vector<MeshSub> subs; };  // until: cm, last 1e9; MeshSub::texId: HdTexId(name)
struct HdModel { std::string name; uint32_t origVtx, origIdx; std::vector<float> orig; std::vector<HdLod> lods; std::vector<std::string> tex; };  // orig: per triangle 3 x (pos, uv)
bool HdRead(const wchar_t* path, HdModel* out, std::string* why);
uint32_t HdTexId(const char* name);          // 0xF0000000 | 28-bit hash: never an engine pointer (user space < 0xC0000000)
void HdOpen(const wchar_t* folder);          // lists the files; starts no thread without any
void HdWant(const char* name);               // asks once
bool HdTake(HdModel* out, std::vector<HdTexture>* tex);   // finished ones, one per call
void HdClose();
```
File `meshes\<NAME>.g2hd`: magic "G2HD", version 1, sizes, payload, CRC32 of the payload at the end. `textures\<NAME>.g2t`:
magic "G2HT", version 1, `TexRecord`, payload, CRC32.

- [ ] Tests: `test_hd_file_round_trip`, `test_hd_file_cut_off` (every length from 0 to size-1 in steps of 97 -> false, why not empty),
  `test_hd_file_flipped_byte`, `test_hd_wants_once` (two HdWant, one HdTake), `test_hd_no_folder`. Expected first: FAIL. Implement. PASS. Commit.

### Task 3: The switch

**Files:** Modify `src/settings.cpp`, `src/world_frame.{h,cpp}`, `src/ipc/g2ipc.h`, `src/autotest.cpp`, `README.md`; Test `tests/test_g2hook.cpp`, `tests/test_rd.cpp`

**Interfaces - Produces:** ini `[HighDetail] Models=1|0`, default 1, row "High-Detail Models" after Graphics Mode, help "Detailed
trees in place of the simple ones. Needs the files made by tools\hd\build.bat."; `FramePacket::reserved` becomes
`uint32_t highDetail`; `void WorldFrameSetHighDetail(bool)`; autotest command `detail 0|1`; `ControlBlock::upscalers` bit 6 (64) =
a pack was found, else the row's note is "No high-detail files found."

- [ ] Tests: `test_high_detail_in_packet`, `test_high_detail_blocked_in_vanilla`, `test_high_detail_kept_in_rtx`, `test_high_detail_note_without_pack`,
  parser test for `detail`. FAIL, implement, PASS, commit.

### Task 4: Detailed objects, distance versions, dissolve

**Files:** Create `g2render/hd_draw.h` (pure: distances and dissolve); Modify `g2render/world.cpp`, `vobs.hlsl`, `world.hlsl`; Test `tests/test_g2render.cpp`

**Interfaces - Produces:**
```cpp
struct HdPick { int lod; float in; int other; };   // draw `lod` with share `in` (0..1), `other` (-1: none) with the rest
HdPick HdPickLod(const HdModel& m, float dist);     // the dissolve takes the last 15 % before `until`
uint32_t HdDither(float share, bool rest);          // bits 16-23 share * 255, bit 24 the rest, bit 25 on
```
Shaders: with bit 25, a pixel is kept when the 8x8 ordered pattern value at its position is below the share (or not below, for
the rest), so both versions together cover each pixel once. All other uses of `alphaTest` mask bit 0. Detailed buffers live in
video memory, one copy per model; the original stays in `Mesh` for the rays. The first time a model is there its share grows over 0.5 s.
A detailed surface is written with `bent` = 40, so that its rays start outside the simple mesh.

- [ ] Tests: `test_hd_pick_is_continuous` (0..200 m in 1 cm steps: shares sum to 1, change by less than 0.02 a step), `test_hd_object_drawn`
  (a red detailed quad for a green original: red), `test_hd_off_draws_original`, `test_hd_dissolve_covers_once` (share 0.5 of two
  differently coloured versions: every pixel one of the two, 45-55 % each), `test_hd_rays_meet_original` (ReadBackRays).
  FAIL, implement, PASS, commit.

### Task 5: Finding the level's firs

**Files:** Create `g2render/tree_match.h`, `g2render/tree_match.cpp`; Test `tests/test_g2render.cpp`

**Interfaces - Produces:**
```cpp
struct FoundTree { int model; float world[12]; uint32_t tree; float minY, maxY; uint32_t color; bool exact; };   // color: mean static light
struct TreeMatch { std::vector<FoundTree> trees; std::vector<uint8_t> gone; };   // gone: per level triangle, 1 = replaced
TreeMatch MatchTrees(const WorldVertex* v, uint32_t nv, const uint32_t* i, uint32_t ni, const std::vector<uint8_t>& firTri,
                     const std::vector<const HdModel*>& models, const std::atomic<bool>& stop);   // firTri: 1 needles, 2 bark
```
Method (measured: 88 % of the needles): triangles keyed by their sorted uvs modulo 1 (1/256); a level triangle and a model triangle with
the same key give a turn, scale and place; score by the share of model triangle centres with a level triangle within 50 cm; the best
five are refined by least squares (90, 50, 25 cm) and accepted when 70 % lie within 16 cm and the stretch is below 1.4. Then the
rest: bark components are trunks, needles go to the nearest trunk within their WorldTree; each trunk with at least 12 needle
triangles becomes the model of the nearest height-to-width ratio, scaled to its height and width, upright, `exact` false.

- [ ] Tests with a small made-up fir of 40 triangles: `test_match_turned_and_scaled` (yaw 70 degrees, scale 1.3 -> position within 2 cm, scale within
  1 %), `test_match_two_touching`, `test_unmatched_gets_same_size` (squeezed fir: height and width within 5 %), `test_match_leaves_others` (broad leaves of the same
  tree keep gone = 0), `test_match_no_firs`, `test_match_stops` (stop set: returns within 50 ms, empty). FAIL, implement, PASS, commit.

### Task 6: Drawing the level's firs

**Files:** Modify `g2render/world.cpp`, `world.hlsl`; Test `tests/test_g2render.cpp`

**Interfaces - Consumes:** Tasks 2-5. **Produces:** vertex shader `VSTree` (instances in t3: world 3x4, minY, maxY, wind, phase, colour, dither).
LoadWorld starts the match on a worker (stopped and joined by the next LoadWorld and by shutdown). When it is done a second index
buffer is made: each group's kept triangles first, its replaced ones behind. With the switch on, kept triangles and instances
are drawn; while the share grows, also the replaced ones with the rest. Rays keep the original index buffer. Instances outside
the view are left out per frame.

- [ ] Tests: `test_level_fir_replaced`, `test_level_fir_back_when_off`, `test_level_fir_toggled` (20 changes: no pixel without a tree or background,
  meshes in memory unchanged), `test_level_change_while_matching`, `test_level_fir_sways_as_before` (same WindBend as the level's tree). FAIL, implement, PASS, commit.

### Task 7: The builder

**Files:** Create `tools/hd/build.bat`, `tools/hd/mrm.py` (archives and models), `tools/hd/textures.py` (Blender: twigs and bark), `tools/hd/fir.py`, `tools/hd/pack.py` (writes and checks files); Modify `README.md`, `.gitignore`

The eight models with needle textures: NW_NATURE_TANNE_75P, TANNE_100P, HOHETANNE_59P, HOHETANNE_91P, HOHETANNE_MIDDLE_59P,
HOHETANNE_VERYHIGH_59P, HOHETANNEN_01_531P, HOHETANNEN_02_531P (the last two are groves: one tree per bark component). Each tree
takes trunk, height and outline (largest radius per height) from its original. Versions: about 32,000 triangles to 12 m, 8,000 to 35 m,
2,000 to 90 m, then about 300. Fewer, larger twigs keep the same covered area. Colour matched to the original's needles.

- [ ] Check first: `python tools/hd/pack.py --selftest` (write, read back, compare; outline of each result within 6 % of the original's height and
  width; triangle counts within 15 % of the numbers above). Expected: FAIL without fir.py. Implement. PASS.
- [ ] `tools\hd\build.bat` twice: the second run says "up to date" and takes under 5 s. Commit (no pack files: `git status` clean).

### Task 8: In the game

- [ ] autotest sessions, switch off and on, at the farm path, forest, harbour and one place each in Jharkendar and the Valley of Mines: day, night, Enhanced and RTX.
  Judge outline, colour next to other trees, distance changes while walking, sway, shadows. Fix what looks wrong.
- [ ] Numbers into `docs/phase4b-acceptance.md`: trees found per level (exact / same size), card time and video memory off and on. Limits: +2 ms, +4 GB.
- [ ] Full suite, independent review of the branch, fixes with tests, merge, suite, scan, push.
