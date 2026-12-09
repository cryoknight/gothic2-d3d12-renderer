// Learns how the engine lights the static world this frame: lightStat intensity (0..255, max channel of the
// polygon vertex's static light) -> the colour the engine actually draws that vertex with (the stream's diffuse).
// The engine maps static light through the sky controller's day/night table and adds dynamic lights on top; the
// learner keeps the per-level minimum (dynamic lights only brighten), follows darkening at once and rises slowly,
// so torch-lit samples barely move it. Set 0: vertex-lit polygons (fvf 0x142), set 1: lightmapped (0x242).
#pragma once
#include <stdint.h>

void LightReset();                                           // a new world: forget positions and tables
void LightLearn(int set, int level, uint32_t argb);          // one sample for this frame
void LightFrameEnd();                                        // fold this frame's samples into the tables
const uint32_t* LightLut(int set);                           // 256 D3DCOLORs, alpha 0 = nothing learned yet

// Sampling the stream: world vertices are matched by exact position. A fixed 1/64 of positions is kept.
bool LightKeepsPosition(const float pos[3]);
void LightAddWorldVertex(const float pos[3], uint32_t lightStat, bool lightmapped);
// Learns from a draw's vertices (position at offset 0, diffuse at diffuseOffset); returns how many matched.
int LightSampleStream(const uint8_t* v, uint32_t stride, uint32_t count, uint32_t diffuseOffset, bool lightmapped);
