// DirectInput read hook ([Debug] InputTrace, default 1): patches the vtables of the game's keyboard and mouse
// devices (globals of the 2.6 exe) so every GetDeviceState/GetDeviceData result is recorded by input_trace.
// Read-only: the game gets exactly what DirectInput returned.
#pragma once

void InputHookEnable(bool on);
void InputHookPoll();   // once per frame: patches the devices once they exist (DirectInput is created late)
