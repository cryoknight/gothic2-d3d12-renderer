#include "focus_guard.h"
#include "iat.h"
#include <intrin.h>

namespace {
volatile LONG g_wasInFront = 0;

typedef BOOL(WINAPI* SetFg_t)(HWND);
typedef BOOL(WINAPI* Attach_t)(DWORD, DWORD, BOOL);
typedef BOOL(WINAPI* ShowWnd_t)(HWND, int);
typedef BOOL(WINAPI* SetPos_t)(HWND, HWND, int, int, int, int, UINT);
typedef BOOL(WINAPI* SetCursorPos_t)(int, int);
typedef HWND(WINAPI* GetFg_t)();
SetFg_t g_setFg = nullptr;
Attach_t g_attach = nullptr;
ShowWnd_t g_show = nullptr;
SetPos_t g_setPos = nullptr;
SetCursorPos_t g_setCursor = nullptr;
GetFg_t g_getFg = nullptr;
// Gothic2.exe 2.6 fix, sysEvents: where its GetForegroundWindow call returns to, and the game's window handle
const uintptr_t kEventLoopReturn = 0x50553B;
HWND* const kGameWindow = (HWND*)0x8D422C;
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
HWND WINAPI G_GetForegroundWindow() {
    HWND real = g_getFg();
    if ((uintptr_t)_ReturnAddress() != kEventLoopReturn) return real;
    HWND told = ForegroundForGame(real, *kGameWindow, true);
    if (told != real) LogDistinct("focus: %s kept while another program is in front (alt-tab)", "fullscreen mode");
    return told;
}
}  // namespace

HWND ForegroundForGame(HWND real, HWND game, bool fromEventLoop) { return fromEventLoop && game ? game : real; }

static SendMsg_t g_send = nullptr;
static LRESULT WINAPI G_SendMessageA(HWND h, UINT msg, WPARAM w, LPARAM l) { return SendWithoutHanging(h, msg, w, l, g_send, SendMessageTimeoutA); }

LRESULT SendWithoutHanging(HWND h, UINT msg, WPARAM w, LPARAM l, SendMsg_t send, SendMsgTimed_t timed) {
    if (h != HWND_BROADCAST) return send(h, msg, w, l);
    DWORD_PTR answer = 0;
    timed(h, msg, w, l, SMTO_ABORTIFHUNG, 200, &answer);
    return (LRESULT)answer;
}

bool InstallBroadcastGuard(HMODULE exe) {
    void* o = nullptr;
    g_send = SendMessageA;   // set before the patch: it may be called at once
    return PatchImport(exe, "user32.dll", "SendMessageA", (void*)&G_SendMessageA, &o);
}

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
    if (g_pause < 0) g_pause = IniInt("Window", "PauseInBackground", 0);
    if (!ShouldPauseInBackground(g_pause != 0, g_wasInFront != 0, false)) return;
    Log("focus: game paused while another program is in front");
    if (WaitWhileInBackground(ForegroundIsOurs, 50)) Log("focus: game resumed");
}

int InstallFocusGuard(HMODULE exe, bool borderless) {
    int n = 0;
    void* o = nullptr;
    if (PatchImport(exe, "user32.dll", "SetForegroundWindow", (void*)&G_SetForegroundWindow, &o)) { g_setFg = (SetFg_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "AttachThreadInput", (void*)&G_AttachThreadInput, &o)) { g_attach = (Attach_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "ShowWindow", (void*)&G_ShowWindow, &o)) { g_show = (ShowWnd_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "SetWindowPos", (void*)&G_SetWindowPos, &o)) { g_setPos = (SetPos_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "SetCursorPos", (void*)&G_SetCursorPos, &o)) { g_setCursor = (SetCursorPos_t)o; ++n; }
    if (borderless && PatchImport(exe, "user32.dll", "GetForegroundWindow", (void*)&G_GetForegroundWindow, &o)) { g_getFg = (GetFg_t)o; ++n; }
    Log("focus: guard installed on %d of %d imports", n, borderless ? 6 : 5);
    return n;
}
