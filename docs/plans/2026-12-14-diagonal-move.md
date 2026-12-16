# Diagonal Movement Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** holding forward (or back) together with strafe left/right makes the hero run diagonally: his body turns toward the summed direction and plays the normal run animation, while the camera keeps facing where the player aims; releasing strafe turns him back smoothly.

**Architecture:** input-level, no unverified engine addresses. Gothic reads keyboard and mouse through DirectInput 7 (`DINPUT.dll!DirectInputCreateEx`). We hook the device's GetDeviceState/GetDeviceData through the import and the device vtable. Task 1 only records (probe). Task 2 (designed from the probe data) hides the strafe key from the game while forward is held, turns the hero through the game's own mouse-turn path by adding mouse X counts, and rotates the rendered camera back about the hero by the same offset in the existing zCWorld::Render detour (draw_origin WorldRenderCameraBegin/End).

**Tech Stack:** C++ (MSVC, 32-bit ddraw.dll), plain exe tests (`run_tests.bat`).

**Spec:** user conversation 2026-12-14 (memory: "Diagonal movement"): forward + strafe add into one direction; body turns, normal run animation (Gothic cannot blend run and strafe animations); camera keeps the aimed facing; smooth turn back on release; own hero only.

## Global Constraints
- Never send keystrokes or steal focus; the user drives the game. Synthesised input exists only inside the game's own DirectInput reads.
- Install only while Gothic2.exe is closed; read both logs before relaunch.
- Every new ini key goes in the README.
- No GD3D11 code (GPL); values only.

## Review Focus
1. Game polls the keyboard buffered (GetDeviceData) instead of, or as well as, immediate (GetDeviceState) -> both recorded.
2. Mouse in DIMOUSESTATE (16 bytes) or DIMOUSESTATE2 (20 bytes) -> both sizes accepted.
3. GetDeviceData with a null buffer (peek/flush) -> no read.
4. Device lost / not acquired (call fails) -> nothing recorded from a failed call.
5. Several devices sharing one vtable -> told apart by the GUID they were created with.

---

### Task 1: Input and hero-motion probe

**Files:** Create `src/input_trace.h/.cpp`, `src/input_hook.h/.cpp`. Modify `src/camera_trace.h/.cpp`, `src/draw_origin.cpp`, `src/g2hook.cpp`, `build.bat`, `build_test.bat`, `README.md`. Test: `tests/test_g2hook.cpp`.

**Interfaces (produces):**
- `struct InputFrame { uint8_t held[8]; int nHeld; int dx, dy; uint8_t buttons; };`
- `void InputTraceReset(); void InputNoteKeyboardState(const void* state, unsigned size); void InputNoteKeyboardEvents(const void* data, unsigned objSize, unsigned count); void InputNoteMouseState(const void* state, unsigned size); void InputNoteMouseEvents(const void* data, unsigned objSize, unsigned count); InputFrame InputTake();`
- `bool InstallInputHook(HMODULE exe);` ([Debug] InputTrace, default 1)
- `CameraTraceSample(camera, player, seconds, const InputFrame* input)`; CSV gains `playerX,playerZ,heroAtX,heroAtZ,keys,mdx,mdy,mbtn`.

- [ ] Tests: test_input_keyboard_state_lists_held_keys, test_input_keyboard_events_track_down_up, test_input_mouse_state_sums_deltas (16 and 20 byte states), test_input_mouse_events_sum_deltas, test_input_ignores_null_buffers, test_camera_trace_records_hero_and_input. Watch them fail.
- [ ] Implement; suite green; build; install; commit.
- [ ] Session: stand still 2 s; run forward 3 s; strafe right 3 s; hold forward + strafe right 3 s; turn 90 deg with the mouse; snapshot (Ctrl+Shift+F12). Also tell which keys are used for forward and strafe.

### Task 2: Diagonal run (designed from Task 1 data; plan amended before coding)
