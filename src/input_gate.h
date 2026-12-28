// Phase 2: keeps the game's keyboard and mouse from it while the settings screen is open. Works on DirectInput's buffered
// records (offset, data, time, sequence, ...), of which the game builds its own picture of what is held: every key it saw go
// down must be seen going up.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string.h>
struct InputGate {
    bool open = false;
    bool key[256] = {};      // down as far as the game knows
    bool button[8] = {};
};
constexpr int kSettingsKey = 0x44;          // F10
constexpr DWORD kFirstButton = 12;          // DIMOFS_BUTTON0; below it: x, y, wheel
using GateSink = void (*)(DWORD offset, DWORD data);   // the screen; may open or close the gate

// One read of the game's: n records are in rgdod; more() reads the next ones into it. The game takes one record at a time until it
// gets none, so while everything is kept from it the rest has to be read here, or it comes at one record a frame.
template <class More> DWORD GateRead(InputGate& g, bool mouse, void* rgdod, DWORD cbObj, DWORD n, DWORD capacity, GateSink sink, More more);
// What the mouse moved since the last read by its records, and in all: its buffer holds 16, a fast mouse sends more in a frame
inline int GateLost(int records, int all) {
    if (all < 0) return -GateLost(-records, -all);
    return records >= 0 && all > records ? all - records : 0;
}

inline DWORD GateRecords(InputGate& g, bool mouse, void* rgdod, DWORD cbObj, DWORD n, DWORD capacity, GateSink sink) {
    uint8_t* b = (uint8_t*)rgdod;
    DWORD out = 0;
    auto held = [&](DWORD offset) -> bool* {
        if (!mouse) return &g.key[offset & 255];
        return offset >= kFirstButton && offset < kFirstButton + 8 ? &g.button[offset - kFirstButton] : nullptr;
    };
    for (DWORD i = 0; i < n; ++i) {
        DWORD v[2];                         // offset, data
        memcpy(v, b + i * cbObj, sizeof(v));
        bool* h = held(v[0]);
        const bool down = (v[1] & 0x80) != 0;
        if (g.open || (!mouse && v[0] == kSettingsKey)) {
            sink(v[0], v[1]);
            if (!h || down || !*h) continue;   // but the release of something the game has down is for the game
        }
        if (h) *h = down;
        if (out != i) memmove(b + out * cbObj, b + i * cbObj, cbObj);
        ++out;
    }
    if (g.open)
        for (DWORD k = 0; k < (mouse ? 8u : 256u) && out < capacity; ++k) {   // what does not fit comes with the next read
            const DWORD offset = mouse ? kFirstButton + k : k;
            bool* h = held(offset);
            if (!*h) continue;
            *h = false;
            uint8_t* r = b + out++ * cbObj;
            memset(r, 0, cbObj);
            const DWORD v[4] = {offset, 0, GetTickCount(), 0};
            memcpy(r, v, cbObj < sizeof(v) ? cbObj : sizeof(v));
        }
    return out;
}
template <class More> DWORD GateRead(InputGate& g, bool mouse, void* rgdod, DWORD cbObj, DWORD n, DWORD capacity, GateSink sink, More more) {
    DWORD out = GateRecords(g, mouse, rgdod, cbObj, n, capacity, sink);
    for (int i = 0; i < 1000 && !out && n && g.open; ++i) out = GateRecords(g, mouse, rgdod, cbObj, n = more(), capacity, sink);
    return out;
}
