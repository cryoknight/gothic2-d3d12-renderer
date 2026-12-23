#include "common.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <wchar.h>
#include <set>
#include <string>

static wchar_t g_dir[MAX_PATH];
static CRITICAL_SECTION g_logLock;
static FILE* g_log = nullptr;
static DWORD g_t0 = 0;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK InitOnce(PINIT_ONCE, PVOID, PVOID*) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)&InitOnce, &self);
    DWORD n = GetModuleFileNameW(self, g_dir, MAX_PATH);
    while (n > 0 && g_dir[n - 1] != L'\\' && g_dir[n - 1] != L'/') --n;
    g_dir[n] = 0;
    InitializeCriticalSection(&g_logLock);
    g_t0 = GetTickCount();
    return TRUE;
}

const wchar_t* ModuleDir() {
    InitOnceExecuteOnce(&g_once, InitOnce, nullptr, nullptr);
    return g_dir;
}

void Log(const char* fmt, ...) {
    ModuleDir();
    char line[2048];
    int k = snprintf(line, sizeof(line), "[%8lu] ", GetTickCount() - g_t0);
    va_list ap; va_start(ap, fmt);
    vsnprintf(line + k, sizeof(line) - k, fmt, ap);
    va_end(ap);
    EnterCriticalSection(&g_logLock);
    if (!g_log) {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%sgothic_d3d12.log", g_dir);
        g_log = _wfopen(path, L"w");
    }
    if (g_log) { fputs(line, g_log); fputc('\n', g_log); fflush(g_log); }
    LeaveCriticalSection(&g_logLock);
}

double NowMs() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

int IniInt(const char* section, const char* key, int def) {
    wchar_t path[MAX_PATH], sec[64], k[64];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.ini", ModuleDir());
    MultiByteToWideChar(CP_ACP, 0, section, -1, sec, 64);
    MultiByteToWideChar(CP_ACP, 0, key, -1, k, 64);
    return (int)GetPrivateProfileIntW(sec, k, def, path);
}

bool IniWrite(const char* section, const char* key, const char* value) {
    wchar_t path[MAX_PATH], sec[64], k[64], v[256];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.ini", ModuleDir());
    MultiByteToWideChar(CP_ACP, 0, section, -1, sec, 64);
    MultiByteToWideChar(CP_ACP, 0, key, -1, k, 64);
    MultiByteToWideChar(CP_ACP, 0, value, -1, v, 256);
    return WritePrivateProfileStringW(sec, k, v, path) != 0;
}

void IniStr(const char* section, const char* key, const char* def, char* out, unsigned outSize) {
    wchar_t path[MAX_PATH], sec[64], k[64], d[128], v[256];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.ini", ModuleDir());
    MultiByteToWideChar(CP_ACP, 0, section, -1, sec, 64);
    MultiByteToWideChar(CP_ACP, 0, key, -1, k, 64);
    MultiByteToWideChar(CP_ACP, 0, def, -1, d, 128);
    GetPrivateProfileStringW(sec, k, d, v, 256, path);
    WideCharToMultiByte(CP_ACP, 0, v, -1, out, (int)outSize, nullptr, nullptr);
    if (outSize) out[outSize - 1] = 0;
}

static CRITICAL_SECTION* UnimplLock() {
    static CRITICAL_SECTION cs;
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, [](PINIT_ONCE, PVOID p, PVOID*) -> BOOL { InitializeCriticalSection((CRITICAL_SECTION*)p); return TRUE; }, &cs, nullptr);
    return &cs;
}
static const char* g_unimplSeen[256];
static uint32_t g_unimplCount = 0;

void Unimpl(const char* what) {
    EnterCriticalSection(UnimplLock());
    bool seen = false;
    for (uint32_t i = 0; i < g_unimplCount && !seen; ++i) seen = g_unimplSeen[i] == what || strcmp(g_unimplSeen[i], what) == 0;
    if (!seen && g_unimplCount < 256) g_unimplSeen[g_unimplCount++] = what;
    LeaveCriticalSection(UnimplLock());
    if (!seen) Log("unimplemented %s", what);
}
uint32_t UnimplCount() { return g_unimplCount; }

bool LogDistinct(const char* fmt, ...) {
    char buf[512];
    va_list a; va_start(a, fmt); vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    static std::set<std::string>* seen = new std::set<std::string>();   // never freed: usable during shutdown
    EnterCriticalSection(UnimplLock());
    bool fresh = seen->size() < 512 && seen->insert(buf).second;
    LeaveCriticalSection(UnimplLock());
    if (fresh) Log("%s", buf);
    return fresh;
}

bool ForegroundIsOurs() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}
