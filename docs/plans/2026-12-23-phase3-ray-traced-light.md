# Phase 3: Ray-Traced Light Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, already chosen). Steps use checkboxes.

**Goal:** the level, objects and characters are lit by the sun, the moon, the sky and every flame and lamp through traced rays, instead of by the baked light.

**Architecture:** with `[RayTracing] Enable=1` the solid passes of g2render write a G-buffer (texture colour, normal, material flags) instead of a lit colour. A compute pass with inline ray queries (DXR 1.1, shader model 6.5, compiled at build time with the Windows SDK's dxc) makes the light: sun or moon, local lights, and the bounced light from a grid of probes around the camera. The light is smoothed over time and space apart from the texture colour, then multiplied with it; fog, sky, water, glass and effects follow as today.

**Tech Stack:** D3D12, DXR 1.1 ray queries, HLSL 6.5, existing g2render and shared memory.

**Spec:** `docs/2026-12-16-full-takeover-design.md` (section "Phase 3 lighting"), `docs/2026-12-08-gothic2-d3d12-renderer-design.md` 6.2.

## Global Constraints

- "Every in-game flame, lamp, torch, fire and similar effect is a ray-traced light source, **instead of the baked lightmaps**."
- "Lights fade smoothly with distance and never switch on or off in view." Interiors seen through doorways do not darken or pop with distance.
- A card without DXR 1.1, or `Enable=0`, keeps the present light. No failure of the ray tracer may cost the picture.
- Look: modern, but the same place at the same hour: nights stay readable, rooms with a lamp are warm, caves are dark but not black.
- Budget on the user's RTX 4060 Ti at 1080p native: the whole of g2render at most 10 ms.
- New ini keys: README row and settings screen row (the table in `src/settings.cpp`).
- Public repo: nothing derived from the game, no NVIDIA/AMD files.

## Review Focus

1. A light at the edge of the range, or the 513th light: fades, never switches.
2. Level change, load, teleport: no light of the old place in the new one (history and probes start over).
3. Leaves, fences and grates cast shadows with holes; swaying trees do not shimmer.
4. Characters off screen or behind the camera still cast shadows when they are near.
5. Acceleration structures while the level is replaced or memory is short: the frame falls back to the present light, no removed device.

---

### Task 1: The scene the rays see

**Files:** create `g2render/rt_scene.{h,cpp}`, `g2render/rt_common.hlsli`; modify `g2render/world.cpp`, `build_render.bat`; test `tests/test_g2render.cpp`.

**Interfaces, produces:** `bool RtAvailable()`; `void RtWorldLoaded(...)`; `void RtFrame(cl, packet, instances, models)` builds the top level; `D3D12_GPU_VIRTUAL_ADDRESS RtTlas()`; bindless vertex, index and texture tables with `struct RtGeometry { uint vb, ib, tex, flags; }`.

- [ ] Failing test `test_ray_hits_level_object_and_character`: a debug compute pass traces 64x64 primary rays; distances match the raster depth within 0.1 % for a level triangle, a moved object and a skinned model.
- [ ] Failing test `test_ray_passes_through_a_hole`: an alpha-tested texture, half empty: the ray goes through the empty half.
- [ ] Failing test `test_ray_scene_follows_a_level_change`: after world 2 loads no ray hits world 1.
- [ ] Level: compacted bottom levels per 100 m cell and material class (solid, with holes). Objects: one per mesh, instances from the packet. Characters: skinned by compute into a buffer, bottom level refitted each frame. Trees and grass: trees as drawn without wind, no grass.
- [ ] Suite, commit.

### Task 2: G-buffer

**Files:** `g2render/world.hlsl`, `vobs.hlsl`, `models.hlsl`, `world.cpp`.
**Produces:** targets `g_gAlbedo` (RGBA8: texture colour, a = flags/255), `g_gNormal` (RGB10A2 world normal).

- [ ] Failing test `test_gbuffer_holds_texture_and_normal` for the level, an object, a character and grass; `test_picture_without_ray_tracing_is_unchanged` compares with the present shaders' output pixel by pixel.
- [ ] Suite, commit.

### Task 3: Sun, moon and local lights

**Files:** create `g2render/rt_light.{h,cpp}`, `rt_light.hlsl`; modify `src/dyn_lights.cpp`.
**Consumes:** Tasks 1 and 2. **Produces:** `g_rtDirect` (RGBA16F light without texture colour).

- [ ] Failing tests: `test_wall_shadows_the_lamp` (light in front of the wall, none behind it), `test_sun_shadow_edge_softens_with_distance`, `test_baked_light_has_no_effect_with_ray_tracing`, and in test_g2hook `test_static_lights_are_sent_for_ray_tracing`, `test_flame_without_light_gets_one`, `test_light_strength_is_continuous_over_distance` (steps of 1 m from 0 to the reach: no step above 3 %).
- [ ] Local lights: every light of the pixel's grid cell weighs in; one is chosen per ray by its unshadowed strength (weighted reservoir), 2 rays per pixel; sun or moon 1 ray within its disc.
- [ ] Suite, commit.

### Task 4: Bounced light

**Files:** create `g2render/rt_probes.{h,cpp}`, `rt_probes.hlsl`.
**Produces:** `float3 ProbeLight(float3 pos, float3 normal)`: 3 nested grids of 24x12x24 probes (spacing 1.5, 6 and 24 m), 8x8 octahedral light and 16x16 distance each.

- [ ] Failing tests: `test_closed_room_is_dark_without_a_lamp`, `test_room_with_a_window_gets_daylight`, `test_red_wall_tints_the_floor`, `test_probes_do_not_leak_through_a_wall`, `test_new_level_starts_with_fresh_probes`.
- [ ] Hits are lit by sun, one local light and last frame's probes; the sky is what misses see. A small floor of ambient light keeps caves readable.
- [ ] Suite, commit.

### Task 5: Smoothing

**Files:** create `g2render/rt_denoise.{h,cpp}`, `rt_denoise.hlsl`.

- [ ] Failing tests: `test_light_is_steady_when_nothing_moves` (after 32 frames the spread between frames is below 1 %), `test_shadow_edge_survives_smoothing`, `test_moved_lamp_leaves_no_trail` (gone within 12 frames).
- [ ] Reprojection with the motion of Phase 2, rejection by depth and normal, moments, then 4 edge-aware passes led by variance.
- [ ] Suite, commit.

### Task 6: Everything else sees the light

**Files:** water, effects, previews and glass shaders; `src/settings.cpp`; README.

- [ ] Particles, water spray and glass take `ProbeLight`; water reflections trace a ray where the screen has no answer; previews keep the present light.
- [ ] Settings: `[RayTracing] Enable`, `Quality` (low, medium, high: rays and probe rate). Failing test first: `test_every_setting_is_in_the_readme` covers them; `test_ray_tracing_row_is_blocked_without_the_card`.
- [ ] Suite, commit.

### Task 7: Look and acceptance

- [ ] Unattended pictures with and without ray tracing: town by day, at dusk and at night, a tavern, a cave, the monastery, a forest, the temple, and a walk towards a lit doorway in steps of 2 m. Judge them as an art director: hour of day recognisable, faces readable, no blotches, no pops.
- [ ] `docs/phase3-acceptance.md`, one fresh whole-branch review, one fix pass, merge, suite, scan, push.
