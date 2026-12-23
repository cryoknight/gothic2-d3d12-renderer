// Phase 1H: the frame's point lights, sorted into a grid of columns around the camera, for lights.hlsli.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

namespace g2r {
// words: [0] grid x, [1] grid z (world cm, float), [2] cell size (float), [3] lights;
// kLightCells^2 cells, first << 8 | count; the lights (8 words each); then the cells' light numbers
constexpr uint32_t kLightCells = 64, kLightList = 65536, kLightHead = 4, kLightAt = kLightHead + kLightCells * kLightCells,
                   kLightListAt = kLightAt + kG2MaxWorldLights * 8, kLightWords = kLightListAt + kLightList;
constexpr float kLightCell = 600.0f;
uint32_t BuildLightGrid(const WorldLight* lights, uint32_t count, const float cam[3], uint32_t* words);   // returns words used
}  // namespace g2r
