// Alt-tab: Gothic takes focus back from other programs (SetForegroundWindow + AttachThreadInput in its window code).
// Its imports of those calls are patched: once the game has been in front, a focus grab while another program is
// in front is refused (ShowWindow and SetWindowPos still run, without activating).
#pragma once
#include "common.h"

// Whether to install the guard: a known exe and [Window] FocusGuard (default 1) not 0.
bool WantFocusGuard(bool knownExe, int iniValue);
// True when a focus grab by the game may go ahead.
bool AllowFocusGrab(bool gameWasInFront, bool gameInFront);
// The ShowWindow command to use: the same one when allowed, its non-activating twin when refused.
int GuardedShowCmd(int cmd, bool allowed);
// The foreground window the game is told about. Its event loop leaves fullscreen when another window is in front and
// returns when its own window is active; our borderless window never minimises, so both held at once and the display
// mode flipped every few seconds, rebuilding the renderer each time. The event loop is always told the game is in front.
HWND ForegroundForGame(HWND real, HWND game, bool fromEventLoop);
// Patches Gothic2.exe's user32 imports. borderless: our own renderer shows the game (steadies the event loop, above).
// Returns how many were patched.
int InstallFocusGuard(HMODULE exe, bool borderless);
// At its start Gothic sends a message to every top-level window and waits for all the answers: one frozen program (seen: a
// crash helper of a video editor) kept it from starting at all, without a window. Broadcasts now skip windows that do not answer.
typedef LRESULT(WINAPI* SendMsg_t)(HWND, UINT, WPARAM, LPARAM);
typedef LRESULT(WINAPI* SendMsgTimed_t)(HWND, UINT, WPARAM, LPARAM, UINT, UINT, PDWORD_PTR);
LRESULT SendWithoutHanging(HWND h, UINT msg, WPARAM w, LPARAM l, SendMsg_t send, SendMsgTimed_t timed);
// Patches the exe's SendMessageA. Called from DllMain, as the game does this before its first DirectDraw call.
bool InstallBroadcastGuard(HMODULE exe);
// Called every frame: remembers that the game has been in front; with [Window] PauseInBackground=1 (default 0: the mouse stays frozen while paused),
// waits while another program is in front (after the game has been in front once).
void NoteForeground();
// The pause rule: enabled, the game has been in front, and it is not now.
bool ShouldPauseInBackground(bool enabled, bool gameWasInFront, bool gameInFront);
// Waits (at most sleepMs at a time, waking for any message), dispatching this thread's messages, until inFront() is true (returns true) or WM_QUIT
// arrives (re-posted for the game's own loop; returns false).
bool WaitWhileInBackground(bool (*inFront)(), DWORD sleepMs);
