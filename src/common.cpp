#include "common.h"
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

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

int IniInt(const char* section, const char* key, int def) {
    wchar_t path[MAX_PATH], sec[64], k[64];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.ini", ModuleDir());
    MultiByteToWideChar(CP_ACP, 0, section, -1, sec, 64);
    MultiByteToWideChar(CP_ACP, 0, key, -1, k, 64);
    return (int)GetPrivateProfileIntW(sec, k, def, path);
}
