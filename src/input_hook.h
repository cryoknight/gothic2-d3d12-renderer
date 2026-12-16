// DirectInput read hook ([Debug] InputTrace, default 1): patches the vtables of the game's keyboard and mouse
// devices (globals of the 2.6 exe) so every GetDeviceState/GetDeviceData result is recorded by input_trace.
// The game gets exactly what DirectInput returned, except the strafe keys while diagonal running hides them.
#pragma once

void InputHookEnable(bool on);
void InputHookPoll();   // once per frame: patches the devices once they exist (DirectInput is created late)
// Diagonal running: which DIK keys are strafe keys, and whether the game should currently see them as up.
// Filtering is active once a strafe set is given.
void InputHookSetStrafeKeys(const bool strafe[256]);
#include "diagonal.h"
void InputHookHideStrafe(bool hide);
// Called at each keyboard read (after the read is noted): the movement keys held right now.
void InputHookSetMoveQuery(DiagKeys (*query)());
