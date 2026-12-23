# Phase 1H: Particles and Effects Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, chosen by the user). Steps use checkboxes.

**Goal:** g2render draws every particle, decal, trail, lightning bolt and glow: soft where they meet geometry, bright ones blooming.

**Architecture:** the engine turns every effect into pre-transformed (XYZRHW) blended polygons. ddraw.dll catches those draws after
the composite, turns their corners back into world space (depth = 1/rhw, inverse of the frame's view and projection) and sends
them with the next packet, one frame late like the static objects. g2render draws them after the see-through objects.

**Tech Stack:** C++17, D3D12, HLSL 5. **Spec:** `docs/2026-12-16-full-takeover-design.md`, section 6. Deviation: polygons are caught at
the Direct3D layer instead of reading each emitter's particle list - it covers all effect classes with the game's exact look.

## Global Constraints
- `[Effects] Source=engine|stream` (README row). No GD3D11 code. No engine calls from Present.
- The game's own draw is dropped only on a composited frame whose packet carried effects, or when none were on screen the frame before.
- Draw order is kept as the engine sorted it.

## Review Focus
1. The first frame of an effect (nothing captured yet): it may start one frame late, never flicker.
2. A missed frame or back-off: the game's own effects show. No doubles, no gaps.
3. More polygons than the region holds: the rest stays with the game.
4. Effects in the inventory's little world, menus, HUD and text (also XYZRHW): never captured.
5. A texture g2render does not have yet, or freed on a level change: the draw stays with the game.

### Task 1: Measure (probe)
**Files:** `src/d3d7/d3d7.cpp`, `src/probe1e.*`.
- [x] Census of XYZRHW draws inside the world render by phase, blend, depth state, texture, with a sample corner (z, rhw, diffuse, specular).
- [x] In-game: town by day and night, monastery, forest. Check 1/rhw against the frame's projection.

### Task 2: Capture
**Files:** create `src/effect_frame.h/.cpp`; modify `src/d3d7/d3d7.cpp`, `src/world_frame.cpp`, `src/texture_feed.*`, `src/ipc/g2ipc.h`; test `tests/test_rd.cpp`.
**Interfaces:** `struct EffectVertex { float pos[3]; uint32_t color; float uv[2]; float fog; }`, `struct EffectDraw { uint32_t texId, first, count, blend; }`.
- [x] Test: a corner projected with a known camera comes back at its world position (0.1 cm at 50 m).
- [x] Test: captured in frame N, in the packet of N+1, dropped from the stream then; not dropped on a missed frame; overflow stays with the game.
- [x] Test: draws outside the world render, without depth test, or with an unsent texture are not captured.

### Task 3: Draw
**Files:** create `g2render/effects.h/.cpp/.hlsl`; modify `g2render/world.cpp`, `build_render.bat`; test `tests/test_g2render.cpp`.
- [x] Test: alpha and additive quads give the expected pixel; behind geometry they are hidden; near geometry they fade (soft edge); fog applied.
- [x] Implement: one vertex upload buffer per frame slot, one pipeline per blend mode, scene depth read for the soft fade.

### Task 4: Glow
**Files:** `g2render/bloom.*`, `post.hlsl`.
- [x] Test: a bright additive quad lights pixels around it; a scene without effects is unchanged to the last bit.
- [x] Implement: additive effects also into a half-size glow target, blurred by a down/up chain, added before the tone curve. `[Effects] Glow=1.0`.

### Task 5: Acceptance
- [x] Unattended pictures: torches, campfires, chimney smoke, spells, blood, by day and night; compare with the original; docs, review, merge, push.

## As built (changes to the tasks above)
- See-through level polygons (waterfalls, spray; 3D, fvf 142) are captured with the effects, drawn a hair nearer (EFFECT_LEVEL).
- A draw is dropped only if it was caught, the frame is composited and g2render had its texture when that frame's packet was sent.
- The level pass hides the backs of polygons, as the game does; the game's two-texture passes on solid level polygons (fvf 252) are
  dropped on composited frames and not reproduced (detail texture and shine).
- Sunless materials (stained glass) keep their constant light at night.
- Fog is computed in g2render. Only true billboards fade softly where they meet geometry; ONE/ONE effects do not.
- Added: `src/dyn_lights.*`, `g2render/lights.*`. Every engine light that is not static (lamps, torches, fires, spells) lights the level
  and grass per pixel: nearest 512 within 150 m, fading out with distance, sorted into a 64x64 grid of 6 m cells. Objects and
  characters keep the light the engine gives them. No shadows until Phase 3, which will trace this same list.
