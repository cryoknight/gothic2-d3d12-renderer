// Learns how the engine lights the static world this frame: lightStat intensity (0..255, max channel of the
// polygon vertex's static light) -> the colour the engine actually draws that vertex with (the stream's diffuse).
// The engine maps static light through the sky controller's day/night table and adds dynamic lights on top; the
// vertex-lit set is one per-channel sky scale (colour = level x scale, session 1C-2); the lightmapped set
// learner keeps the per-level minimum (dynamic lights only brighten), follows darkening at once and rises slowly,
// so torch-lit samples barely move it. Set 0: vertex-lit polygons (fvf 0x142), set 1: lightmapped (0x242).
#pragma once
#include <stdint.h>

size_t LightPosCount();
void LightReset();                                           // a new world: forget positions and tables
void LightLearn(int set, int level, uint32_t argb);          // one sample for this frame
void LightFrameEnd();                                        // fold this frame's samples into the tables
const uint32_t* LightLut(int set);                           // 256 D3DCOLORs, alpha 0 = nothing learned yet

// Sampling the stream: world vertices are matched by exact position. A fixed 1/64 of positions is kept.
bool LightKeepsPosition(const float pos[3]);
// feature: the vertex's zCVertFeature in the game (diagnostics read its current lightStat / lightDyn), may be null
void LightAddWorldVertex(const float pos[3], uint32_t lightStat, bool lightmapped, const float* uv = nullptr,
                         const float* lmuv = nullptr, const void* feature = nullptr);
// A vertex drawn with a constant light: samples at this position teach nothing (nor those of polygons sharing it).
void LightExcludePosition(const float pos[3]);
// Learns from a draw's vertices (position at offset 0, diffuse at diffuseOffset); returns how many matched.
int LightSampleStream(const uint8_t* v, uint32_t stride, uint32_t count, uint32_t diffuseOffset, bool lightmapped);

// Diagnostics (Task 7): after LightDiagRequest, the next draw of each set logs up to 3 matched vertices - the
// stream's diffuse and texture coordinates next to the world's lightStat, uv and lightmap uv - plus `state`.
void LightDiagRequest();
bool LightDiagWanted(bool lightmapped);
void LightDiagLog(const uint8_t* v, uint32_t stride, uint32_t count, bool lightmapped, const char* state);
void LightLogTables();
// Snapshot diagnostics: the next frame (up to LightFrameEnd) writes every matched stream vertex to a CSV:
// set,x,y,z,ambiguous,stream diffuse,lightStat at extraction,feature lightStat now,feature lightDyn now
void LightDumpNextFrame(const wchar_t* path);
bool LightDumpActive();
void LightDumpLine(const char* line);   // dump frame only: one raw line (Phase 1C "#vob" rows)   // a dump is pending or being written this frame
// Dump frame only: one "#draw,<vertices>,<kept world positions among them>,<state>" row for a world-format draw.
void LightDumpDraw(const uint8_t* v, uint32_t stride, uint32_t count, const char* state);   // a few entries of both tables and how many levels are learned
