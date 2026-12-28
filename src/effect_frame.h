// Phase 1H: the engine's effects (particles, decals, trails, lightning, see-through level polygons). They reach
// Direct3D as blended triangle lists after the world, most of them already projected (XYZRHW). They are caught here,
// turned back into world space and sent with the next frame's packet, in the order the engine sorted them.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

struct EffectCamera { float view[16], proj[16], viewport[4]; };   // the frame's, row vectors; viewport x, y, w, h
struct EffectInput {
    const uint8_t* verts;
    uint32_t fvf, count;          // 0x144 (projected) or 0x142 (3D), triangle list
    const uint16_t* index;        // null: not indexed
    uint32_t indexCount;
    float worldView[16];          // 0x142 only
    const float* texMatrix;       // null: none; else row vectors, 2D
    uint32_t texId;               // 0: untextured
    uint32_t blend, srcBlend, dstBlend, zEnable, zFunc, zWrite, alphaTest, fog, cull;   // render states
    uint32_t op[2], arg1[2], arg2[2], nextOp, factor;   // stage 0 [0] colour [1] alpha, stage 1's colour op, TEXTUREFACTOR
};

void EffectFrameEnable(bool on);   // [Effects] Source=engine
bool EffectFrameEnabled();
void EffectFrameReset();
void EffectFrameBegin();           // a new frame: what was caught in the last one waits for the commit
// Catches a draw for the next packet. True when g2render has this frame's version too (its texture had arrived at the
// commit), so on a composited frame the game's own draw can go.
// Which untextured polygons are the dark panels the game closes far rooms' doorways with (WorldIsDoorway): g2render draws the rooms, so
// they are taken from the game and not drawn. Null: none.
void EffectFrameSetDoorways(bool (*isDoorway)(const float (*pos)[3], int n));
bool EffectFrameNote(const EffectInput& in, const EffectCamera& cam);
uint32_t EffectFrameCommit(uint8_t* slot, uint32_t* vertices);   // slot: EffectDraw[kG2MaxEffectDraws], EffectVertex[]; returns draws
void EffectFrameDump();   // snapshot: one "#effect" row per effect of the last frame, with its place in the world
