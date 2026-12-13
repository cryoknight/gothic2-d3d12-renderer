#include <stdio.h>
#include <string.h>
#include "crash_log.h"
#include "common.h"

namespace {
volatile LONG g_logged = 0;
const LONG kMaxLogged = 8;

bool Serious(DWORD code) {
    // 0xE06D7363 = C++ throw, 0x406D1388 = thread naming, 0x4001000A/0x40010006 = debug strings
    return code >= 0xC0000000u && code != 0xE06D7363u;
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (!Serious(code) || InterlockedIncrement(&g_logged) > kMaxLogged) return EXCEPTION_CONTINUE_SEARCH;
    void* at = ep->ExceptionRecord->ExceptionAddress;
    HMODULE mod = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)at, &mod)) {
        GetModuleFileNameA(mod, name, MAX_PATH);
    }
    ULONG_PTR info0 = ep->ExceptionRecord->NumberParameters > 0 ? ep->ExceptionRecord->ExceptionInformation[0] : 0;
    ULONG_PTR info1 = ep->ExceptionRecord->NumberParameters > 1 ? ep->ExceptionRecord->ExceptionInformation[1] : 0;
    Log("exception %08lX at %p (%s+0x%X) thread %lu info %Ix %Ix (first chance; may be handled)", code, at,
        strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name, (unsigned)((uintptr_t)at - (uintptr_t)mod),
        GetCurrentThreadId(), info0, info1);
    return EXCEPTION_CONTINUE_SEARCH;   // never handle: the game's own handlers run as before
}
}  // namespace

void InstallCrashLog() {
    static bool done = false;
    if (done) return;
    done = true;
    AddVectoredExceptionHandler(0, OnException);   // 0 = called after other vectored handlers
}

void LogProcessDetach(void* reserved) {
    Log("process detach (%s)", reserved ? "process exiting" : "FreeLibrary");
}


bool HangReportDue(unsigned sinceBeatMs, bool gameInFront, int reportsSoFar) {
    return gameInFront && reportsSoFar < 3 && sinceBeatMs >= 5000u + 10000u * (unsigned)reportsSoFar;
}

namespace {
volatile LONG g_beat = 0;          // GetTickCount of the last presented frame
volatile LONG g_mainTid = 0;

const char* ModName(const void* at, uintptr_t* off) {
    static char name[MAX_PATH];
    HMODULE mod = nullptr;
    strcpy_s(name, "?");
    *off = (uintptr_t)at;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)at, &mod) && mod) {
        GetModuleFileNameA(mod, name, MAX_PATH);
        *off = (uintptr_t)at - (uintptr_t)mod;
        const char* b = strrchr(name, '\\');
        return b ? b + 1 : name;
    }
    return nullptr;
}

bool InFront() {
    DWORD pid = 0;
    HWND f = GetForegroundWindow();
    return f && GetWindowThreadProcessId(f, &pid) && pid == GetCurrentProcessId();
}

void ReportHang(DWORD tid, unsigned since) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, tid);
    if (!t) { Log("hang: no frame for %u ms (main thread not readable)", since); return; }
    char line[1024];
    int n = sprintf_s(line, "hang: no frame for %u ms; main thread", since);
    if (SuspendThread(t) != (DWORD)-1) {
        CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(t, &c)) {
#ifdef _WIN64
            const uintptr_t ip = c.Rip, sp = c.Rsp;
#else
            const uintptr_t ip = c.Eip, sp = c.Esp;
#endif
            uintptr_t off;
            const char* m = ModName((const void*)ip, &off);
            n += sprintf_s(line + n, sizeof(line) - n, " at %s+0x%X; stack:", m ? m : "?", (unsigned)off);
            int found = 0;
            for (int i = 0; i < 512 && found < 14 && n < (int)sizeof(line) - 48; ++i) {
                uintptr_t v = 0;
                __try { v = ((const uintptr_t*)sp)[i]; } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
                if (v < 0x10000) continue;
                const char* vm = ModName((const void*)v, &off);
                if (!vm) continue;
                n += sprintf_s(line + n, sizeof(line) - n, " %s+0x%X", vm, (unsigned)off);
                ++found;
            }
        }
        ResumeThread(t);
    }
    CloseHandle(t);
    Log("%s", line);
}

DWORD WINAPI Watch(void*) {
    int reports = 0;
    LONG lastBeat = g_beat;
    for (;;) {
        Sleep(500);
        const LONG b = g_beat;
        if (b != lastBeat) {
            if (reports) Log("hang: frames again after %u ms", (unsigned)(b - lastBeat));
            lastBeat = b; reports = 0;
            continue;
        }
        const unsigned since = (unsigned)(GetTickCount() - (DWORD)b);
        if (HangReportDue(since, InFront(), reports)) { ReportHang((DWORD)g_mainTid, since); ++reports; }
    }
}
}  // namespace

void HangWatchBeat() {
    InterlockedExchange(&g_beat, (LONG)GetTickCount());
    if (!g_mainTid) {
        InterlockedExchange(&g_mainTid, (LONG)GetCurrentThreadId());
        if (HANDLE h = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr)) CloseHandle(h);
    }
}
