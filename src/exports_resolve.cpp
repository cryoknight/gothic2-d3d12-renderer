#include "exports_resolve.h"
#include "common.h"

const char* const kExportNames[kExportCount] = {
    "AcquireDDThreadLock", "CompleteCreateSysmemSurface", "D3DParseUnknownCommand", "DDInternalLock",
    "DDInternalUnlock", "DirectDrawCreate", "DirectDrawCreateClipper", "DirectDrawCreateEx",
    "DirectDrawEnumerateA", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW", "DirectDrawEnumerateW",
    "DllGetClassObject", "ReleaseDDThreadLock"};
// stdcall argument bytes of each export (what its `ret N` must pop)
const int kExportArgBytes[kExportCount] = {0, 4, 8, 8, 4, 12, 12, 16, 8, 12, 12, 8, 12, 0};

#define FAIL_STUB(n) \
    extern "C" __declspec(naked) void FailStub##n() { __asm mov eax, 0x80004005 __asm ret n }
extern "C" __declspec(naked) void FailStub0() { __asm mov eax, 0x80004005 __asm ret }
FAIL_STUB(4)
FAIL_STUB(8)
FAIL_STUB(12)
FAIL_STUB(16)

static void* FailStubFor(int argBytes) {
    switch (argBytes) {
    case 0: return (void*)&FailStub0;
    case 4: return (void*)&FailStub4;
    case 8: return (void*)&FailStub8;
    case 12: return (void*)&FailStub12;
    default: return (void*)&FailStub16;
    }
}

void ResolveExports(HMODULE target, HMODULE sys, void** out) {
    for (int i = 0; i < kExportCount; ++i) {
        out[i] = target ? (void*)GetProcAddress(target, kExportNames[i]) : nullptr;
        if (out[i]) continue;
        out[i] = sys ? (void*)GetProcAddress(sys, kExportNames[i]) : nullptr;
        if (out[i]) {
            Log("g2hook: export %s missing in GOG's ddraw, using the system ddraw (%p)", kExportNames[i], out[i]);
        } else {
            out[i] = FailStubFor(kExportArgBytes[i]);
            Log("g2hook: export %s unavailable - it will return DDERR_GENERIC", kExportNames[i]);
        }
    }
}

BOOL CALLBACK ReentrantOnce::Cb(PINIT_ONCE, PVOID ctx, PVOID*) {
    auto self = (ReentrantOnce*)ctx;
    self->initThread_ = GetCurrentThreadId();
    self->fn_();
    self->initThread_ = 0;
    return TRUE;
}
void ReentrantOnce::Run(void (*fn)()) {
    if (initThread_ == GetCurrentThreadId()) return;   // re-entry from inside fn: callers get the fail stubs
    fn_ = fn;
    InitOnceExecuteOnce(&once_, Cb, this, nullptr);
}

void FailExports(void** out) {
    for (int i = 0; i < kExportCount; ++i) out[i] = FailStubFor(kExportArgBytes[i]);
}
