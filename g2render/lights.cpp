#include "lights.h"
#include <math.h>
#include <string.h>
#include <vector>

namespace g2r {
uint32_t BuildLightGrid(const WorldLight* lights, uint32_t count, const float cam[3], uint32_t* words) {
    if (count > kG2MaxWorldLights) count = kG2MaxWorldLights;
    // whole cells: the grid does not slide under the level as the camera moves
    const float at[3] = {(floorf(cam[0] / kLightCell) - kLightCells / 2) * kLightCell, (floorf(cam[2] / kLightCell) - kLightCells / 2) * kLightCell, kLightCell};
    memcpy(words, at, 12);
    words[3] = count;
    memcpy(words + kLightAt, lights, count * sizeof(WorldLight));
    static std::vector<std::vector<uint32_t>> cells(kLightCells * kLightCells);
    for (auto& c : cells) c.clear();
    for (uint32_t i = 0; i < count; ++i) {
        const WorldLight& l = lights[i];
        const float lo[2] = {(l.pos[0] - l.range - at[0]) / kLightCell, (l.pos[2] - l.range - at[1]) / kLightCell};
        const float hi[2] = {(l.pos[0] + l.range - at[0]) / kLightCell, (l.pos[2] + l.range - at[1]) / kLightCell};
        if (!(hi[0] >= 0 && hi[1] >= 0 && lo[0] < kLightCells && lo[1] < kLightCells)) continue;   // also not a number
        const int last = kLightCells - 1;
        const int x0 = (int)fmaxf(lo[0], 0), z0 = (int)fmaxf(lo[1], 0), x1 = (int)fminf(hi[0], (float)last), z1 = (int)fminf(hi[1], (float)last);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) cells[z * kLightCells + x].push_back(i);
    }
    uint32_t n = 0;
    for (uint32_t c = 0; c < cells.size(); ++c) {   // nearest lights first. The list has room for far more than any level needs
        uint32_t k = (uint32_t)cells[c].size();
        if (k > 255) k = 255;
        if (k > kLightList - n) k = kLightList - n;
        words[kLightHead + c] = n << 8 | k;
        if (k) memcpy(words + kLightListAt + n, cells[c].data(), k * 4);
        n += k;
    }
    return kLightListAt + n;
}
}  // namespace g2r
