// g2hook ddraw.dll: forwards every DirectDraw export to GOG's wrapper (ddraw_gog.dll next to us; the system
// ddraw.dll if that is missing) and runs G2HookInit on the first call (never inside DllMain/loader lock).
#include "common.h"
#include "build_id.h"
#include "g2hook_init.h"
#include <wchar.h>

static const char* const kNames[] = {
    "AcquireDDThreadLock", "CompleteCreateSysmemSurface", "D3DParseUnknownCommand", "DDInternalLock",
    "DDInternalUnlock", "DirectDrawCreate", "DirectDrawCreateClipper", "DirectDrawCreateEx",
    "DirectDrawEnumerateA", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW", "DirectDrawEnumerateW",
    "DllGetClassObject", "ReleaseDDThreadLock"};
const int kCount = sizeof(kNames) / sizeof(kNames[0]);
extern "C" void* g_fn[kCount] = {};
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static HMODULE LoadTarget() {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%sddraw_gog.dll", ModuleDir());
    HMODULE m = LoadLibraryW(path);
    if (m) return m;
    Log("g2hook: ddraw_gog.dll not found (error %lu) - using the system ddraw.dll", GetLastError());
    GetSystemDirectoryW(path, MAX_PATH);
    wcscat(path, L"\\ddraw.dll");
    return LoadLibraryW(path);
}

static BOOL CALLBACK InitOnce(PINIT_ONCE, PVOID, PVOID*) {
    HMODULE target = LoadTarget();
    HMODULE sys = nullptr;
    for (int i = 0; i < kCount; ++i) {
        g_fn[i] = target ? (void*)GetProcAddress(target, kNames[i]) : nullptr;
        if (!g_fn[i]) {   // fall back per export so every stub always has a real target with the right ABI
            if (!sys) {
                wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH); wcscat(path, L"\\ddraw.dll");
                sys = LoadLibraryW(path);
            }
            g_fn[i] = sys ? (void*)GetProcAddress(sys, kNames[i]) : nullptr;
            Log("g2hook: export %s missing in target, using system ddraw (%p)", kNames[i], g_fn[i]);
        }
    }
    G2HookInitWithChecksum(LoadedExeChecksum());
    return TRUE;
}

extern "C" void __stdcall EnsureInit() { InitOnceExecuteOnce(&g_once, InitOnce, nullptr, nullptr); }

#define FWD(name, idx) \
    extern "C" __declspec(naked) void Fwd_##name() { \
        __asm pushad \
        __asm call EnsureInit \
        __asm popad \
        __asm jmp dword ptr [g_fn + 4 * idx] \
    }
FWD(AcquireDDThreadLock, 0)
FWD(CompleteCreateSysmemSurface, 1)
FWD(D3DParseUnknownCommand, 2)
FWD(DDInternalLock, 3)
FWD(DDInternalUnlock, 4)
FWD(DirectDrawCreate, 5)
FWD(DirectDrawCreateClipper, 6)
FWD(DirectDrawCreateEx, 7)
FWD(DirectDrawEnumerateA, 8)
FWD(DirectDrawEnumerateExA, 9)
FWD(DirectDrawEnumerateExW, 10)
FWD(DirectDrawEnumerateW, 11)
FWD(DllGetClassObject, 12)
FWD(ReleaseDDThreadLock, 13)

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
    return TRUE;
}
