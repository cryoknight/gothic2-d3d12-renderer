#include "d3d7/window.h"
#include "autotest.h"

void MakeBorderless(HWND hwnd, UINT w, UINT h) {
    if (!hwnd || !IsWindow(hwnd) || !w || !h) return;
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoA(mon, &mi);
    const RECT& m = mi.rcMonitor;
    LONG mw = m.right - m.left, mh = m.bottom - m.top;
    LONG ww = (LONG)w, wh = (LONG)h;
    if (ww >= mw && wh >= mh) { ww = mw; wh = mh; }
    LONG x = m.left + (mw - ww) / 2, y = m.top + (mh - wh) / 2;
    if (AutoTestActive()) x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 100;   // off the screen
    LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    LONG ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
    SetWindowLongA(hwnd, GWL_STYLE, (style & WS_VISIBLE) | WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
    SetWindowLongA(hwnd, GWL_EXSTYLE, (ex & ~(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE)) |
                                          (AutoTestActive() ? WS_EX_NOACTIVATE : 0));
    // drop "always on top" (left over from exclusive-mode habits) so alt-tab shows other windows above the game
    HWND after = (ex & WS_EX_TOPMOST) ? HWND_NOTOPMOST : nullptr;
    UINT flags = SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_NOOWNERZORDER | (after ? 0 : SWP_NOZORDER);
    SetWindowPos(hwnd, after, x, y, ww, wh, flags);
    Log("window: borderless %ldx%ld at %ld,%ld", ww, wh, x, y);
}
