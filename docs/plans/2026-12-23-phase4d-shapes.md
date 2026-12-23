# Phase 4D: Rounded shapes - Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native, as the earlier stages).

**Goal:** With High-Detail Models on, what is meant to be round looks round: barrels, pots, tools, weapons, animals, people.

**Architecture:** On a thread of its own g2render finds which edges of a mesh are bent (`shape.cpp`): by the angle between the faces and the
shading at their ends for objects, by the shading alone for what moves its points every frame. The graphics card divides the triangles
(hull and domain shader, `shape.hlsl`) as finely as the bend needs on the screen, so nothing is made for what is far away and no distance
version can pop. Both triangles at an edge get the same curve. Rays meet the original mesh; shadow rays start as far outside as the point moved.

**Spec:** docs/2026-12-23-modes-and-high-detail-design.md (4D). Needs no pack: the switch is there without one.

## Global Constraints
- Sharp edges stay sharp; boxes, planks, blades and leaves keep their shape. No gaps. The level mesh is not touched.
- At most 2 ms more card time together with 4B and 4C. Changes fade over half a second; nothing pops.

## Review Focus
1. Gaps between neighbouring triangles, also where textures or parts of a body meet, and where one long edge meets two short ones.
2. A mesh replaced or a level changed while its shape is being worked out: never another mesh's curves.
3. Heads whose points move every frame, scaled or mirrored objects, plants in the wind.
4. Thin things (blades, cloth, paper) must not swell or fold.
5. Motion vectors and shadows of the moved points.

### Task 1: Which edges are bent
**Files:** Create `g2render/shape.{h,cpp}`; Test `tests/test_g2render.cpp`
- [ ] tests: barrel round within 4 mm and closed, box and faceted column untouched, leaves flat

### Task 2: Drawing
**Files:** Create `g2render/shape.hlsl`; Modify `world.cpp`, `main.cpp`, `build_render.bat`; Test `tests/test_g2render.cpp`
- [ ] tests: an object's and a skinned barrel's outline wider when on, as before when off, box the same; replaced mesh; no hole in a closed body

### Task 3: In the game
- [ ] same spots off and on: objects, people close up, animals, weapons, inventory; exceptions by name; time; `docs/phase4d-acceptance.md`; review; merge; push
