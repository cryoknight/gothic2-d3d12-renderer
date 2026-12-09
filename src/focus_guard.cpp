#include "focus_guard.h"
#include "iat.h"

namespace {
volatile LONG g_wasInFront = 0;

typedef BOOL(WINAPI* SetFg_t)(HWND);
typedef BOOL(WINAPI* Attach_t)(DWORD, DWORD, BOOL);
typedef BOOL(WINAPI* ShowWnd_t)(HWND, int);
typedef BOOL(WINAPI* SetPos_t)(HWND, HWND, int, int, int, int, UINT);
typedef BOOL(WINAPI* SetCursorPos_t)(int, int);
SetFg_t g_setFg = nullptr;
Attach_t g_attach = nullptr;
ShowWnd_t g_show = nullptr;
SetPos_t g_setPos = nullptr;
SetCursorPos_t g_setCursor = nullptr;
int g_pause = -1;   // [Window] PauseInBackground, read on first use

bool Allowed(const char* what) {
    bool inFront = ForegroundIsOurs();
    if (inFront) InterlockedExchange(&g_wasInFront, 1);
    bool ok = AllowFocusGrab(g_wasInFront != 0, inFront);
    if (!ok) LogDistinct("focus: %s ignored while another program is in front (alt-tab)", what);
    return ok;
}

BOOL WINAPI G_SetForegroundWindow(HWND h) { return Allowed("SetForegroundWindow") ? g_setFg(h) : FALSE; }
BOOL WINAPI G_AttachThreadInput(DWORD a, DWORD b, BOOL attach) {
    if (attach && !Allowed("AttachThreadInput")) return FALSE;
    return g_attach(a, b, attach);
}
BOOL WINAPI G_ShowWindow(HWND h, int cmd) { return g_show(h, GuardedShowCmd(cmd, Allowed("ShowWindow"))); }
BOOL WINAPI G_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT f) {
    if (!(f & SWP_NOACTIVATE) && !Allowed("SetWindowPos")) f |= SWP_NOACTIVATE | SWP_NOZORDER;
    return g_setPos(h, after, x, y, cx, cy, f);
}
BOOL WINAPI G_SetCursorPos(int x, int y) { return Allowed("SetCursorPos") ? g_setCursor(x, y) : TRUE; }   // mouse look re-centring
}  // namespace

bool WantFocusGuard(bool knownExe, int iniValue) { return knownExe && iniValue != 0; }

bool ShouldPauseInBackground(bool enabled, bool gameWasInFront, bool gameInFront) {
    return enabled && gameWasInFront && !gameInFront;
}

bool WaitWhileInBackground(bool (*inFront)(), DWORD sleepMs) {
    while (!inFront()) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); return false; }   // the game's loop ends
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        // wake at once for any message, sent ones included: DirectInput passes mouse input through this thread,
        // so a plain Sleep here would stall the mouse for the whole desktop
        MsgWaitForMultipleObjectsEx(0, nullptr, sleepMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return true;
}

bool AllowFocusGrab(bool gameWasInFront, bool gameInFront) { return gameInFront || !gameWasInFront; }

int GuardedShowCmd(int cmd, bool allowed) {
    if (allowed) return cmd;
    switch (cmd) {
    case SW_SHOWNORMAL: case SW_RESTORE: return SW_SHOWNOACTIVATE;
    case SW_SHOW: return SW_SHOWNA;
    default: return cmd;
    }
}

void NoteForeground() {
    bool inFront = ForegroundIsOurs();
    if (inFront) { if (!g_wasInFront) InterlockedExchange(&g_wasInFront, 1); return; }
    if (g_pause < 0) g_pause = IniInt("Window", "PauseInBackground", 1);
    if (!ShouldPauseInBackground(g_pause != 0, g_wasInFront != 0, false)) return;
    Log("focus: game paused while another program is in front");
    if (WaitWhileInBackground(ForegroundIsOurs, 50)) Log("focus: game resumed");
}

int InstallFocusGuard(HMODULE exe) {
    int n = 0;
    void* o = nullptr;
    if (PatchImport(exe, "user32.dll", "SetForegroundWindow", (void*)&G_SetForegroundWindow, &o)) { g_setFg = (SetFg_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "AttachThreadInput", (void*)&G_AttachThreadInput, &o)) { g_attach = (Attach_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "ShowWindow", (void*)&G_ShowWindow, &o)) { g_show = (ShowWnd_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "SetWindowPos", (void*)&G_SetWindowPos, &o)) { g_setPos = (SetPos_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "SetCursorPos", (void*)&G_SetCursorPos, &o)) { g_setCursor = (SetCursorPos_t)o; ++n; }
    Log("focus: guard installed on %d of 5 imports", n);
    return n;
}
