#include "focus_guard.h"
#include "iat.h"

namespace {
volatile LONG g_wasInFront = 0;

typedef BOOL(WINAPI* SetFg_t)(HWND);
typedef BOOL(WINAPI* Attach_t)(DWORD, DWORD, BOOL);
typedef BOOL(WINAPI* ShowWnd_t)(HWND, int);
typedef BOOL(WINAPI* SetPos_t)(HWND, HWND, int, int, int, int, UINT);
SetFg_t g_setFg = nullptr;
Attach_t g_attach = nullptr;
ShowWnd_t g_show = nullptr;
SetPos_t g_setPos = nullptr;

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
}  // namespace

bool WantFocusGuard(bool knownExe, int iniValue) { return knownExe && iniValue != 0; }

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
    if (!g_wasInFront && ForegroundIsOurs()) InterlockedExchange(&g_wasInFront, 1);
}

int InstallFocusGuard(HMODULE exe) {
    int n = 0;
    void* o = nullptr;
    if (PatchImport(exe, "user32.dll", "SetForegroundWindow", (void*)&G_SetForegroundWindow, &o)) { g_setFg = (SetFg_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "AttachThreadInput", (void*)&G_AttachThreadInput, &o)) { g_attach = (Attach_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "ShowWindow", (void*)&G_ShowWindow, &o)) { g_show = (ShowWnd_t)o; ++n; }
    if (PatchImport(exe, "user32.dll", "SetWindowPos", (void*)&G_SetWindowPos, &o)) { g_setPos = (SetPos_t)o; ++n; }
    Log("focus: guard installed on %d of 4 imports", n);
    return n;
}
