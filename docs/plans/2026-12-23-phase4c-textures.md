# Phase 4C: Enlarged textures with relief - Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, as the earlier stages).

**Goal:** With High-Detail Models on, every surface shows an enlarged texture and bumps that react to sun and lamps.

**Architecture:** `tools/hd/enlarge.py` makes two files per texture from the player's own archives: the enlarged picture (BC7)
and its relief (BC5, half that size). g2render asks for them by name when the game's texture is drawn, copies them a few a
frame, and lets the finer levels come in over half a second by a level limit in the shader. Rays keep the game's textures. The
relief changes no surface direction the light filter sees: it is written to a target of its own and applied when light and
textures are put together, from the sun, the lamps and the probes around the place.

**Tech Stack:** as 4B, plus Real-ESRGAN (ncnn/Vulkan) and texconv, both run from `build\tools`, neither in the repo.

**Spec:** docs/2026-12-23-modes-and-high-detail-design.md (4C). The user approved both downloads and all further steps, 2026-12-23.

## Global Constraints

- As 4B: nothing made from the game's art is committed; a missing or broken file leaves the original; original in Vanilla.
- Up to 256 pixels four times, 512 and 1024 twice, larger ones not. Tiling edges keep tiling; holes keep their share.
- Menu art, fonts, maps, sky, water and effects stay as they are. The mean colour of every place stays the original's.
- At most 2 ms more card time and 4 GB more video memory; past that budget further textures stay as they are.
- Changes fade; nothing pops. The builder can be stopped and continued, and redoes only what changed.

## Review Focus

1. The game reuses a texture address for another texture: the old enlarged picture must not appear on it (Task 2).
2. Level change and switching off and on while files load: nothing stale, nothing loaded twice (Task 2).
3. A mirrored or stretched mapping: bumps must not turn into dents (Task 3).
4. The builder is stopped in the middle of a batch, or a tool is missing: the pack stays usable, one clear message (Task 1).
5. Video memory runs short: originals stay, no failure, one log line (Task 2).

---

### Task 1: The builder

**Files:** Create `tools/hd/enlarge.py`; Modify `tools/hd/pack.py`, `tools/hd/build.bat`, `src/ipc/g2ipc.h` (`G2TEX_BC5 = 4, G2TEX_BC7 = 5`, pack only)

**Produces:** `textures\<NAME>.g2t` (BC7) and `textures\<NAME>#R.g2t` (BC5: x, y of the direction, along u and v), full mip chains.
`python enlarge.py --selftest`: colours kept (each original texel's mean within 3 of 255), a wrapped edge differs no more than the
inside, holes keep their share in every level, relief of a made-up dome points outwards, stop and continue redoes nothing.

- [ ] failing selftest, then code, then the whole pack in the background; sample sheet looked at

### Task 2: Loading and drawing

**Files:** Modify `g2render/hd_pack.{h,cpp}`, `g2render/world.cpp`, `world.hlsl`, `vobs.hlsl`; Test `tests/test_g2render.cpp`

**Interfaces:** `void HdWantTexture(const char* name)`, `bool HdTakeTexture(HdTexture* color, HdTexture* relief)`, `bool HdHasTexture(const char*)`;
`struct TexDraw { UINT slot; uint32_t bits; }`, `TexDraw DrawTex(uint32_t id)` used by every scene draw. Bits 27-31 of `alphaTest`: relief on, level limit
in quarters. Relief sits in the slot after its picture.

- [ ] tests: drawn sharper once there and original after switching off; no jump between frames; reused address; budget of 0 keeps the original
- [ ] code; suites

### Task 3: Relief in the light

**Files:** Create `g2render/relief.hlsli`; Modify `gbuffer.hlsli`, `world.hlsl`, `vobs.hlsl`, `rt_light.hlsl`, `rt_light.cpp`, `world.cpp`; Test `tests/test_g2render.cpp`

- [ ] tests: a slope facing the sun is brighter and one facing away darker, in both modes; the same with mirrored coordinates; flat relief changes nothing
- [ ] code; suites

### Task 4: In the game

- [ ] same spots off and on, day and night, both modes, close and far, faces and armour; colours, repetition, shimmer while moving
- [ ] time, video memory, load time into `docs/phase4c-acceptance.md`; review, fixes, merge, suite, scan, push
