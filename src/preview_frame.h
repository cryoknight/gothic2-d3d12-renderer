// Phase 1E: inventory, chest and trade previews. The engine draws each item outside the world pass into a small
// viewport; g2render renders the same item into a cell of the shared preview atlas (one frame late, like the vobs),
// and once that cell is on the atlas the item's first draw becomes one quad from the cell and its other draws go.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"
#include "vob_frame.h"

enum class PreviewAction { Stream, Quad, Drop };
struct PreviewQuad {
    uint32_t cell;
    int dst[4];                   // left, top, right, bottom in render-target pixels (the draw's viewport)
    int src[4];                   // left, top, right, bottom in atlas pixels (the cell's top-left part)
};

// the late flush draws items of the inventory and things in the world: the world's view is wider than half the screen
inline bool PreviewIsWorldView(uint32_t viewWidth, uint32_t screenWidth) { return viewWidth * 2 > screenWidth; }
void PreviewFrameReset();
void PreviewFrameEnable(bool on);   // [Previews] Source=engine
bool PreviewFrameEnabled();
// A non-blended static-mesh draw. Previews (not the world pass, viewport w and h <= kG2PreviewCell) get a cell keyed
// by (vob, visual, viewport position); proj is the draw's PROJECTION, vp its viewport (x, y, w, h). Quad: draw q instead of this draw;
// Drop: a later draw of an item already replaced this frame; Stream: draw as is.
PreviewAction PreviewFrameNote(const VobDraw& d, const float proj[16], const float vp[4], PreviewQuad* q);
// The previews noted in the last finished frame whose mesh is in g2render, projection remapped onto their cell.
uint32_t PreviewFrameCommit(PreviewInstance* slot, uint32_t cap);
void PreviewFrameCover();     // the packet with the committed previews was composited: their cells are on the atlas
void PreviewFrameUncover();   // a new frame: nothing on the atlas counts until its packet is composited
void PreviewFrameEndFrame();  // Present: cells of previews absent for 2 frames are freed
int PreviewFrameCellOf(const void* vob, const void* visual);   // -1: none
