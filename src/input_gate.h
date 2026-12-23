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
