// g2render.exe (x64): renders Gothic II's static world for ddraw.dll. Started as "g2render.exe <parent pid>" inside
// the parent's kill-on-close job; also exits when the parent process ends. Log: g2render.log next to the exe.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "ipc/g2ipc.h"

static FILE* g_log = nullptr;

static void RLog(const char* fmt, ...) {
    if (!g_log) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        while (n > 0 && path[n - 1] != L'\\') --n;
        wcscpy(path + n, L"g2render.log");
        g_log = _wfsopen(path, L"w", 0x40 /* _SH_DENYNO */);
        if (!g_log) return;
    }
    char line[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fprintf(g_log, "[%8lu] %s\n", GetTickCount(), line);
    fflush(g_log);
}

static void Refuse(ControlBlock* c, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(c->message, sizeof(c->message), fmt, ap);
    va_end(ap);
    c->message[sizeof(c->message) - 1] = 0;
    MemoryBarrier();
    c->rendererState = -1;
    RLog("refused: %s", c->message);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { RLog("usage: g2render.exe <parent pid>"); return 2; }
    const DWORD pid = (DWORD)wcstoul(argv[1], nullptr, 10);
    wchar_t name[64];
    swprintf(name, 64, L"Local\\g2r_%lu_map", pid);
    HANDLE map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!map) { RLog("no section for pid %lu (error %lu)", pid, GetLastError()); return 3; }
    uint8_t* view = (uint8_t*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, kG2BlobOffset);
    if (!view) { RLog("MapViewOfFile failed (error %lu)", GetLastError()); return 3; }
    ControlBlock* c = (ControlBlock*)view;
    if (c->magic != G2IPC_MAGIC) { Refuse(c, "bad magic %08X", c->magic); return 4; }
    if (c->version != G2IPC_VERSION) {
        Refuse(c, "protocol version %u, g2render.exe speaks %u - reinstall both files", c->version, G2IPC_VERSION);
        return 4;
    }
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, pid);
    swprintf(name, 64, L"Local\\g2r_%lu_req", pid);
    HANDLE req = OpenEventW(SYNCHRONIZE, FALSE, name);
    swprintf(name, 64, L"Local\\g2r_%lu_ack", pid);
    HANDLE ack = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!parent || !req || !ack) { Refuse(c, "cannot open parent/events (error %lu)", GetLastError()); return 5; }

    RLog("running for pid %lu, blob %llu MB", pid, (unsigned long long)(c->blobSize >> 20));
    MemoryBarrier();
    c->rendererState = 1;
    HANDLE hs[2] = {parent, req};
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, hs, FALSE, 1000);
        if (w == WAIT_OBJECT_0) { RLog("parent exited"); break; }
        if (w != WAIT_OBJECT_0 + 1) continue;
        const uint32_t seq = *(volatile uint32_t*)&c->frameSeq;
        MemoryBarrier();
        // Task 4 draws the frame described by the packet at G2PacketOffset(seq) here.
        c->rendererFrameDone = seq;
        SetEvent(ack);
    }
    return 0;
}
