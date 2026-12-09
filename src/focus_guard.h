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
// Patches Gothic2.exe's user32 imports. Returns how many were patched.
int InstallFocusGuard(HMODULE exe);
// Called every frame: remembers that the game has been in front; with [Window] PauseInBackground=1 (default 0: the mouse stays frozen while paused),
// waits while another program is in front (after the game has been in front once).
void NoteForeground();
// The pause rule: enabled, the game has been in front, and it is not now.
bool ShouldPauseInBackground(bool enabled, bool gameWasInFront, bool gameInFront);
// Waits (at most sleepMs at a time, waking for any message), dispatching this thread's messages, until inFront() is true (returns true) or WM_QUIT
// arrives (re-posted for the game's own loop; returns false).
bool WaitWhileInBackground(bool (*inFront)(), DWORD sleepMs);
