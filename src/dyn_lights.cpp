#include "dyn_lights.h"
#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "g2_addresses.h"
#include "world_light.h"

namespace {
std::unordered_map<void*, std::unordered_set<void*>> g_lights;   // per world: the item views have their own
bool g_static = false;
constexpr uint32_t kStatic = 1;                                  // Light_Info bit 0: baked into the static light
struct Near { float dist; WorldLight l; };
std::vector<WorldLight> g_last;                                  // what the last packet carried, for the snapshot

bool Read(const void* vob, WorldLight* out) {   // false: static, dark, or gone bad
    __try {
        const uint8_t* p = (const uint8_t*)vob;
        uint32_t info, c;
        memcpy(&info, p + g2::Light_Info, 4);
        memcpy(&c, p + g2::Light_Color, 4);
        memcpy(&out->range, p + g2::Light_Range, 4);
        if (((info & kStatic) && !g_static) || !(out->range > 1 && out->range < 100000) || !(c & 0xFFFFFF)) return false;
        memcpy(&out->pos[0], p + g2::Vob_WorldPosX, 4);
        memcpy(&out->pos[1], p + g2::Vob_WorldPosY, 4);
        memcpy(&out->pos[2], p + g2::Vob_WorldPosZ, 4);
        for (int i = 0; i < 3; ++i) out->color[i] = ((c >> (16 - 8 * i)) & 255) / 255.0f;
        out->id = (uint32_t)(uintptr_t)vob;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}  // namespace

void DynLightsWantStatic(bool on) { g_static = on; }
void DynLightAdded(void* world, void* vob) { g_lights[world].insert(vob); }
void DynLightRemoved(void* world, void* vob) {
    auto i = g_lights.find(world);
    if (i != g_lights.end()) i->second.erase(vob);
}
void DynLightWorldGone(void* world) { g_lights.erase(world); }

static std::vector<WorldLight> g_flames;
void DynLightsFlames(const WorldLight* flames, uint32_t count) { g_flames.assign(flames, flames + count); }
uint32_t DynLightsCommit(WorldLight* out, uint32_t max, const float cam[3]) {
    const std::unordered_set<void*>* level = nullptr;
    for (auto& w : g_lights)
        if (!level || w.second.size() > level->size()) level = &w.second;
    if (!level || !max) return 0;
    static std::vector<Near> found;
    found.clear();
    for (void* v : *level) {
        Near n;
        if (!Read(v, &n.l)) continue;
        const float x = n.l.pos[0] - cam[0], y = n.l.pos[1] - cam[1], z = n.l.pos[2] - cam[2];
        n.dist = sqrtf(x * x + y * y + z * z);
        if (n.dist < kDynLightReach) found.push_back(n);
    }
    const size_t own = found.size();
    for (const WorldLight& f : g_flames) {
        auto dist = [&](const float at[3]) { const float x = f.pos[0] - at[0], y = f.pos[1] - at[1], z = f.pos[2] - at[2]; return sqrtf(x * x + y * y + z * z); };
        auto power = [](const WorldLight& l) { return (0.30f * l.color[0] + 0.59f * l.color[1] + 0.11f * l.color[2]) * l.range; };
        float has = 0;                                    // what the game's own lamps already give for it; cold ones are not its light
        for (size_t i = 0; i < own; ++i) {
            const float t = std::max(0.0f, std::min(1.0f, (dist(found[i].l.pos) - 100) / 200)), near1 = 1 - t * t * (3 - 2 * t);   // little by little: a light may be carried past
            if (found[i].l.color[0] >= found[i].l.color[2]) has += near1 * power(found[i].l);
        }
        const float d = dist(cam), all = power(f), rest = all > 0 ? 1 - has / all : 0;
        if (rest <= 0.02f || d >= kDynLightReach) continue;
        found.push_back({d, f});
        for (float& c : found.back().l.color) c *= rest;
    }
    std::sort(found.begin(), found.end(), [](const Near& a, const Near& b) { return a.dist != b.dist ? a.dist < b.dist : a.l.id < b.l.id; });
    const float reach = found.size() > max ? found[max].dist : kDynLightReach;
    const uint32_t count = (uint32_t)std::min<size_t>(found.size(), max);
    for (uint32_t i = 0; i < count; ++i) {
        out[i] = found[i].l;
        const float t = std::max(0.0f, std::min(1.0f, reach > 0 ? found[i].dist * 3 / reach - 2 : 1.0f));
        for (float& c : out[i].color) c *= 1 - t * t * (3 - 2 * t);
    }
    g_last.assign(out, out + count);
    return count;
}

void DynLightsDump() {
    for (const WorldLight& l : g_last) {
        char row[160];
        snprintf(row, sizeof(row), "#light,%08X,at %.1f %.1f %.1f,range %.1f,color %.3f %.3f %.3f", l.id, l.pos[0], l.pos[1], l.pos[2], l.range,
                 l.color[0], l.color[1], l.color[2]);
        LightDumpLine(row);
    }
}
