#include <stdio.h>
#include <string.h>
#include "crash_log.h"
#include "common.h"
#include <intrin.h>

static int AppendModuleFrames(char* line, int n, int cap, const uintptr_t* sp, int words, HMODULE m, const char* name);

#include <tlhelp32.h>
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


bool HangReportDue(unsigned sinceBeatMs, unsigned inFrontMs, int reportsSoFar) {
    const unsigned due = 5000u + 10000u * (unsigned)reportsSoFar;
    return reportsSoFar < 3 && sinceBeatMs >= due && inFrontMs >= due;
}

size_t StackWordsToCopy(uintptr_t sp, uintptr_t regionEnd, size_t max) {
    if (sp >= regionEnd) return 0;
    const size_t n = (regionEnd - sp) / sizeof(uintptr_t);
    return n < max ? n : max;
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
    static const bool autotest = GetEnvironmentVariableA("G2_AUTOTEST", nullptr, 0) != 0;   // unattended: never in front
    if (autotest) return true;
    DWORD pid = 0;
    HWND f = GetForegroundWindow();
    return f && GetWindowThreadProcessId(f, &pid) && pid == GetCurrentProcessId();
}

void ReportThread(DWORD tid, unsigned since, const char* who) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, tid);
    if (!t) { Log("hang: no frame for %u ms (%s not readable)", since, who); return; }
    char line[1024];
    int n = sprintf_s(line, "hang: no frame for %u ms; %s", since, who);
    // While the thread is suspended it may hold the loader lock, the heap lock or our log lock: take only its
    // context and a bounded copy of its stack (never a fault, never a lock), resume it, then resolve and log.
    static uintptr_t stack[4096];
    size_t words = 0;
    uintptr_t ip = 0;
    bool haveContext = false;
    if (SuspendThread(t) != (DWORD)-1) {
        CONTEXT c = {};
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(t, &c)) {
#ifdef _WIN64
            ip = c.Rip; const uintptr_t sp = c.Rsp;
#else
            ip = c.Eip; const uintptr_t sp = c.Esp;
#endif
            MEMORY_BASIC_INFORMATION mbi = {};
            if (VirtualQuery((const void*)sp, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
                !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
                words = StackWordsToCopy(sp, (uintptr_t)mbi.BaseAddress + mbi.RegionSize, 4096);
                memcpy(stack, (const void*)sp, words * sizeof(uintptr_t));
            }
            haveContext = true;
        }
        ResumeThread(t);
    }
    CloseHandle(t);
    if (haveContext) {
        uintptr_t off;
        const char* m = ModName((const void*)ip, &off);
        n += sprintf_s(line + n, sizeof(line) - n, " at %s+0x%X; stack:", m ? m : "?", (unsigned)off);
        int found = 0;
        for (size_t i = 0; i < words && i < 512 && found < 14 && n < (int)sizeof(line) - 48; ++i) {
            const uintptr_t v = stack[i];
            if (v < 0x10000) continue;
            const char* vm = ModName((const void*)v, &off);
            if (!vm) continue;
            n += sprintf_s(line + n, sizeof(line) - n, " %s+0x%X", vm, (unsigned)off);
            ++found;
        }
        // the game's and our own frames further up say who is waiting; system DLL frames alone do not
        n = AppendModuleFrames(line, n, sizeof(line), stack, (int)words, GetModuleHandleA(nullptr), "Gothic2.exe");
        n = AppendModuleFrames(line, n, sizeof(line), stack, (int)words, GetModuleHandleA("ddraw.dll"), "ddraw.dll");
    }
    Log("%s", line);
}

void ReportHang(DWORD tid, unsigned since) {
    ReportThread(tid, since, "main thread");
    // the thread it waits for may be another one of the game's (its texture loader)
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te = {sizeof(te)};
        int n = 0;
        for (BOOL ok = Thread32First(snap, &te); ok && n < 40; ok = Thread32Next(snap, &te)) {
            if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == tid || te.th32ThreadID == GetCurrentThreadId()) continue;
            char who[32];
            sprintf_s(who, "thread %lu", te.th32ThreadID);
            ReportThread(te.th32ThreadID, since, who);
            ++n;
        }
        CloseHandle(snap);
    }
    // a modal dialog (an error message box) on the game's thread would explain a frozen game with music playing
    EnumThreadWindows(tid, [](HWND w, LPARAM) -> BOOL {
        if (!IsWindowVisible(w)) return TRUE;
        // InternalGetWindowText reads the stored text: GetWindowText would send WM_GETTEXT to the hung thread
        char cls[64] = {}, title[160] = {}, text[256] = {};
        wchar_t wt[256] = {};
        GetClassNameA(w, cls, sizeof(cls));
        if (InternalGetWindowText(w, wt, 160)) WideCharToMultiByte(CP_ACP, 0, wt, -1, title, sizeof(title), nullptr, nullptr);
        HWND st = FindWindowExA(w, nullptr, "Static", nullptr);
        while (st && !text[0]) {
            if (InternalGetWindowText(st, wt, 256)) WideCharToMultiByte(CP_ACP, 0, wt, -1, text, sizeof(text), nullptr, nullptr);
            st = FindWindowExA(w, st, "Static", nullptr);
        }
        LogDistinct("hang: window on the game thread: class \"%s\" title \"%s\" text \"%s\"", cls, title, text);
        return TRUE;
    }, 0);
}

DWORD WINAPI Watch(void*) {
    int reports = 0;
    LONG lastBeat = g_beat;
    DWORD frontSince = 0;   // GetTickCount when the game last came to the front (0 = in the background)
    for (;;) {
        Sleep(500);
        if (!InFront()) frontSince = 0;
        else if (!frontSince) frontSince = GetTickCount() | 1;
        const LONG b = g_beat;
        if (b != lastBeat) {
            if (reports) Log("hang: frames again after %u ms", (unsigned)(b - lastBeat));
            lastBeat = b; reports = 0;
            continue;
        }
        const unsigned since = (unsigned)(GetTickCount() - (DWORD)b);
        if (HangReportDue(since, frontSince ? (unsigned)(GetTickCount() - frontSince) | 1u : 0u, reports)) { ReportHang((DWORD)g_mainTid, since); ++reports; }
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
