// Sends the static world's textures to g2render through the blob's texture ring (layout in src/ipc/g2ipc.h).
// A texture is identified by its zCTexture*; its pixels come from the DirectDraw surface at zCTexture+0xD4.
// A tracked texture is (re)sent when its surface pointer changes or the surface was re-filled (Unlock).
#pragma once
#include <stdint.h>
#include <unordered_set>
#include <vector>
#include "ipc/g2ipc.h"

// Fills r->w/h/levels/fmt and *bytes (all levels, packed) from a surface; false if it holds no pixels yet.
using TexReader = bool (*)(void* surface, TexRecord* r, std::vector<uint8_t>* bytes);
void TextureFeedSetReader(TexReader reader);
// Asks the engine to load a texture that has no surface: rooms the game does not draw never load theirs.
using TexLoader = void (*)(uintptr_t texId);
void TextureFeedSetLoader(TexLoader loader);
void TextureFeedLoadWanted();   // calls the loader; never inside Flip: the engine holds its texture flag there and would wait for itself
size_t TextureFeedTrackedCount();
void TextureFeedReset();                     // forget tracked textures and what was sent
void TextureFeedTrack(uintptr_t texId);      // a zCTexture* the world uses
// Phase 1H: textures of effects are only known by the surface bound: their id is the surface | 1.
void TextureFeedSentSurfaces(std::unordered_set<uint32_t>* out);   // those g2render has
bool TextureFeedSent(uintptr_t texId);       // tracked, and its pixels are in the ring (g2render has or will have it)
void* TextureSurface(uintptr_t texId);       // its DirectDraw surface (zCTexture+0xD4), null if none/unreadable
void TextureFeedDirty(void* surface);        // a texture surface was written (Unlock)
void TextureFeedFlushTo(uint8_t* ringRegion);   // writes pending records into the ring (TexRingHeader at the start)
void TextureFeedPause(bool on);              // Vanilla: g2render reads nothing; changes are only remembered
void TextureFeedFlush();
// Diagnostics: the reader names why a surface had no readable pixels (a static string).
void TextureFeedNoteReadFailure(const char* why);
// Tracked textures never sent after waiting >= minFlushes flushes: counts by reason, and the first 8 of them.
struct TexFeedUnsent { uint32_t noSurface, unreadable; int n; uint32_t id[8]; const char* why[8]; };
TexFeedUnsent TextureFeedUnsent(uint32_t minFlushes);                     // TextureFeedFlushTo the link's ring; nothing while the link is down
