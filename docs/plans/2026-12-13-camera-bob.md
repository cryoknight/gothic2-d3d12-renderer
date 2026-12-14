# Camera bob removal Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Remove the up-and-down camera bob while walking; keep horizontal follow, turning and slopes as sharp as now.

**Architecture:** `zCWorld::Render(zCCamera&)` (already hooked in src/draw_origin.cpp) calls `zCCamera::Activate`
at 0x62178A / 0x621879, which builds the view from the camera's connected vob (`zCCamera+0x920`). The detour
replaces that vob's world Y (`zCVob+0x58`, trafo row 1 column 3) with a smoothed Y for the duration of the original
call and restores the raw Y afterwards (only if nobody wrote it meanwhile). Game logic, AI and sound never see the
smoothed value; every draw of the frame (stream and g2render, which reads the same vob during zCBspTree::Render)
does.

**Tech Stack:** C++ (32-bit ddraw.dll), existing hook set, test_g2hook.

**Spec:** user decision 2026-12-13 (memory `gothic2-d3d12-renderer`, "Camera bob ... option 2"): DLL hook that
smooths only vertical camera motion; stairs/slopes/jumps eased, not lagging; ini switch to turn it off.

## Global Constraints
- Every new ini key goes in the README. Install only with Gothic2.exe closed.
- Never change the camera vob's stored position outside the original `zCWorld::Render` call.
- Units are engine units (cm).

## Filter (src/camera_smooth.h/.cpp)
`struct CamSmooth { bool init; float level, vel, raw; };`
`float CamSmoothStep(CamSmooth* s, float rawY, float dt)`:
- snap (output = raw, state reset) when not initialised, `dt <= 0 || dt > 0.25 s`, or `|raw - last raw| > 150`
  (cut, teleport, load).
- `level` = exponential low-pass of raw, tau 0.18 s; `vel` = low-pass of raw velocity, tau 0.5 s (averages the bob,
  keeps slope/stair velocity); output = `level + vel * 0.18` (removes the low-pass lag on a steady slope),
  clamped to `raw ± 40`.

## Tasks
### Task 0 (added): camera trace
- [x] `src/camera_trace.*`: every zCWorld::Render records camera vob position, at/up axes and player Y (ring of 2880); a snapshot writes `<stem>-camera.csv`. Tests test_camera_trace_reads_camera_vob, test_camera_trace_keeps_last_samples. The filter below is tuned on that data.

### Task 1: filter, hook wiring, ini, README
- [ ] Tests (test_g2hook): `test_cam_smooth_flattens_walk_bob` (8 cm 2.5 Hz bob on flat ground at 144 fps:
  settled output amplitude <= 35% of input); `test_cam_smooth_follows_slope` (150 cm/s climb + bob: settled
  |output - ramp| <= 4); `test_cam_smooth_snaps_on_cut` (+500 jump: output == raw at once; dt 1 s: output == raw);
  `test_cam_smooth_never_far_from_raw` (30 cm stair step: |output - raw| <= 40 at all times, within 1 cm after 1 s).
- [ ] Watch them fail against a stub; implement; suite green.
- [ ] Hook: `CameraSmoothBefore(cam)` / `CameraSmoothAfter()` around the original in `D_WorldRender`; state per
  connected vob (4 slots, LRU) so an inventory/preview camera does not reset the player camera.
  `DrawOriginInstall` installs the zCWorld::Render hook also when `[Camera] SmoothVertical=1` (default 1).
  If the engine probe owns that hook, log that smoothing is off.
- [ ] Log per 3600 frames: raw vs smoothed vertical frame-to-frame jitter (mean |second difference|), so a session
  shows the bob removed.
- [ ] README row `[Camera] SmoothVertical`. Commit, build, install.

### Task 2: user session
- Walk, run, stairs, slopes, jump, a dialogue. Accept when the user sees no bob and no lag; the log's
  "camera-vob view vs the draw's WORLD*VIEW" check must stay ~0 (g2render and the game agree on the camera).

## Review Focus
1. Engine writes the camera vob Y inside zCWorld::Render → the restore must not clobber it (restore only if unchanged).
2. Several zCWorld::Render calls per frame (inventory preview) → separate filter state per camera vob.
3. Loading, cutscene cuts, teleports → snap, never glide across the map.
4. Game paused or alt-tabbed (long dt) → snap.
5. Camera vob pointer null/freed → SEH-guarded reads; no smoothing that frame.
