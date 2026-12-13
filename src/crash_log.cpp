#include <stdio.h>
#include <string.h>
#include "crash_log.h"
#include "common.h"
#include <intrin.h>

static int AppendModuleFrames(char* line, int n, int cap, const uintptr_t* sp, int words, HMODULE m, const char* name);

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
            // the game's and our own frames further up say who is waiting; system DLL frames alone do not
            n = AppendModuleFrames(line, n, sizeof(line), (const uintptr_t*)sp, 4096, GetModuleHandleA(nullptr), "Gothic2.exe");
            n = AppendModuleFrames(line, n, sizeof(line), (const uintptr_t*)sp, 4096, GetModuleHandleA("ddraw.dll"), "ddraw.dll");
        }
        ResumeThread(t);
    }
    CloseHandle(t);
    Log("%s", line);
    // a modal dialog (an error message box) on the game's thread would explain a frozen game with music playing
    EnumThreadWindows(tid, [](HWND w, LPARAM) -> BOOL {
        if (!IsWindowVisible(w)) return TRUE;
        char cls[64] = {}, title[160] = {};
        GetClassNameA(w, cls, sizeof(cls));
        GetWindowTextA(w, title, sizeof(title));
        char text[256] = {};
        HWND st = FindWindowExA(w, nullptr, "Static", nullptr);
        while (st && !text[0]) { GetWindowTextA(st, text, sizeof(text)); st = FindWindowExA(w, st, "Static", nullptr); }
        LogDistinct("hang: window on the game thread: class \"%s\" title \"%s\" text \"%s\"", cls, title, text);
        return TRUE;
    }, 0);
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

int CodeReturnCandidates(const uintptr_t* stack, int n, uintptr_t begin, uintptr_t end, uintptr_t* out, int max) {
    int found = 0;
    for (int i = 0; i < n && found < max; ++i)
        if (stack[i] >= begin && stack[i] < end) out[found++] = stack[i];
    return found;
}

static bool ModuleRange(HMODULE m, uintptr_t* begin, uintptr_t* end) {
    if (!m) return false;
    const BYTE* b = (const BYTE*)m;
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
    *begin = (uintptr_t)b; *end = (uintptr_t)b + nt->OptionalHeader.SizeOfImage;
    return true;
}

// stack words of a module, as "+0x..." offsets, appended to line
static int AppendModuleFrames(char* line, int n, int cap, const uintptr_t* sp, int words, HMODULE m, const char* name) {
    uintptr_t b, e;
    if (!ModuleRange(m, &b, &e)) return n;
    uintptr_t c[16];
    int k = 0;
    __try { k = CodeReturnCandidates(sp, words, b, e, c, 16); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    n += sprintf_s(line + n, cap - n, " | %s:", name);
    for (int i = 0; i < k && n < cap - 16; ++i) n += sprintf_s(line + n, cap - n, " +0x%X", (unsigned)(c[i] - b));
    return n;
}

void LogGameCallers(const char* what) {
    ULONG_PTR lo = 0, hi = 0;
    GetCurrentThreadStackLimits(&lo, &hi);
    const uintptr_t* sp = (const uintptr_t*)_AddressOfReturnAddress();
    int words = (int)(((uintptr_t)hi - (uintptr_t)sp) / sizeof(uintptr_t));
    if (words > 4096) words = 4096;
    char line[512];
    int n = sprintf_s(line, "callers of %s", what);
    n = AppendModuleFrames(line, n, sizeof(line), sp, words, GetModuleHandleA(nullptr), "Gothic2.exe");
    LogDistinct("%s", line);
}
