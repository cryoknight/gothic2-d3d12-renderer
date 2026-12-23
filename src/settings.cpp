#include "common.h"
#include "ipc/g2ipc.h"
#include "rd/renderer.h"
#include "settings.h"
#include "sky_state.h"
#include "vob_frame.h"
#include "world_frame.h"
#include <math.h>
#include <string>

namespace {
constexpr SettingKind C = SettingKind::Choice, S = SettingKind::Slider;
enum { kMode, kQuality, kModel, kFrameGen, kVSync, kGrass, kDensity, kDistance, kWind, kClouds, kGlow, kTonemap, kExposure, kWater, kRays, kRayQuality, kCount };
const Setting kTable[kCount] = {
    {"Upscale", "Mode", "Upscaling", "Draws a smaller picture and makes a sharp large one of it. Also smooths edges.", C, "auto|dlss|fsr|off", "Automatic|DLSS|FSR|Off", 0, 0, 0, nullptr, "auto"},
    {"Upscale", "Quality", "Upscaling Quality", "How large the scene is drawn. Native only smooths edges; the others are faster.", C, "native|quality|balanced|performance|ultra", "Native|Quality|Balanced|Performance|Ultra Performance", 0, 0, 0, nullptr, "native"},
    {"Upscale", "Model", "DLSS Model", "Which of DLSS's models makes the picture.", C, "0|11|12|13", "Automatic|K|L|M", 0, 0, 0, nullptr, "0"},
    {"Upscale", "FrameGen", "Frame Generation", "Adds a picture between each two. Smoother, with a little more delay.", C, "off|dlss|fsr", "Off|DLSS|FSR", 0, 0, 0, nullptr, "off"},
    {"Renderer", "VSync", "Vertical Sync", "Shows whole pictures only, at most as many as the screen can.", C, "1|0", "On|Off", 0, 0, 0, nullptr, "1"},
    {"Clutter", "Enable", "Grass", "Grass on meadows and in forests.", C, "1|0", "On|Off", 0, 0, 0, nullptr, "1"},
    {"Clutter", "Density", "Grass Density", "How thick the grass grows.", S, nullptr, nullptr, 1, 20, 1, "%.0f", "6"},
    {"Clutter", "Radius", "Grass Distance", "How far away grass is drawn.", S, nullptr, nullptr, 10, 200, 10, "%.0f m", "120"},
    {"Wind", "Amplitude", "Wind", "How far trees and plants sway.", S, nullptr, nullptr, 0, 3, 0.1f, "%.1f", "1.0"},
    {"Sky", "Clouds", "Clouds", "How cloudy a clear day is.", S, nullptr, nullptr, 0, 1, 0.1f, "%.1f", "1.0"},
    {"Effects", "Glow", "Glow", "Light around flames and spells.", S, nullptr, nullptr, 0, 3, 0.1f, "%.1f", "1.0"},
    {"Look", "Tonemap", "Tonemapping", "Filmic keeps detail in bright places.", C, "filmic|off", "Filmic|Off", 0, 0, 0, nullptr, "filmic"},
    {"Look", "Exposure", "Exposure", "Brightness of the scene.", S, nullptr, nullptr, 0.5f, 2, 0.05f, "%.2f", "1.0"},
    {"Water", "Source", "Water", "Waves, reflections and foam, or the original water.", C, "engine|stream", "Modern|Original", 0, 0, 0, nullptr, "engine"},
    {"RayTracing", "Enable", "Ray-Traced Light", "Sun, moon, lamps and fires throw real light and shadow.", C, "1|0", "On|Off", 0, 0, 0, nullptr, "1"},
    {"RayTracing", "Quality", "Ray Tracing Quality", "How many rays look for light. Water reflects things off the screen from Medium up.", C, "low|medium|high", "Low|Medium|High", 0, 0, 0, nullptr, "medium"},
};
SettingsHost g_host = {};
std::string g_value[kCount], g_saved[kCount], g_text;

std::string Part(const char* list, int n) {
    const char* p = list;
    for (; n > 0; --n) { p = strchr(p, '|'); if (!p) return ""; ++p; }
    const char* e = strchr(p, '|');
    return e ? std::string(p, e) : std::string(p);
}
int Parts(const char* list) { int n = 1; for (; *list; ++list) n += *list == '|'; return n; }
int ChoiceOf(int i) {   // -1: not one of them
    for (int n = Parts(kTable[i].values) - 1; n >= 0; --n)
        if (!_stricmp(Part(kTable[i].values, n).c_str(), g_value[i].c_str())) return n;
    return -1;
}
float Number(int i) { return (float)atof(g_value[i].c_str()); }
bool Is(int i, const char* v) { return !_stricmp(g_value[i].c_str(), v); }
std::string Written(const Setting& s, float v) {
    char b[32];
    sprintf_s(b, s.step >= 1 ? "%.0f" : s.step >= 0.1f ? "%.1f" : "%.2f", v);
    return b;
}
void Apply(int i) {
    switch (i) {
    case kMode: case kQuality: case kModel:
        WorldFrameSetUpscale(UpscaleFromNames(g_value[kMode].c_str(), g_value[kQuality].c_str(), (uint32_t)atoi(g_value[kModel].c_str())));
        break;
    case kFrameGen: WorldFrameSetFrameGen(FrameGenFromName(g_value[kFrameGen].c_str())); break;
    case kVSync: rd::SetVSync(atoi(g_value[kVSync].c_str()) != 0); break;
    case kGrass: case kDensity: case kDistance:
        WorldFrameSetClutter(g_host.world && atoi(g_value[kGrass].c_str()) ? Number(kDensity) : 0.0f, Number(kDistance));
        break;
    case kWind: VobFrameSetWindScale(Number(kWind)); WorldFrameSetTreeWind(Number(kWind)); break;
    case kClouds: SkyStateEnable(g_host.sky, Number(kClouds)); break;
    case kGlow: WorldFrameSetGlow(Number(kGlow)); break;
    case kTonemap: case kExposure: WorldFrameSetLook(!Is(kTonemap, "off"), Number(kExposure)); break;
    case kRays: case kRayQuality:
        WorldFrameSetRays(!g_host.sky || !atoi(g_value[kRays].c_str()) ? RAYS_OFF : Is(kRayQuality, "low") ? RAYS_LOW : Is(kRayQuality, "high") ? RAYS_HIGH : RAYS_MEDIUM);
        break;
    case kWater: WorldFrameSetWater(g_host.sky && Is(kWater, "engine")); break;
    }
}
}  // namespace

void SettingsLoad(const SettingsHost& host) {
    g_host = host;
    for (int i = 0; i < kCount; ++i) {
        char v[32];
        IniStr(kTable[i].section, kTable[i].key, kTable[i].def, v, sizeof(v));
        g_value[i] = v;
        if (kTable[i].kind == C && ChoiceOf(i) < 0) g_value[i] = kTable[i].def;
        if (kTable[i].kind == S) {
            const float n = Number(i);
            if (n != n) g_value[i] = kTable[i].def;
            else if (n < kTable[i].min || n > kTable[i].max) g_value[i] = Written(kTable[i], n < kTable[i].min ? kTable[i].min : kTable[i].max);
        }
        g_saved[i] = g_value[i];
    }
    for (int i = 0; i < kCount; ++i) Apply(i);
    Log("settings: upscaling %s, %s; frame generation %s; grass %s, %s m; water %s", SettingValue(kMode), SettingValue(kQuality),
        SettingValue(kFrameGen), SettingValue(kGrass), SettingValue(kDistance), SettingValue(kWater));
}
int SettingCount() { return kCount; }
const Setting& SettingAt(int i) { return kTable[i]; }
int SettingFind(const char* section, const char* key) {
    for (int i = 0; i < kCount; ++i)
        if (!_stricmp(kTable[i].section, section) && !_stricmp(kTable[i].key, key)) return i;
    return -1;
}
const char* SettingValue(int i) { return g_value[i].c_str(); }
const char* SettingText(int i) {
    const Setting& s = kTable[i];
    if (s.kind == C) g_text = Part(s.names, ChoiceOf(i));
    else { char b[32]; sprintf_s(b, s.unit, Number(i)); g_text = b; }
    return g_text.c_str();
}
float SettingPosition(int i) {
    const Setting& s = kTable[i];
    const float at = s.kind == S ? (Number(i) - s.min) / (s.max - s.min) : 0;
    return at < 0 ? 0 : at > 1 ? 1 : at;
}
void SettingSet(int i, const char* value) {
    g_value[i] = value;
    if (kTable[i].kind == C && ChoiceOf(i) < 0) g_value[i] = kTable[i].def;
    Apply(i);
}
void SettingStep(int i, int steps) {
    const Setting& s = kTable[i];
    if (s.kind == C) {
        const int n = Parts(s.values);
        SettingSet(i, Part(s.values, ((ChoiceOf(i) + steps) % n + n) % n).c_str());
    } else {
        SettingSetPosition(i, (Number(i) + steps * s.step - s.min) / (s.max - s.min));
    }
}
void SettingSetPosition(int i, float at) {
    const Setting& s = kTable[i];
    if (s.kind != S) return;
    at = at < 0 ? 0 : at > 1 ? 1 : at;
    const float v = s.min + roundf(at * (s.max - s.min) / s.step) * s.step;
    SettingSet(i, Written(s, v).c_str());
}
const char* SettingBlocked(int i) {
    if (i == kVSync) return nullptr;
    if (!g_host.world) return "The new renderer (g2render.exe) is not running.";
    const char* note = "";
    const uint32_t have = WorldFrameUpscalers(&note);
    const uint32_t mode = UpscaleFromNames(g_value[kMode].c_str(), "native", 0) & 255;
    const uint32_t used = mode == 3 ? (have & 1 ? 1 : have & 2) : mode & have;
    switch (i) {
    case kQuality: return used ? nullptr : "Only with upscaling.";
    case kModel: return used == 1 ? nullptr : "Only with DLSS.";
    case kDensity: case kDistance: return Is(kGrass, "0") ? "Grass is off." : nullptr;
    case kRayQuality:
        if (!g_host.sky) break;
        return Is(kRays, "0") ? "Ray-traced light is off." : have & 16 ? nullptr : "This graphics card or its driver has no ray tracing (DXR 1.1).";
    }
    switch (i) {
    case kClouds: case kGlow: case kWater: case kRays: case kRayQuality: return g_host.sky ? nullptr : "Only with the new sky ([Sky] Source=engine).";
    }
    return nullptr;
}
const char* SettingNote(int i) {
    if (!g_host.world) return nullptr;
    const char* note = "";
    const uint32_t have = WorldFrameUpscalers(&note);
    static char text[160];
    if (i == kMode) {
        if (Is(i, "dlss") && !(have & 1)) return "DLSS is not available on this PC.";
        if (Is(i, "fsr") && !(have & 2)) return "FSR is not available on this PC.";
        if (Is(i, "auto") && !(have & 3)) return "Neither DLSS nor FSR is available on this PC.";
    }
    if (i == kRays && !Is(i, "0") && !(have & 16)) return "This graphics card or its driver has no ray tracing (DXR 1.1).";
    if (i == kFrameGen) {
        if (Is(i, "dlss") && !(have & 4)) { sprintf_s(text, "Not available: %s.", note[0] ? note : "DLSS is missing"); return text; }
        if (Is(i, "fsr") && !(have & 8)) return "Not available: FSR's files are not installed.";
    }
    return nullptr;
}
bool SettingsSave() {
    bool any = false;
    for (int i = 0; i < kCount; ++i) {
        if (g_value[i] == g_saved[i]) continue;
        if (!IniWrite(kTable[i].section, kTable[i].key, g_value[i].c_str())) { LOG_ONCE("settings: gothic_d3d12.ini cannot be written"); continue; }   // again on closing
        g_saved[i] = g_value[i];
        any = true;
    }
    return any;
}
