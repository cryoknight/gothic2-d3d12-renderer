# Gothic II D3D12 — Stage design: full 3D takeover, with modern water, sky, vegetation and particles

Date: 2026-12-16. Builds on the main design `docs/2026-12-08-gothic2-d3d12-renderer-design.md` (architecture §6,
constraints §4, anti-goals §3 all still apply). This document records what the user decided for the next stage and
how it changes the phase order.

## 1. Intent and why

The user wants every graphical part of the game modernised: DLSS 4.5 and FSR 3, ray-traced lighting replacing the
baked lightmaps, and modern water, sky, vegetation and effects. Upscaling and ray tracing only work properly when
**every 3D thing is drawn by g2render from engine data**: anything the game still draws itself would stay at full
resolution with no motion vectors (smear/shimmer under DLSS/FSR) and would be invisible to the ray tracer (no
shadows, no reflections). So the takeover is finished first, and the parts that are to be modernised anyway (water,
sky, vegetation, particles) are built straight in their modern form instead of first being copied as the original.

Status today (master 1dabdd4): g2render draws the static world (1B) and static objects (1C). The game still draws,
through our D3D7 path: characters and animals, objects whose vertices the game moves itself (wind-animated trees and
plants, WORLD = identity draws), inventory/chest item previews, sky, water (blended world materials), particles,
decals and effects, and the 2D layer.

## 2. Goals (this stage)

In this order; each step ends with something the user plays and compares, as in Phases 1B/1C.

| Step | Deliverable | Look |
|---|---|---|
| 1D | Characters and animals: skeletal models (soft-skin meshes), heads/faces (morph meshes), armour and held/equipped items | Identical to the game (Classic lighting) |
| 1E | Vegetation and the remaining object kinds: wind-animated trees/bushes/grass, inventory/chest previews, any other WORLD = identity draws; denser grass/ground clutter around the player | Modern wind; clutter visual only |
| 1F | Water | Modern (§4) |
| 1G | Sky | Modern (§5) |
| 1H | Particles, decals, poly-strip effects (lightning, trails), spell/fire visuals | Modern (§6) |
| 2 | DLSS 4.5 SR + FSR 3 (upscaling; FSR 3 FG as the frame-gen fallback), frame generation, settings screen | |
| 3 | RT lighting replacing baked lighting (Classic kept as a mode) | |

After 1H, no 3D draw reaches the screen from the game: the D3D7 path carries only the 2D layer.

## 3. Decisions made by the user (2026-12-16)

- Everything 3D is drawn by g2render (option A: finish the takeover before upscaling/RT; no interim upscaling of
  game-drawn parts).
- The 2D layer (HUD, menus, inventory/dialogue panels, text, cursor, loading screens, Bink videos) stays as drawn by
  the game through our D3D7 implementation and is composited by g2render on top (after upscaling, so it stays sharp).
  The 3D content shown inside 2D screens (inventory/chest item models) moves to g2render.
- Characters: **A1** — each model's mesh sent once (bind pose, weights), bone matrices per frame, skinning on the GPU in
  g2render; morph meshes the same way with per-frame morph weights/frames.
- "I want EVERYTHING graphical to be modernised." Water explicitly: D3D12 effects, vertex ripples/waves,
  transparency, foam along water edges, occasional spray where water hits the shore.
- Settings screen for the upscalers (Phase 2) uses the game's own menu graphics (art style of Gothic's menus), not a
  generic overlay look.
- Order as in §2.
- Sky: **fully modern** (computed atmosphere, sun/moon, clouds), tuned so day and night still feel like Gothic; it does
  not keep Gothic's sky colours or cloud textures as its base. (Builder check answer.)
- **HDR rendering with filmic tonemapping comes in now** (step 1F at the latest, before the modern water/sky/effects
  are tuned), for the whole frame: the world and characters move to the new tonemapped look in this stage, slightly
  richer contrast and softer highlights, ahead of RT lighting. Output stays SDR (no HDR monitor). (Builder check
  answer.)
- **Frame rate during this stage may dip toward 72 fps** at native 1080p; effects are built at full quality now and
  DLSS/FSR + frame generation in Phase 2 bring it back to 144 fps. (Builder check answer.)

## 4. Water (1F)

- Surface: the world mesh's water polygons (blended water materials, currently skipped by world extraction and left
  to the game), re-tessellated in g2render so waves can move vertices; open sea/lake gets a finer grid near the camera.
- Waves: sum-of-waves or FFT displacement (builder's choice), calm on small ponds and rivers, larger on the open sea;
  rivers keep the game's flow direction (from the original UV scroll).
- Colour: depth-based absorption and scattering (shallow clear, deep dark), refraction of what is under the surface.
- Foam: along shorelines and around objects from the depth difference between the water surface and the ground,
  plus wave-crest foam on the sea.
- Spray: occasional spray particles where waves meet the shore (rate and size by wave height).
- Reflections: screen-space reflections with the sky as the fallback until Phase 3/4 brings RT reflections.
- Fallback: `[Water] Source=stream` keeps the game's own water.

## 5. Sky (1G)

- Physically based atmosphere (sun and moon direction from the game clock), sun/moon discs, stars at night, clouds
  (builder's technique), sunrise/sunset colours; weather (rain/snow/overcast) from the game's sky controller.
- Fog: the game's fog distance and colour drive our distance fog, so far geometry still fades as in the original
  (Phase 5 later adds volumetrics).
- The sky state (sun/moon direction and colour, ambient) is exposed for Phase 3 lighting.
- Fallback: `[Sky] Source=stream`.

## 6. Particles and effects (1H)

- Each emitter's live particle list from the engine per frame; drawn in g2render with soft depth fade (no hard edges
  where they meet geometry), correct sorting/blending, glow on bright emissive effects (fire, spells) via a bloom pass.
- Decals and poly-strip effects (lightning, weapon trails) drawn from engine data.
- Fallback: `[Effects] Source=stream`.

## 7. Approaches considered

Order:
- **A (chosen):** finish the takeover, then upscaling and RT. Longer before the first visible enhancement; no
  compromises.
- B: upscale now and draw the game's own parts at render resolution with estimated motion. Rejected: characters would
  look worse than the world, and RT would still need A.

Characters:
- **A1 (chosen):** mesh once + bones per frame, GPU skinning. Exact per-pixel motion for DLSS/FSR, cheap BLAS refit
  for RT, little data per frame.
- A2: copy the engine's skinned vertices every frame. Simpler, but heavy per frame, motion only by frame comparison,
  slow for RT.

Water/sky/particles:
- **Straight to modern (chosen):** no classic copy that would be thrown away.
- Classic copy first, modernise later: rejected as double work; the game's own drawing (`Source=stream`) already is
  the classic reference and fallback.

## 8. Constraints (carried and new)

- Anti-goals of the main design: keep the Gothic look (no oversaturated, plastic, generic look); the game must stay
  playable at every step; menus, inventory, dialogue, cutscenes and videos keep working; no game-logic changes.
- Performance target unchanged: 1080p, ~72 fps real on the RTX 4060 Ti before frame generation (so 144 fps with 2x).
  During this stage (before Phase 2) the game may dip toward 72 fps at native 1080p (user, 2026-12-16); 1D and 1E,
  which add no new effects, should still hold today's 144 fps (current: 144 fps flat, g2render ~3.8 ms).
- Each step has its own `[Section] Source=engine|stream` switch, default `engine` once accepted, and a fallback to the
  game's draws for any frame g2render cannot deliver in time (as Phases 1B/1C).
- Every new ini key goes in the README. Snapshot key: Keypad minus. Install only while the game is closed.
- Copy no GD3D11 code; use it as a map of engine structures only.

## 9. Calls made by me (correctable)

- 1D draws characters with the same Classic lighting the world uses now; their modern look comes with Phase 3 (RT
  lighting/shadows) and Phase 7 (smoothing).
- Animation of off-screen models: whatever the engine animates is what we draw (we draw what the engine renders this
  frame, as today); extending to models the engine culls is deferred to the draw-distance phase.
- Grass clutter is placed on ground materials picked by texture name lists (builder tunes), visual only.
- Screen-space reflections on water are a stopgap until RT reflections.
- The Phase 2 settings screen is drawn by g2render in the game's menu art (menu background, font and button textures
  taken from the game's own textures), opened with F10, and blocks game input while open.

Settled by me after the builder check (correctable):
- **Late frames in modern sections:** water, sky and particles never fall back to the game's own drawing for single
  frames (that would flicker between the modern and the original look). A frame g2render cannot deliver in time
  re-presents the last delivered frame instead; `Source=stream` stays a whole-session switch only.
- **Off-screen characters:** 1D hooks the model registry and keeps models within a radius around the player animated
  and known to g2render even when the engine would cull them (needed by Phase 3/4 shadows and reflections; avoids
  reworking the 1D hooks later). Drawing them beyond the engine's own range stays with the draw-distance phase.
- **Underwater:** 1F also covers the view from below the surface (surface seen from underneath, underwater fog,
  absorption and colour), modern like the rest; the camera-in-water test comes from the engine.

## 10. Left to the builder

- Engine structures and hooks for skeletal models, morph meshes, node matrices, equipped/held items, sky controller,
  water materials, particle emitters, decals and poly strips (verify every address against the 2.6 fix exe; probe
  first, read-only).
- IPC layout extensions (mesh ring, per-frame bone/morph/particle regions) and budgets.
- Wave model, cloud technique, foam/spray parameters, grass density and its draw distance.
- How each step is split into tasks and acceptance sessions.

### Settings screen (Phase 2), requested by the user

- **Grass Distance** slider (2026-12-22): sets `[Clutter] Radius`, 10 to 200 m, default 120; applies at once.

### Phase 3 lighting, requested by the user (2026-12-22)

- Every in-game flame, lamp, torch, fire and similar effect is a ray-traced light source, **instead of the baked lightmaps**.
  Lights fade smoothly with distance and never switch on or off in view. Test: each light the engine places (lamps, fireplaces,
  torches, candles, forges, spells) is in the list g2render traces, and a flame without an engine light gets one of its own.

## 11. Requested for after the full plan (user, 2026-12-22; not designed yet)

After Phase 3, as options in the settings screen, which the user calls the Enhanced Settings panel:

- **Graphics mode:** a choice between Vanilla, Enhanced and RTX. Enhanced and RTX exclude each other: choosing RTX
  disables the Enhanced settings, and choosing Enhanced disables RTX.
- **High-detail models:** a toggle for higher-poly meshes and better textures for everything (landscape, trees,
  plants, animals, characters, items): more realistic, but keeping the tone of the game.

Open, to settle when this is designed:
- whether the high-detail models can also be used in RTX mode;
- whether Vanilla means the game's own drawing (`Source=stream`) or g2render with the original look;
- where water, sky, wind, grass and DLSS/FSR belong among the modes;
- how the high-detail assets are made. Files derived from the game's own art are not committed to this public repo.
