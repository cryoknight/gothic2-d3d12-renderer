#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include "log.h"

static FILE* g_log = nullptr;
static bool g_tried = false;

void RLog(const char* fmt, ...) {
    if (!g_log && !g_tried) {
        g_tried = true;
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        while (n > 0 && path[n - 1] != L'\\') --n;
        wcscpy(path + n, L"g2render.log");
        g_log = _wfsopen(path, L"w", 0x40 /* _SH_DENYNO */);
    }
    if (!g_log) return;
    char line[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fprintf(g_log, "[%8lu] %s\n", GetTickCount(), line);
    fflush(g_log);
}
