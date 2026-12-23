# Phase 4E, group 1: Broad-leaved trees - Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, as the earlier stages).

**Goal:** With High-Detail Models on, the big broad-leaved trees have round limbs, real branches and single leaves, as objects and in the level.

**Architecture:** `tools/hd/leafy.py` keeps the original's trunk (made round), grows branches from it to where the original's leaf pictures
show leaves, and hangs maple twigs (rendered by Blender) there; four distance versions. The pack says of each model whether it carries needles
or leaves; the level's trees are matched by their own kind only. Leaves of detailed trees right in front of the camera thin out.

**Spec:** docs/2026-12-23-modes-and-high-detail-design.md (4E). Same height, outline and mean colour as the original.

## Global Constraints
- All high detail together: at most 2 ms and 4 GB video memory more. No pops. Rays meet the original.
- A bush, hedge or creeper of the level is never replaced by a tree. Leaves that stay keep the wood they hang on.
- Nothing made from the game's art goes into the repository.

## Review Focus
1. A fir in the place of a broad-leaved tree or the other way round; two trees in one place; a crown left without its trunk.
2. A pack of the older format: the original trees, no crash.
3. The camera inside a crown: the player stays visible; nothing thins out farther away, nor on original leaves.
4. Models or textures missing in part.
5. Loading a level while the search runs.

### Task 1: Leaves in front of the camera
**Files:** Modify `g2render/dissolve.hlsli`, `world.hlsl`, `vobs.hlsl`; Test `tests/test_g2render.cpp`
- [ ] test: a detailed leaf card 60 cm away is gone, at 2 m partly there, at 4 m whole; an original one at 60 cm whole

### Task 2: The models
**Files:** Create `tools/hd/leafy.py`, `tools/hd/maple.py`; Modify `tools/hd/pack.py`, `build.bat`
- [ ] self-test: height and width as the original, lowest leaves no lower, triangle limits, file round trip, stamp covers the new models

### Task 3: In the level
**Files:** Modify `g2render/hd_pack.{h,cpp}`, `tree_match.{h,cpp}`, `world.cpp`; Test `tests/test_g2render.cpp`
- Produces: `HdModel::foliage` (WORLD_NEEDLES or WORLD_LEAVES), pack format 2
- [ ] tests: a broad-leaved tree in the level found; a fir beside it still a fir; a bush stays; format 1 refused with a message
- [ ] unmatched big crowns: one of the same height and width

### Task 4: In the game
- [ ] same spots off and on, near and far, day and night; time and memory; `docs/phase4e1-acceptance.md`; README; review; merge; push
