#include <math.h>
#include <string.h>
#include <unordered_map>
#include <vector>
#include "doors.h"
#include "window_state.h"

namespace {
struct Window { WorldWindow w; float closed = 0; bool shut = false, clock = false, both = false; };
std::unordered_map<uint32_t, Window> g_windows;
std::vector<uint32_t> g_order;             // their ids as they were given
bool g_fresh = true;                       // the first frame of a level: no movement, they are as the hour has them
float g_lastHour = -1;
bool (*g_source)(WindowHand*, bool) = nullptr;
constexpr float kSwing = 1.3f;             // seconds from open to closed
constexpr float kReach = 230;              // cm

float HourOf(float dayTime) { const float h = 12 + 24 * dayTime; return h >= 24 ? h - 24 : h; }
// By their place: a savegame of the same level brings new objects at new addresses. An instance's place may have gone through the camera
// and back, so a few cm are allowed for.
std::unordered_map<uint64_t, std::vector<uint32_t>> g_places;   // squares of the ground -> ids
uint64_t Square(float x, float z) { return (uint64_t)(uint32_t)(int32_t)floorf(x / 64) << 32 | (uint32_t)(int32_t)floorf(z / 64); }
Window* At(const float p[3]) {
    constexpr float kOff = 4;
    if (!(fabsf(p[0]) < 1e7f && fabsf(p[1]) < 1e7f && fabsf(p[2]) < 1e7f)) return nullptr;
    uint64_t seen[4];
    int n = 0;
    for (float dx : {-kOff, kOff}) for (float dz : {-kOff, kOff}) {
        const uint64_t s = Square(p[0] + dx, p[2] + dz);
        bool was = false;
        for (int i = 0; i < n; ++i) was = was || seen[i] == s;
        if (was) continue;
        seen[n++] = s;
        auto it = g_places.find(s);
        if (it == g_places.end()) continue;
        for (uint32_t id : it->second) {
            Window& w = g_windows[id];
            if (fabsf(w.w.world[9] - p[0]) < kOff && fabsf(w.w.world[10] - p[1]) < kOff && fabsf(w.w.world[11] - p[2]) < kOff) return &w;
        }
    }
    return nullptr;
}
float Soft(float t) { return t * t * (3 - 2 * t); }              // begins and ends softly
float Own(uint32_t id, uint32_t salt) {    // -1..1, always the same for a window
    uint32_t h = (id ^ salt) * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return (h & 0xFFFF) / 32767.5f - 1;
}
}  // namespace

bool WindowsScheduledShut(uint32_t id, float hour) {
    // by its place, not its number: the same window keeps its hours from one game to the next
    auto it = g_windows.find(id);
    const uint32_t own = it == g_windows.end() ? id : (uint32_t)(int)it->second.w.world[9] * 31 + (uint32_t)(int)it->second.w.world[11];
    return hour < 6 + 0.4f * Own(own, 1) || hour >= 20 + 0.7f * Own(own, 2);
}
void WindowsSet(const WorldWindow* w, uint32_t n) {
    DoorsReset();
    g_windows.clear();
    g_places.clear();
    g_order.clear();
    for (uint32_t i = 0; i < n; ++i) g_order.push_back(w[i].id);
    for (uint32_t i = 0; i < n; ++i) { Window x; x.w = w[i]; if (g_windows.emplace(w[i].id, x).second) g_places[Square(w[i].world[9], w[i].world[11])].push_back(w[i].id); }
    g_fresh = true;
}
void WindowsPoses(uint8_t* out, uint32_t n) {
    memset(out, 0, n);
    for (uint32_t i = 0; i < n && i < g_order.size(); ++i) out[i] = (uint8_t)(WindowClosed(g_order[i]) * 255 + 0.5f);
}
void WindowsBoth(const uint8_t* bits) {
    for (size_t i = 0; i < g_order.size() && i < kG2MaxWindows; ++i) g_windows[g_order[i]].both = bits[i / 8] >> (i % 8) & 1;
}
static Window* Reached(const WindowHand& hand) {   // the one a press of the key would move
    Window* found = nullptr;
    float best = kReach;
    for (auto& k : g_windows) {
        const float* m = k.second.w.world;
        const float d[3] = {m[9] - hand.at[0], m[10] - hand.at[1], m[11] - hand.at[2]};
        const float flat = sqrtf(d[0] * d[0] + d[2] * d[2]);
        if (flat >= best || fabsf(d[1]) > 200) continue;
        if (d[0] * m[6] + d[1] * m[7] + d[2] * m[8] < -30 && !k.second.both) continue;     // it is on the wall's other side
        if (flat > 60 && d[0] * hand.ahead[0] + d[2] * hand.ahead[2] < 0.6f * flat) continue;   // not looked at
        best = flat; found = &k.second;
    }
    return found;
}
void WindowsStep(float dayTime, double seconds, const WindowHand* hand) {
    const float hour = HourOf(dayTime);
    float passed = fabsf(hour - g_lastHour);
    if (passed > 12) passed = 24 - passed;
    const bool jump = g_fresh || passed > 0.5f;   // slept, or another savegame
    g_lastHour = hour;
    Window* touched = hand && hand->pressed ? Reached(*hand) : nullptr;
    for (auto& k : g_windows) {
        Window& w = k.second;
        const bool clock = WindowsScheduledShut(k.first, hour);
        if (jump || clock != w.clock) w.shut = clock;
        w.clock = clock;
        if (&w == touched) w.shut = !w.shut;
        const float to = w.shut ? 1.0f : 0.0f, step = jump ? 1.0f : (float)(seconds / kSwing);
        w.closed = to > w.closed ? (w.closed + step > to ? to : w.closed + step) : (w.closed - step < to ? to : w.closed - step);
    }
    g_fresh = false;
}
float WindowClosed(uint32_t id) {
    auto it = g_windows.find(id);
    return it == g_windows.end() ? 0 : Soft(it->second.closed);
}
void WindowsDress(VobInstance* in, uint32_t n) {
    if (g_windows.empty()) return;
    for (uint32_t i = 0; i < n; ++i) if (const Window* w = At(in[i].world + 12)) if (w->closed > 0) in[i].flags |= G2VobPose(Soft(w->closed));
}
uint32_t WindowsPainted(VobInstance* out, uint32_t max, const float cam[3], const float ahead[3], const uint32_t* lut) {
    uint32_t n = 0;
    for (auto& k : g_windows) {
        const WorldWindow& w = k.second.w;
        if ((w.kind & 15) < WINDOW_PAINTED_RICH) continue;
        const float d[3] = {w.world[9] - cam[0], w.world[10] - cam[1], w.world[11] - cam[2]};
        const float away = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const bool behind = away > 500 && d[0] * ahead[0] + d[1] * ahead[1] + d[2] * ahead[2] < -300;
        if (away > 40000 || (behind && away > 10000)) continue;
        if (n == max) break;
        VobInstance& o = out[n++];
        memset(&o, 0, sizeof(o));
        o.meshId = kG2PaintedMesh + 2 * w.kind;
        o.key = w.id;
        o.flags = behind ? VOB_RAYS_ONLY : 0;
        const uint32_t c = lut ? lut[w.light & 255] : 0;
        o.ambient = c >> 24 ? c : 0xFF000000u | (w.light & 255) * 0x10101u;
        for (int r = 0; r < 4; ++r) { memcpy(o.world + 4 * r, w.world + 3 * r, 12); o.world[4 * r + 3] = r == 3 ? 1.0f : 0.0f; }
    }
    return n;
}
float WindowsAim(const WindowHand& hand, const float eye[3], const float look[3]) {
    const Window* w = Reached(hand);
    if (!w) return -2;
    const float d[3] = {w->w.world[9] - eye[0], w->w.world[10] - eye[1], w->w.world[11] - eye[2]};
    return (d[0] * look[0] + d[1] * look[1] + d[2] * look[2]) / sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + 1e-6f);
}
void WindowsHandFrom(bool (*source)(WindowHand*, bool)) { g_source = source; }
void WindowsFrame(float dayTime, double seconds, bool busy) {
    WindowHand hand = {};
    const bool there = g_source && g_source(&hand, busy);
    if (busy) hand.pressed = false;
    DoorsStep(seconds, hand.busy || busy || !there);
    WindowsStep(dayTime, seconds, there ? &hand : nullptr);
}
