#pragma once
// The game's cobwebs are blurred pictures on flat polygons, drawn as effects. The pack has threads to draw in their place (tools/hd/web.py);
// the shader hangs them in two layers with some room between (effects.hlsl: Web).
#include <d3d12.h>
#include <stdint.h>
#include "ipc/g2ipc.h"
namespace g2r {
struct WebKind { const char* picture; float tile[2][4]; bool flat; };   // u0 v0 u1 v1 in the pack's picture, for each layer; u0 > u1: mirrored
struct WebDraw { D3D12_GPU_DESCRIPTOR_HANDLE srv; const WebKind* kind; float share; };   // share: how much of it is there, 0 .. 1
// Which cobweb a texture is, -1: none. An effect's texture comes without a name: known by its 32 x 32 level, which it has at any texture detail
int WebOf(const TexRecord& r, const uint8_t* payload);
const WebKind& WebKindAt(int web);
}  // namespace g2r
