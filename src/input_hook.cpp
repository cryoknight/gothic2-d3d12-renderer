#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "autotest.h"
#include "input_hook.h"
#include "input_trace.h"
#include "diagonal.h"
#include "input_gate.h"
#include "settings_screen.h"
#include "g2_addresses.h"
#include "common.h"

namespace {
// IDirectInputDevice7A vtable: 9 GetDeviceState(this, cb, data), 10 GetDeviceData(this, cbObj, rgdod, pdwInOut, flags)
const int kGetDeviceState = 9, kGetDeviceData = 10;
const DWORD kPeek = 1;   // DIGDD_PEEK: events stay in the buffer, the next call returns them again
typedef HRESULT(WINAPI* GetState_t)(void*, DWORD, void*);
typedef HRESULT(WINAPI* GetData_t)(void*, DWORD, void*, DWORD*, DWORD);
struct Patched { void** vtbl; GetState_t state; GetData_t data; };
Patched g_patched[4];
int g_nPatched = 0;
bool g_on = false;
bool g_seenState[2], g_seenData[2];
StrafeFilter g_filter;
bool g_strafe[256], g_filterOn = false, g_hide = false;
DiagKeys (*g_moveQuery)() = nullptr;
// No key-ups arrive while the device is lost or the game is in the background: forget what was held.
void ForgetIfLost(int w, HRESULT r) {
    const HRESULT kInputLost = (HRESULT)0x8007001EL, kNotAcquired = (HRESULT)0x8007000CL;
    if (r != kInputLost && r != kNotAcquired && ForegroundIsOurs()) return;
    InputForgetHeld();
    if (w == 0) StrafeFilterForgetReal(&g_filter);
}
bool HideNow() { return g_moveQuery ? StrafeHideNow(g_hide, g_moveQuery()) : g_hide; }

void* Device(uintptr_t var) {
    __try { return *(void* const*)var; } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
const Patched* Find(void* self) {
    void** vtbl = *(void***)self;
    for (int i = 0; i < g_nPatched; ++i)
        if (g_patched[i].vtbl == vtbl) return &g_patched[i];
    return nullptr;
}
int Which(void* self) {   // 0 keyboard, 1 mouse, -1 another device
    if (self == Device(g2::Var_DInputKeyboard)) return 0;
    if (self == Device(g2::Var_DInputMouse)) return 1;
    return -1;
}
HRESULT WINAPI H_GetDeviceState(void* self, DWORD cb, void* data) {
    const Patched* p = Find(self);
    if (!p) return E_FAIL;
    const HRESULT r = p->state(self, cb, data);
    const int w = Which(self);
    if (SUCCEEDED(r) && data && AutoTestActive()) {   // what the user types elsewhere is not for a test game
        memset(data, 0, cb);
        for (int n = 0; n < 2; ++n) if (w == 0 && cb == 256 && AutoTestHeldKey(n)) ((uint8_t*)data)[AutoTestHeldKey(n)] = 0x80;
    }
    if (SUCCEEDED(r) && data && w >= 0 && SettingsGate().open) memset(data, 0, cb);
    if (w >= 0) ForgetIfLost(w, r);
    if (SUCCEEDED(r) && w >= 0) {
        if (!g_seenState[w]) { g_seenState[w] = true; Log("input: %s read with GetDeviceState (%u bytes)", w ? "mouse" : "keyboard", (unsigned)cb); }
        if (w == 0) InputNoteKeyboardState(data, cb); else InputNoteMouseState(data, cb);
        if (w == 0 && data && cb == 256)   // the buffered filter learns the real strafe keys from full reads too
            for (int k = 0; k < 256; ++k)
                if (g_strafe[k]) g_filter.real[k] = (((const uint8_t*)data)[k] & 0x80) != 0;
        if (w == 0 && g_filterOn && data && cb == 256 && HideNow())   // diagonal running: strafe keys read as up
            for (int k = 0; k < 256; ++k)
                if (g_strafe[k]) ((uint8_t*)data)[k] = 0;
    }
    return r;
}
// The mouse while the settings screen is open: its movement by records, and the rest of it from the device's own sum
int g_recorded[2];
void ScreenMouse(DWORD offset, DWORD data) {
    if (offset == 0 || offset == 4) g_recorded[offset / 4] += (int)data;
    SettingsScreenMouse(offset, data);
}
void ScreenMouseRest(const Patched* p, void* self) {
    static bool s_was = false;
    const bool first = !s_was;
    s_was = SettingsGate().open;
    int32_t state[5] = {};                       // DIMOUSESTATE or DIMOUSESTATE2: x, y, wheel, buttons
    if (!s_was) { g_recorded[0] = g_recorded[1] = 0; return; }
    if (FAILED(p->state(self, 16, state)) && FAILED(p->state(self, 20, state))) state[0] = state[1] = 0;
    for (int i = 0; i < 2; ++i) {                // the first sum is of the time before
        const int lost = first ? 0 : GateLost(g_recorded[i], state[i]);
        if (lost) SettingsScreenMouse(i * 4, (DWORD)lost);
        g_recorded[i] = 0;
    }
}
HRESULT WINAPI H_GetDeviceData(void* self, DWORD cbObj, void* rgdod, DWORD* inOut, DWORD flags) {
    const Patched* p = Find(self);
    if (!p) return E_FAIL;
    const DWORD capacity = inOut ? *inOut : 0;
    HRESULT r = p->data(self, cbObj, rgdod, inOut, flags);
    const int w = Which(self);
    if (FAILED(r) && AutoTestActive() && w >= 0) r = S_OK;   // its window never has the focus, its keys arrive all the same
    if (SUCCEEDED(r) && inOut && AutoTestActive()) {
        *inOut = 0;
        int key; bool down;
        if (w >= 0 && rgdod && capacity && cbObj >= 16 && !(flags & kPeek) && AutoTestKeyEvent(w == 1, &key, &down)) {
            memset(rgdod, 0, cbObj);
            const DWORD ev[4] = {(DWORD)(w == 1 ? 12 + key - 240 : key), down ? 0x80u : 0u, GetTickCount(), 0};
            memcpy(rgdod, ev, sizeof(ev));
            *inOut = 1;
        }
    }
    if (w >= 0) ForgetIfLost(w, r);
    if (SUCCEEDED(r) && w >= 0 && inOut && !(flags & kPeek)) {
        if (!g_seenData[w]) { g_seenData[w] = true; Log("input: %s read with GetDeviceData (buffered, %u-byte records)", w ? "mouse" : "keyboard", (unsigned)cbObj); }
        auto note = [&] {
            if (w == 0) InputNoteKeyboardEvents(rgdod, cbObj, *inOut); else InputNoteMouseEvents(rgdod, cbObj, *inOut);
            if (w == 0 && g_filterOn && rgdod)   // diagonal running: the game sees strafe up while it is hidden
                *inOut = StrafeFilterEvents(&g_filter, rgdod, cbObj, *inOut, capacity, g_strafe, HideNow());
        };
        note();
        auto more = [&]() -> DWORD {
            *inOut = capacity;
            if (AutoTestActive() || FAILED(p->data(self, cbObj, rgdod, inOut, flags))) return *inOut = 0;
            note();
            return *inOut;
        };
        if (rgdod && cbObj >= 16) {          // Phase 2: F10, and everything while the settings screen is open
            *inOut = GateRead(SettingsGate(), w == 1, rgdod, cbObj, *inOut, capacity, w == 1 ? ScreenMouse : SettingsScreenKey, more);
            if (w == 1 && !AutoTestActive()) ScreenMouseRest(p, self);
        }
        if (SettingsGate().open) InputForgetHeld();
    }
    return r;
}
bool PatchDevice(void* dev) {
    void** vtbl = nullptr;
    __try { vtbl = *(void***)dev; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    for (int i = 0; i < g_nPatched; ++i)
        if (g_patched[i].vtbl == vtbl) return true;
    if (g_nPatched == 4) return false;
    DWORD old;
    if (!VirtualProtect(&vtbl[kGetDeviceState], 2 * sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    Patched& p = g_patched[g_nPatched];
    p.vtbl = vtbl;
    p.state = (GetState_t)vtbl[kGetDeviceState];
    p.data = (GetData_t)vtbl[kGetDeviceData];
    ++g_nPatched;   // visible before the entries change: a call racing the patch finds its originals
    vtbl[kGetDeviceState] = (void*)&H_GetDeviceState;
    vtbl[kGetDeviceData] = (void*)&H_GetDeviceData;
    VirtualProtect(&vtbl[kGetDeviceState], 2 * sizeof(void*), old, &old);
    Log("input: device %p vtable %p patched", dev, (void*)vtbl);
    return true;
}
}  // namespace

void InputHookEnable(bool on) { g_on = on; }

void InputHookPoll() {
    if (!g_on) return;
    static void* done[2] = {};
    const uintptr_t vars[2] = {g2::Var_DInputKeyboard, g2::Var_DInputMouse};
    for (int i = 0; i < 2; ++i) {
        void* d = Device(vars[i]);
        if (d && d != done[i] && PatchDevice(d)) done[i] = d;
    }
}

void InputHookSetStrafeKeys(const bool strafe[256]) {
    memcpy(g_strafe, strafe, sizeof(g_strafe));
    g_filterOn = true;
}
void InputHookHideStrafe(bool hide) { g_hide = hide; }
void InputHookSetMoveQuery(DiagKeys (*query)()) { g_moveQuery = query; }
