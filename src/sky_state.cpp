#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include "sky_state.h"
#include "g2_addresses.h"
#include "vob_probe.h"

namespace {
bool g_on = false;
float g_clouds = 1;
constexpr size_t kUnderwater = 0x4C, kPlanets = 0x5F4, kPlanetSize = 0x40, kRain = 0x69C;   // zCSkyControler_Outdoor

bool Copy(void* to, const void* base, size_t off, size_t n) {
    __try { memcpy(to, (const uint8_t*)base + off, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
float Clamp01(float x) { return x > 0 ? (x < 1 ? x : 1.0f) : 0.0f; }   // not a number: 0
// The planet's rest position turned about its axis by -angle, as the engine turns it.
bool Direction(const uint8_t* controller, int planet, float angle, float out[3]) {
    float v[6];   // position, rotation axis
    if (!Copy(v, controller, kPlanets + planet * kPlanetSize + 0x28, sizeof(v))) return false;
    const float *p = v, *k = v + 3;
    const float lp = p[0] * p[0] + p[1] * p[1] + p[2] * p[2], lk = k[0] * k[0] + k[1] * k[1] + k[2] * k[2];
    if (!(lp > 0.5f && lp < 2.0f && lk > 0.5f && lk < 2.0f)) return false;   // zero, wild or not a number
    const float s = -sinf(angle), c = cosf(angle), dot = (p[0] * k[0] + p[1] * k[1] + p[2] * k[2]) * (1 - c);
    const float cross[3] = {k[1] * p[2] - k[2] * p[1], k[2] * p[0] - k[0] * p[2], k[0] * p[1] - k[1] * p[0]};
    float len = 0;
    for (int i = 0; i < 3; ++i) { out[i] = p[i] * c + cross[i] * s + k[i] * dot; len += out[i] * out[i]; }
    len = sqrtf(len);
    if (!(len > 0.1f)) return false;
    for (int i = 0; i < 3; ++i) out[i] /= len;
    return true;
}
}  // namespace

bool SkyControllerIsOutdoor(const void* controller) {
    const void* vtable = nullptr;
    char name[48];
    if (!controller || !Copy(&vtable, controller, 0, sizeof(vtable)) || !VtableRttiName(vtable, name, sizeof(name))) return false;
    return strcmp(name, ".?AVzCSkyControler_Outdoor@@") == 0 || strcmp(name, ".?AVoCSkyControler_Barrier@@") == 0;   // the game's own, derived
}

bool ReadSkyState(const void* controller, SkyState* out) {
    memset(out, 0, sizeof(*out));
    const uint8_t* c = (const uint8_t*)controller;
    SkyState s = {};
    int underwater = 0, weather = 0;
    if (!c || !Copy(&s.time, c, g2::Sky_MasterTime, 4) || !Copy(&s.rain, c, kRain, 4) ||
        !Copy(&underwater, c, kUnderwater, 4) || !Copy(&weather, c, g2::Sky_WeatherType, 4)) return false;
    if (!(s.time >= 0 && s.time <= 1)) return false;
    s.rain = Clamp01(s.rain);
    s.snow = weather == 0 ? 1.0f : 0.0f;   // zTWeather: 0 snow, 1 rain (the engine rolls for lightning only at 1)
    // The engine's sun rises at 0.7 (4:48) and sets at 0.3 (19:12) but jumps back 90 degrees at noon; this one moves
    // evenly between the two. The moon is the engine's: up from 0.3 to 0.7.
    const float pi = 3.14159265f, fromNoon = s.time <= 0.5f ? s.time : s.time - 1;
    const float sun = fabsf(fromNoon) <= 0.3f ? pi * (0.5f + 0.5f * fromNoon / 0.3f) : pi * (1 + (s.time - 0.3f) / 0.4f);
    if (!Direction(c, 0, sun, s.sunDir) || !Direction(c, 1, (s.time - 0.3f) * 1.25f * 2 * pi, s.moonDir)) return false;
    s.on = underwater ? 0 : 1;             // under water no sky is drawn; its light still falls on the land
    *out = s;
    return true;
}

void SkyStateEnable(bool on, float clouds) { g_on = on; g_clouds = Clamp01(clouds); }
float SkyClock() {   // from the first call on, so that a float stays exact; the start differs, and with it the clouds
    static LARGE_INTEGER f = {}, t0;
    static double first;
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); first = (double)(GetTickCount64() % 2000000) / 1000; }
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (float)(first + (double)(t.QuadPart - t0.QuadPart) / (double)f.QuadPart);
}
static void (*g_source)(SkyState*) = nullptr;
void SkyStateSetSource(void (*source)(SkyState*)) { g_source = source; }
bool SkyTimeOfDay(float* time) {
    if (g_source) { SkyState s = {}; g_source(&s); *time = s.time; return true; }
    void* controller = nullptr;
    float t = -1;
    if (!Copy(&controller, (const void*)g2::OBJ_ActiveSkyController, 0, sizeof(controller)) || !controller || !SkyControllerIsOutdoor(controller) || !Copy(&t, controller, g2::Sky_MasterTime, 4) || !(t >= 0 && t <= 1)) return false;
    *time = t;
    return true;
}
void SkyStateForFrame(SkyState* out) {
    memset(out, 0, sizeof(*out));
    if (g_source) { g_source(out); return; }
    void* controller = nullptr;
    if (!g_on || !Copy(&controller, (const void*)g2::OBJ_ActiveSkyController, 0, sizeof(controller)) || !SkyControllerIsOutdoor(controller)) return;
    if (!ReadSkyState(controller, out)) return;
    out->clouds = g_clouds;
    out->cloudTime = SkyClock();
}
