# Phase 2: Upscaling, frame generation and settings screen - Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (the user chose native execution). Steps use checkbox syntax.

**Goal:** g2render draws at a lower resolution with jitter and exact motion vectors, DLSS 4.5 or FSR rebuilds the full picture, a
frame can be generated between two real ones, and the player sets all of it on an F10 screen in the game's menu art.

**Architecture:** The scene passes render into render-size targets (HDR colour, depth, velocity). An `Upscaler` module (NGX or
FidelityFX) writes a full-size HDR picture, which goes through the existing tonemap into the shared colour target. The shared depth
stays full size for ddraw.dll's composite. Settings live in ddraw.dll (ini, F10 screen) and travel in the FramePacket.

**Tech Stack:** C++17, D3D12, HLSL (fxc 5.1), NGX 310.9.16 (preset M default), FidelityFX API (loader 2.3, upscaler 4.1.1).

**Spec:** `docs/2026-12-16-full-takeover-design.md` (Phase 2 and "Settings screen") and
`docs/2026-12-08-gothic2-d3d12-renderer-design.md` (features 1, 2, 16).

## Global Constraints

- NGX and FidelityFX are 64-bit: they are loaded by g2render only, never by ddraw.dll.
- Public repo: no NVIDIA or AMD library, header or .lib is committed. `third_party/` is git-ignored; `build_render.bat` builds without
  upscalers when it is missing (`G2_NO_NGX`, `G2_NO_FFX`), and the README says where the files come from.
- A missing library, an unsupported card or a failed call falls back to native drawing, with one log line. Never a black frame.
- Output 1080p, target 72 real frames per second or more; quality default: DLSS Quality.
- Every ini key is in the README and on the F10 screen. The screen blocks game input while open and never moves the camera.
- No light, grass or shadow may pop because of a setting change other than the one the player made.

## Review Focus

1. Load, level change, teleport and cutscene camera cuts: history is reset, no ghost of the old picture.
2. Alt-tab, resolution change, or a quality change while frames are in flight: targets are replaced only when the GPU is idle.
3. Things without true motion (particles, rain, water, sky, alpha-tested leaves in wind): no smearing trails.
4. The composite with what the game still draws (names, held-item glass, HUD): edges stay aligned, HUD never jittered or upscaled.
5. F10 opened in menus, dialogue, inventory, during loading: input returns to the game every time it closes.

---

### Task 1: Render size separate from output size

**Files:** Modify `g2render/world.{h,cpp}`, `g2render/water.cpp`, `g2render/rain.cpp`, `g2render/effects.cpp`, `src/ipc/g2ipc.h`,
`tests/test_g2render.cpp`, `tests/test_ipc.cpp`

**Interfaces - Produces:** `FramePacket::renderScale` (float, 0 = 1.0; clamped to 1/3..1); `uint32_t RenderWidth()`, `RenderHeight()`;
scene, depth and scene-copy targets at render size; shared colour and shared depth at output size. IPC version 17.

- [ ] Test `test_half_scale_fills_the_output`: the level quad scene at renderScale 0.5 gives, at the four output corners and the centre,
  the same colours (+-3/255) and depths (+-0.001) as renderScale 1. Run: FAIL (field missing).
- [ ] Implement: viewport and scissor scaled; bilinear upscale into the tonemap when no upscaler runs; depth resolved to output size
  with a nearest-sample pass writing the R32F shared target. Run: PASS, whole suite PASS. Commit.

### Task 2: Jitter and motion vectors

**Files:** Create `g2render/motion.{h,cpp,hlsl}`; modify `world.hlsl`, `vobs.hlsl`, `models.hlsl`, `world.cpp`, `models.cpp`,
`src/vob_frame.cpp`, `src/ipc/g2ipc.h`; test `tests/test_g2render.cpp`, `tests/test_rd.cpp`

**Interfaces - Produces:** velocity target R16G16_FLOAT at render size, in render pixels, previous minus current position, without
jitter; `VobInstance::key` and `ModelInstance::key` (the engine object, non-zero) to find last frame's transform and bones;
`Halton(uint32_t index, float out[2])`, offsets in -0.5..0.5 pixel; `bool HistoryCut(const FramePacket& prev, const FramePacket& cur)`.

- [ ] Tests, each FAIL first: `test_still_camera_gives_zero_motion`; `test_camera_pan_gives_pixel_motion` (a yaw that moves the centre
  10 pixels gives 10 +-0.1); `test_moved_object_has_its_own_motion` (camera still, vob moved, ground 0); `test_skinned_motion_uses_last_bones`;
  `test_swaying_leaf_motion` (wind time of last frame); `test_jitter_is_not_in_the_motion`; `test_history_cut` (true for a new worldSeq, a
  camera jump over 500 cm or a turn over 45 degrees in one frame, and after a missed frame; false for a run at 60 cm a frame).
- [ ] Implement: solid passes write velocity as a third target; pixels no solid pass wrote (sky) get camera motion from the far plane;
  water writes the motion of its surface; particles and rain write a reactive mask (R8_UNORM) instead. Run: PASS. Commit.

### Task 3: DLSS and FSR

**Files:** Create `g2render/upscale.{h,cpp}`; modify `build_render.bat`, `install.bat`, `uninstall.bat`, `.gitignore`, `README.md`;
test `tests/test_g2render.cpp`

**Interfaces - Produces:**
```cpp
enum class UpscaleMode : uint32_t { Off = 0, Dlss = 1, Fsr = 2 };
struct UpscaleInputs { ID3D12Resource *color, *depth, *velocity, *reactive, *output; uint32_t renderW, renderH, outW, outH;
                       float jitter[2]; float dtMs, nearZ, farZ, fovY; bool reset; };
uint32_t UpscaleAvailable();                       // bit 0 DLSS, bit 1 FSR
float UpscaleRatio(uint32_t quality);              // 0 native 1.0, 1 quality 1.5, 2 balanced 1.7, 3 performance 2.0, 4 ultra 3.0
bool UpscaleRecord(ID3D12GraphicsCommandList*, UpscaleMode, uint32_t quality, uint32_t preset, const UpscaleInputs&);  // false: not done
void UpscaleShutdown();                            // GPU idle
```
- [ ] Tests, FAIL first: `test_upscale_ratio`; `test_missing_library_falls_back` (library folder without DLLs: available 0, the frame is
  the bilinear one); on this PC `test_dlss_sharpens_a_still_edge` and `test_fsr_sharpens_a_still_edge` (32 jittered frames at Quality are
  closer to the native picture than bilinear; skipped with a log line when unavailable).
- [ ] Implement. Own NGX project id (a new GUID, not Drakan's). HDR input flag on, motion vectors at render size, auto exposure.
  Texture mip bias log2(render/output) - 0.5, but none on alpha-tested leaves, which would flicker. Run: PASS. Commit.
- [ ] Unattended session at the seven places with Off, DLSS Quality, DLSS Performance and FSR Quality; look for ghosts behind the
  hero, shimmering leaves and grass, thin ropes, rain and fire. Fix what is seen before the next task.

### Task 4: Frame generation

**Files:** Create `g2render/framegen.{h,cpp}`; modify `src/world_frame.cpp`, `src/d3d7/` present path, `src/ipc/g2ipc.h`;
tests `tests/test_g2render.cpp`, `tests/test_rd.cpp`

**Interfaces - Produces:** `FramePacket::frameGen` (0 off, 1 DLSS, 2 FSR); a shared "between" picture and its fence value; ddraw.dll
presents between, then real, half a frame apart; the HUD of the real frame is drawn over both.

- [ ] Tests, FAIL first: `test_between_frame_is_halfway` (an object moving 40 pixels appears within 4 pixels of the middle);
  `test_no_between_frame_after_a_cut`; `test_no_between_frame_in_menus`; `test_pacing` (gaps between presents within 20 % of each other,
  with a fake clock).
- [ ] Implement. If hardware scheduling is off in Windows, DLSS frame generation reports unavailable and the screen says why. Commit.

### Task 5: Settings screen (F10)

**Files:** Create `src/settings.{h,cpp}` (values, ini, ranges), `src/settings_screen.{h,cpp}` (layout, input, drawing); modify
`src/input_hook.cpp`, `src/d3d7/d3d7.cpp`, `README.md`; tests `tests/test_g2hook.cpp`, `tests/test_rd.cpp`

**Interfaces - Produces:** a table of `Setting { section, key, label, kind, min, max, step, choices, def }`, the single source for the
ini, the screen and the README check. Rows: Upscaler (Off / DLSS / FSR), Quality, DLSS model (M / L), Frame generation (Off / DLSS /
FSR), Grass, **Grass Distance (10-200 m, default 120)**, Wind, Glow, Tonemap, Exposure, Water. A row the PC cannot use is greyed with
the reason. The table has room for the graphics mode (Vanilla / Enhanced / RTX) and high-detail models, which come after Phase 3.

- [ ] Tests, FAIL first: `test_every_ini_key_is_on_the_screen_and_in_the_readme`; `test_grass_distance_applies_at_once`;
  `test_value_is_written_to_the_ini_on_its_own_line`; `test_open_screen_swallows_game_input`; `test_close_releases_input_without_a_stuck_key`.
- [ ] Implement with the game's own menu background, font and slider textures, read from the running game and never copied to the repo.
  Mouse and keyboard; F10 or Esc closes. The screen opens from the test mode with a command, so I can judge it unattended. Commit.

### Task 6: Acceptance

- [ ] Unattended sessions: seven places, a run through the town, a level change and a load with each mode. Write `docs/phase2-acceptance.md`.
- [ ] Whole-branch review by a fresh reviewer, one fix pass, merge, full suite, scan of the outgoing commits, push.
