#include "render_link.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace {
HANDLE g_map = nullptr, g_req = nullptr, g_ack = nullptr, g_job = nullptr, g_proc = nullptr;
uint8_t* g_view = nullptr;
size_t g_blobSize = 0;

void CloseH(HANDLE& h) { if (h) { CloseHandle(h); h = nullptr; } }

bool Fail(const char* what) {
    Log("link: %s failed (error %lu)", what, GetLastError());
    LinkStop();
    return false;
}

wchar_t g_dir[MAX_PATH];   // where g2render.exe is
ULONGLONG g_relaunchedAt = 0;
DWORD Launch() {           // into the job; its process id, 0 when it did not start
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 32];
    swprintf(exe, MAX_PATH, L"%sg2render.exe", g_dir);
    swprintf(cmd, MAX_PATH + 32, L"\"%ls\" %lu", exe, GetCurrentProcessId());
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, g_dir, &si, &pi)) return 0;
    if (!AssignProcessToJobObject(g_job, pi.hProcess)) {
        const DWORD why = GetLastError();
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        SetLastError(why);
        return 0;
    }
    g_proc = pi.hProcess;
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return pi.dwProcessId;
}
}

bool LinkStart(const wchar_t* exeDir) { return LinkStartVersion(exeDir, G2IPC_VERSION); }

bool LinkStartVersion(const wchar_t* exeDir, uint32_t version) {
    LinkStop();
    wchar_t exe[MAX_PATH];
    swprintf(exe, MAX_PATH, L"%sg2render.exe", exeDir);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        LOG_ONCE("link: g2render.exe not found in %ls - the world stays on the stream", exeDir);
        return false;
    }
    int mb = IniInt("World", "BlobMB", 256);
    if (mb < (int)kG2MinBlobMB) mb = kG2MinBlobMB;
    if (mb > 1024) mb = 1024;
    g_blobSize = (size_t)mb << 20;
    const uint64_t total = (uint64_t)kG2BlobOffset + g_blobSize;
    const DWORD pid = GetCurrentProcessId();
    wchar_t name[64];
    swprintf(name, 64, L"Local\\g2r_%lu_map", pid);
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, (DWORD)(total >> 32), (DWORD)total, name);
    if (!g_map) return Fail("CreateFileMapping");
    g_view = (uint8_t*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)total);
    if (!g_view) return Fail("MapViewOfFile");
    swprintf(name, 64, L"Local\\g2r_%lu_req", pid);
    g_req = CreateEventW(nullptr, FALSE, FALSE, name);
    swprintf(name, 64, L"Local\\g2r_%lu_ack", pid);
    g_ack = CreateEventW(nullptr, FALSE, FALSE, name);
    if (!g_req || !g_ack) return Fail("CreateEvent");

    ControlBlock* c = (ControlBlock*)g_view;
    memset(c, 0, sizeof(*c));
    c->magic = G2IPC_MAGIC;
    c->version = version;
    c->parentPid = pid;
    c->blobSize = g_blobSize;
    G2TexRingInit(g_view + kG2BlobOffset, G2TexRingRegion(g_blobSize));
    G2TexRingInit(g_view + kG2BlobOffset + G2MeshRingOffset(g_blobSize), G2MeshRingRegion(g_blobSize));

    g_job = CreateJobObjectW(nullptr, nullptr);
    if (!g_job) return Fail("CreateJobObject");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof(li))) return Fail("SetInformationJobObject");

    wcscpy_s(g_dir, exeDir);
    const DWORD child = Launch();
    if (!child) return Fail("starting g2render.exe");
    Log("link: g2render.exe started (pid %lu, blob %d MB)", child, mb);
    return true;
}

bool LinkAlive() {
    if (!g_proc || !g_view) return false;
    if (WaitForSingleObject(g_proc, 0) != WAIT_TIMEOUT) return false;
    return ((ControlBlock*)g_view)->rendererState == 1;
}

ControlBlock* LinkControl() { return (ControlBlock*)g_view; }

uint8_t* LinkBlob(size_t* size) {
    if (size) *size = g_view ? g_blobSize : 0;
    return g_view ? g_view + kG2BlobOffset : nullptr;
}

FramePacket* LinkNextPacket() {
    if (!g_view) return nullptr;
    const uint32_t next = ((ControlBlock*)g_view)->frameSeq + 1;
    FramePacket* p = (FramePacket*)(g_view + G2PacketOffset(next));
    p->frameSeq = next;
    return p;
}

void LinkSendFrame() {
    if (!g_view) return;
    ControlBlock* c = (ControlBlock*)g_view;
    const uint32_t next = c->frameSeq + 1;
    ((FramePacket*)(g_view + G2PacketOffset(next)))->frameSeq = next;
    MemoryBarrier();
    InterlockedExchange((volatile LONG*)&c->frameSeq, (LONG)next);
    SetEvent(g_req);
}

bool LinkWaitAck(DWORD ms) {
    if (!g_view) return false;
    ControlBlock* c = (ControlBlock*)g_view;
    const double t0 = NowMs();
    for (;;) {
        if (*(volatile uint32_t*)&c->rendererFrameDone == c->frameSeq) return true;
        const double spent = NowMs() - t0;
        if (spent >= ms) return false;
        HANDLE hs[2] = {g_ack, g_proc};
        const DWORD left = (DWORD)(ms - spent) + 1;   // round up: never a 0 ms busy loop
        if (WaitForMultipleObjects(2, hs, FALSE, left) == WAIT_OBJECT_0 + 1) return false;   // renderer died
    }
}

void LinkSendBetween() {
    if (!g_view) return;
    MemoryBarrier();
    InterlockedIncrement((volatile LONG*)&((ControlBlock*)g_view)->betweenSeq);
    SetEvent(g_req);
}
bool LinkWaitBetween(DWORD ms) {
    if (!g_view) return false;
    ControlBlock* c = (ControlBlock*)g_view;
    const double t0 = NowMs();
    for (;;) {
        if (*(volatile uint32_t*)&c->betweenDone == c->betweenSeq) return true;
        const double spent = NowMs() - t0;
        if (spent >= ms) return false;
        HANDLE hs[2] = {g_ack, g_proc};
        if (WaitForMultipleObjects(2, hs, FALSE, (DWORD)(ms - spent) + 1) == WAIT_OBJECT_0 + 1) return false;   // renderer died
    }
}

LinkHealth LinkState() {
    if (!g_view) return LinkHealth::Fine;
    if (((ControlBlock*)g_view)->rendererState == -1) return LinkHealth::Refused;
    return !g_proc || WaitForSingleObject(g_proc, 0) != WAIT_TIMEOUT ? LinkHealth::Ended : LinkHealth::Fine;
}

bool LinkRelaunch() {
    if (!g_view || !g_job) return false;
    ControlBlock* c = (ControlBlock*)g_view;
    c->rendererState = 0;                    // gone, also while Windows still takes it down: no more frames for it
    if (g_proc) {
        TerminateProcess(g_proc, 1);
        if (WaitForSingleObject(g_proc, 2000) != WAIT_OBJECT_0) {   // it may still write into the section
            Log("link: the old g2render.exe does not end");
            return false;
        }
        CloseH(g_proc);
    }
    wchar_t log[MAX_PATH], kept[MAX_PATH];   // a new one starts its log anew: the old one says what happened
    swprintf(log, MAX_PATH, L"%sg2render.log", g_dir);
    swprintf(kept, MAX_PATH, L"%sg2render-before.log", g_dir);
    const ULONGLONG now = GetTickCount64();
    if (!g_relaunchedAt || now - g_relaunchedAt > 60000) MoveFileExW(log, kept, MOVEFILE_REPLACE_EXISTING);   // of several in a row the first
    g_relaunchedAt = now;
    c->message[sizeof(c->message) - 1] = 0;
    if (c->message[0]) Log("link: the old g2render.exe said: %s", c->message);
    c->message[0] = 0;
    c->worldSeq = 0;
    c->rendererWorldSeq = 0;
    c->rendererState = 0;                    // the old one may just have written it
    c->rendererFrameDone = c->frameSeq;      // nobody answers those any more
    c->betweenDone = c->betweenSeq;
    G2TexRingInit(g_view + kG2BlobOffset, G2TexRingRegion(g_blobSize));
    G2TexRingInit(g_view + kG2BlobOffset + G2MeshRingOffset(g_blobSize), G2MeshRingRegion(g_blobSize));
    ResetEvent(g_req);
    ResetEvent(g_ack);
    MemoryBarrier();
    const DWORD child = Launch();
    if (child) Log("link: g2render.exe started again (pid %lu)", child);
    else Log("link: g2render.exe did not start again (error %lu)", GetLastError());
    return child != 0;
}

HANDLE LinkProcess() { return g_proc; }

void LinkStop() {
    CloseH(g_job);   // kill-on-close ends the renderer
    g_relaunchedAt = 0;
    CloseH(g_proc);
    CloseH(g_req);
    CloseH(g_ack);
    if (g_view) { UnmapViewOfFile(g_view); g_view = nullptr; }
    CloseH(g_map);
    g_blobSize = 0;
}
