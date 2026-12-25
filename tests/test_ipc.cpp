// Tests for the link to g2render.exe (x64): launches the real build\g2render.exe next to this test.
#include "common.h"
#include "render_link.h"
#include "ipc/g2ipc.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <wchar.h>
#include <string>

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_failed; } } while (0)
#define RUN(t) do { printf("%s\n", #t); t(); } while (0)

static bool WaitFor(bool (*cond)(), DWORD ms) {
    DWORD t0 = GetTickCount();
    while (!cond()) {
        if (GetTickCount() - t0 > ms) return false;
        Sleep(5);
    }
    return true;
}
static bool StateIsUp() { ControlBlock* c = LinkControl(); return c && c->rendererState == 1; }

static void test_link_handshake() {
    CHECK(LinkStart(ModuleDir()));
    CHECK(WaitFor(StateIsUp, 2000));
    ControlBlock* c = LinkControl();
    CHECK(c && c->magic == G2IPC_MAGIC);
    CHECK(c && c->version == G2IPC_VERSION);
    CHECK(c && c->parentPid == GetCurrentProcessId());
    CHECK(LinkAlive());
    size_t blobSize = 0;
    uint8_t* blob = LinkBlob(&blobSize);
    CHECK(blob != nullptr);
    CHECK(blobSize == 256u << 20);   // [World] BlobMB default
    if (blob) { blob[0] = 1; blob[blobSize - 1] = 2; }   // the whole region is writable
}

static void test_frame_ack_roundtrip() {
    ControlBlock* c = LinkControl();
    CHECK(c != nullptr);
    if (!c) return;
    int late = 0;
    for (int i = 0; i < 100; ++i) {
        FramePacket* p = LinkNextPacket();
        CHECK(p != nullptr);
        if (!p) return;
        p->view[0] = (float)i;
        LinkSendFrame();
        CHECK(p->frameSeq == c->frameSeq);
        if (!LinkWaitAck(100)) ++late;
        if (c->rendererFrameDone != c->frameSeq) ++late;
    }
    CHECK(late == 0);
    CHECK(c->frameSeq >= 100);
}

static void test_renderer_dies_with_parent_job() {
    HANDLE child = nullptr;
    CHECK(DuplicateHandle(GetCurrentProcess(), LinkProcess(), GetCurrentProcess(), &child, SYNCHRONIZE, FALSE, 0));
    LinkStop();
    CHECK(!LinkAlive());
    CHECK(LinkControl() == nullptr);
    CHECK(child && WaitForSingleObject(child, 2000) == WAIT_OBJECT_0);
    if (child) CloseHandle(child);
}

static int CountInLog(const char* needle) {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.log", ModuleDir());
    FILE* f = _wfsopen(path, L"rb", 0x40 /* _SH_DENYNO */);
    if (!f) return -1;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    fclose(f);
    int count = 0;
    for (size_t at = all.find(needle); at != std::string::npos; at = all.find(needle, at + 1)) ++count;
    return count;
}
static FILETIME WrittenAt(const wchar_t* name) {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%s%s", ModuleDir(), name);
    WIN32_FILE_ATTRIBUTE_DATA a = {};
    GetFileAttributesExW(path, GetFileExInfoStandard, &a);
    return a.ftLastWriteTime;
}

static void test_relaunch_keeps_the_section() {
    CHECK(LinkStart(ModuleDir()));
    CHECK(WaitFor(StateIsUp, 2000));
    ControlBlock* c = LinkControl();
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    if (!c || !blob) { CHECK(false); return; }
    blob[size - 1] = 77;
    c->worldSeq = 5; c->rtW = 3; c->upscalers = 9;
    CHECK(LinkState() == LinkHealth::Fine);
    LinkNextPacket(); LinkSendFrame();
    CHECK(LinkWaitAck(1000));
    strcpy_s(c->message, "no picture today");                // why it ends
    ((TexRingHeader*)blob)->writePos = 640;                 // left in the ring by the old one
    TerminateProcess(LinkProcess(), 1);
    CHECK(WaitForSingleObject(LinkProcess(), 2000) == WAIT_OBJECT_0);
    CHECK(LinkState() == LinkHealth::Ended && !LinkAlive());
    LinkNextPacket(); LinkSendFrame();                      // a frame nobody answered
    CHECK(!LinkWaitAck(50));
    CHECK(LinkRelaunch());
    CHECK(LinkControl() == c && LinkBlob(nullptr) == blob && blob[size - 1] == 77);
    CHECK(CountInLog("no picture today") == 1 && !c->message[0]);
    const FILETIME first = WrittenAt(L"g2render-before.log");
    CHECK(c->worldSeq == 0 && c->rtW == 3 && c->upscalers == 9 && ((TexRingHeader*)blob)->writePos == 0);
    CHECK(WaitFor(StateIsUp, 2000));
    CHECK(LinkAlive() && LinkState() == LinkHealth::Fine && c->rendererFrameDone == c->frameSeq);
    LinkNextPacket(); LinkSendFrame();
    CHECK(LinkWaitAck(1000));
    CHECK(LinkRelaunch());                                  // one that still runs is ended first
    const FILETIME second = WrittenAt(L"g2render-before.log");
    CHECK(first.dwLowDateTime && !CompareFileTime(&first, &second));   // of several in a row the first log is kept: it says what began it
    CHECK(WaitFor(StateIsUp, 2000));
    LinkNextPacket(); LinkSendFrame();
    CHECK(LinkWaitAck(1000));
    LinkStop();
    CHECK(!LinkRelaunch() && LinkState() == LinkHealth::Fine);   // no link: nothing to look after
}


static void test_missing_renderer_falls_back() {
    std::wstring dir = std::wstring(ModuleDir()) + L"noexe\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    CHECK(!LinkStart(dir.c_str()));
    CHECK(!LinkStart(dir.c_str()));
    CHECK(!LinkAlive());
    CHECK(CountInLog("g2render.exe not found") == 1);
}

static void test_version_mismatch_refused() {
    CHECK(LinkStartVersion(ModuleDir(), 0));
    HANDLE child = LinkProcess();
    CHECK(child && WaitForSingleObject(child, 2000) == WAIT_OBJECT_0);
    ControlBlock* c = LinkControl();
    CHECK(c && c->rendererState == -1);
    CHECK(c && c->message[0] != 0);
    if (c) printf("  renderer said: %s\n", c->message);
    CHECK(!LinkAlive() && LinkState() == LinkHealth::Refused);
    LinkStop();
}

static void test_skin_vertex_layout() {
    CHECK(sizeof(SkinVertex) == 124);
    CHECK(offsetof(SkinVertex, localNrm) == 48 && offsetof(SkinVertex, weight) == 96);
    CHECK(offsetof(SkinVertex, node) == 112 && offsetof(SkinVertex, uv) == 116);
    CHECK(sizeof(MeshRecord) == 96 && offsetof(MeshRecord, kind) == 24 && offsetof(MeshRecord, name) == 32 && offsetof(TexRecord, name) == 32);
    CHECK(G2IPC_VERSION == 27u);
    CHECK(G2WorldRegionOffset((uint64_t)kG2MinBlobMB << 20) + (32ull << 20) <= (uint64_t)kG2MinBlobMB << 20);   // room for a level
    CHECK(sizeof(ModelInstance) == 976 && kG2MaxModelExtraMorphs == 3);
    CHECK(sizeof(PreviewInstance) == 32 + 64 + 64 + 8 * 56);
    CHECK(kG2MaxPreviews == 100 && kG2PreviewCell == 384 && kG2PreviewPerRow == 10 && kG2PreviewAtlas == 4096);
    CHECK(G2PreviewOffset(256u << 20) == G2ModelOffset(256u << 20) + G2ModelRegion());
    CHECK(G2WorldRegionOffset(256u << 20) == G2EffectOffset(256u << 20) + G2EffectRegion() && G2EffectOffset(256u << 20) == G2PreviewOffset(256u << 20) + G2PreviewRegion());
    CHECK(G2PreviewRegion() >= 3 * G2PreviewSlotBytes());
    CHECK(G2PreviewSlotOffset(256u << 20, 4) == G2PreviewOffset(256u << 20) + G2PreviewSlotBytes());
    CHECK(sizeof(VobInstance) == 16 + 64 + 8 * 56 + 16 && offsetof(VobInstance, transparency) == 16 + 64 + 8 * 56 && offsetof(VobInstance, wind) == 12);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    Log("test_ipc start");
    RUN(test_link_handshake);
    RUN(test_frame_ack_roundtrip);
    RUN(test_renderer_dies_with_parent_job);
    RUN(test_missing_renderer_falls_back);
    RUN(test_version_mismatch_refused);
    RUN(test_relaunch_keeps_the_section);
    RUN(test_skin_vertex_layout);
    printf(g_failed ? "FAILED (%d)\n" : "ALL PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
