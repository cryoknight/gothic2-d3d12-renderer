#include <string.h>
#include "input_trace.h"

namespace {
bool g_down[256];
int g_dx = 0, g_dy = 0;
uint8_t g_buttons = 0;
// DIMOFS_* in DIMOUSESTATE(2): X 0, Y 4, Z 8, buttons from 12 (one byte each)
const unsigned kMouseX = 0, kMouseY = 4, kMouseButton0 = 12, kMouseButtons = 8;
const unsigned kEventMin = 16;   // DIDEVICEOBJECTDATA: ofs, data, time, seq (DirectInput 8 adds uAppData)

void SetButton(unsigned n, bool down) {
    if (down) g_buttons |= (uint8_t)(1u << n); else g_buttons &= (uint8_t)~(1u << n);
}
}  // namespace

void InputTraceReset() {
    memset(g_down, 0, sizeof(g_down));
    g_dx = g_dy = 0;
    g_buttons = 0;
}

void InputNoteKeyboardState(const void* state, unsigned size) {
    if (!state || size != 256) return;
    const uint8_t* k = (const uint8_t*)state;
    for (int i = 0; i < 256; ++i) g_down[i] = (k[i] & 0x80) != 0;
}

void InputNoteKeyboardEvents(const void* data, unsigned objSize, unsigned count) {
    if (!data || objSize < kEventMin) return;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t* e = (const uint32_t*)((const uint8_t*)data + i * objSize);
        if (e[0] < 256) g_down[e[0]] = (e[1] & 0x80) != 0;
    }
}

void InputNoteMouseState(const void* state, unsigned size) {
    if (!state || (size != 16 && size != 20)) return;
    const int32_t* m = (const int32_t*)state;
    g_dx += m[0];
    g_dy += m[1];
    const uint8_t* b = (const uint8_t*)state + kMouseButton0;
    const unsigned n = size == 16 ? 4 : 8;
    for (unsigned i = 0; i < n; ++i) SetButton(i, (b[i] & 0x80) != 0);
}

void InputNoteMouseEvents(const void* data, unsigned objSize, unsigned count) {
    if (!data || objSize < kEventMin) return;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t* e = (const uint32_t*)((const uint8_t*)data + i * objSize);
        if (e[0] == kMouseX) g_dx += (int32_t)e[1];
        else if (e[0] == kMouseY) g_dy += (int32_t)e[1];
        else if (e[0] >= kMouseButton0 && e[0] < kMouseButton0 + kMouseButtons) SetButton(e[0] - kMouseButton0, (e[1] & 0x80) != 0);
    }
}

InputFrame InputTake() {
    InputFrame f;
    memset(&f, 0, sizeof(f));
    for (int i = 0; i < 256 && f.nHeld < 8; ++i)
        if (g_down[i]) f.held[f.nHeld++] = (uint8_t)i;
    f.dx = g_dx; f.dy = g_dy; f.buttons = g_buttons;
    g_dx = g_dy = 0;
    return f;
}

const bool* InputKeysDown() { return g_down; }
void InputForgetHeld() {
    memset(g_down, 0, sizeof(g_down));
    g_buttons = 0;
}
uint8_t InputMouseButtons() { return g_buttons; }
