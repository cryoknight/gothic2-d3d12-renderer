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
