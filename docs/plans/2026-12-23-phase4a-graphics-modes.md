# Phase 4A: Graphics Modes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, already chosen). Steps use checkboxes.

**Goal:** a Graphics Mode row (Vanilla, Enhanced, RTX) at the top of the F10 screen, changed while playing.

**Architecture:** `src/settings.cpp` works out the mode in effect and applies each row's own value or, in RTX, the default of the Enhanced rows. Vanilla makes `src/world_frame.cpp` leave every frame to the game, the way a paired snapshot's second half does. g2render tells the DLL once it knows what the card can do.

**Tech Stack:** C++17, the existing settings table and shared memory.

**Spec:** `docs/2026-12-23-modes-and-high-detail-design.md`, "Graphics modes".

## Global Constraints

- `[Graphics] Mode` = `vanilla`, `enhanced`, `rtx`; default `rtx`. It replaces the Ray-Traced Light row. Without the key, `[RayTracing] Enable=0` means `enhanced`.
- RTX on a card without DXR 1.1, or without `[Sky] Source=engine`, is Enhanced, with its settings usable.
- Grey rows keep their values and say why. VSync works in every mode.
- RTX uses the defaults of: grass, density, distance, wind, clouds, glow, tonemapping, water. Exposure stays adjustable (brightness is about the screen, and the spec does not list it).
- Camera steadiness and diagonal running stay in every mode.
- Every ini key: a README row.

## Review Focus

1. Switching to Vanilla with a packet under way, and back: no hang, no stale picture.
2. Starting in Vanilla: g2render has no device yet; the first switch away must work, and no false "no ray tracing" note may show.
3. g2render dies or restarts: the mode does not flip.
4. An old ini with `Enable=0`: Enhanced, and the file is not rewritten until the player changes the mode.
5. A level change in Vanilla, then Enhanced: the new level is drawn.

---

### Task 1: Vanilla frames

**Files:** `src/world_frame.{h,cpp}`; test `tests/test_rd.cpp`.
**Produces:** `void WorldFrameSetVanilla(bool on); bool WorldFrameVanilla();`

- [ ] Failing test `test_vanilla_leaves_every_frame_to_the_game`: on: two frames, not composited, nothing sent, also with no level polygon in view; off: composited again.
- [ ] Failing test `test_vanilla_with_a_packet_under_way`: a missed frame, Vanilla, the late answer, off: composited again.
- [ ] Implement; tests pass; commit.

### Task 2: The mode row

**Files:** `src/settings.{h,cpp}`, `src/settings_screen.cpp`, `src/ipc/g2ipc.h` (bit 5 of `upscalers`: known), `g2render/main.cpp`, `README.md`; test `tests/test_g2hook.cpp`.
**Consumes:** `WorldFrameSetVanilla`. **Produces:** `enum class GraphicsMode { Vanilla, Enhanced, Rtx }; GraphicsMode SettingsMode();` (the one in effect) and `void SettingsFrame();` (each frame: the card's abilities may have become known).

- [ ] Failing tests: `test_graphics_mode_row` (default RTX, first row, steps round), `test_old_ray_tracing_key_means_enhanced`, `test_rtx_uses_the_defaults_and_keeps_the_values`, `test_vanilla_greys_all_but_vsync`, `test_rtx_without_ray_tracing_is_enhanced`, `test_abilities_not_known_yet`; the two old ray-tracing tests become the quality test.
- [ ] Implement; tests pass; commit.

### Task 3: In the game

**Files:** `src/autotest.{h,cpp}` (`mode 0..2`), test `tests/test_g2hook.cpp`, `docs/phase4a-acceptance.md`.

- [ ] Failing parser test, implement.
- [ ] Session: the same place in RTX, Enhanced, Vanilla and RTX again; a load in Vanilla, then Enhanced; a start in Vanilla. Judge the pictures; logs without errors; the ini unchanged.
- [ ] Full suite, whole-branch review, fixes, merge, push.
