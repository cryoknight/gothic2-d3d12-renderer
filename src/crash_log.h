// Diagnostics for unexplained game exits: serious exceptions and process detach go to gothic_d3d12.log.
#pragma once
#include <windows.h>
void InstallCrashLog();                 // vectored handler, logs (never handles) the first few serious exceptions
void LogProcessDetach(void* reserved);  // from DllMain: reserved != null means the process is exiting

// Hang watchdog (session 1C-5): PresentFrame beats; a background thread logs the main thread's position (EIP and
// return-address candidates on its stack, as module+offset) when no frame came for a while and the game is in front.
void HangWatchBeat();                   // from the game thread at every presented frame (starts the watchdog once)
bool HangReportDue(unsigned sinceBeatMs, bool gameInFront, int reportsSoFar);

// Values on a stack that fall inside [begin, end) - return-address candidates in one module - in stack order.
int CodeReturnCandidates(const uintptr_t* stack, int n, uintptr_t begin, uintptr_t end, uintptr_t* out, int max);
// Logs (once per distinct chain) the Gothic2.exe return-address candidates on the calling thread's stack.
void LogGameCallers(const char* what);
