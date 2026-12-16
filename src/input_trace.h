// Input trace (diagonal movement probe): what the game read from DirectInput since the last frame -
// keyboard keys held (DIK codes), mouse movement summed, mouse buttons. Fed by input_hook; read once per
// zCWorld::Render by the camera trace.
#pragma once
#include <stdint.h>

struct InputFrame {
    uint8_t held[8];   // DIK codes held, lowest first
    int nHeld;
    int dx, dy;        // mouse counts the game read since the last InputTake
    uint8_t buttons;   // mouse buttons held, bit n = button n
};
void InputTraceReset();
void InputNoteKeyboardState(const void* state, unsigned size);                  // GetDeviceState (256 bytes)
void InputNoteKeyboardEvents(const void* data, unsigned objSize, unsigned count); // GetDeviceData
void InputNoteMouseState(const void* state, unsigned size);                     // DIMOUSESTATE / DIMOUSESTATE2
void InputNoteMouseEvents(const void* data, unsigned objSize, unsigned count);
InputFrame InputTake();
// The real state now (before any filtering): keys by DIK code, mouse buttons (bit n = button n).
const bool* InputKeysDown();
uint8_t InputMouseButtons();
// Focus lost / device lost: key-ups are never delivered then, so what was held is forgotten (re-learned on the next read).
void InputForgetHeld();
