// g2hook ddraw.dll: forwards every DirectDraw export to GOG's wrapper (ddraw_gog.dll next to us; the system
// ddraw.dll if that is missing) and runs G2HookInit on the first call (never inside DllMain/loader lock).
#include "common.h"
#include "build_id.h"
#include "g2hook_init.h"
#include "exports_resolve.h"
#include "crash_log.h"
#include "d3d7_trace.h"
#include <wchar.h>

extern "C" void* g_fn[kExportCount] = {};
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
    wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH); wcscat(path, L"\\ddraw.dll");
    HMODULE sys = LoadLibraryW(path);
    ResolveExports(target, sys, g_fn);   // never leaves an entry null
    if (IniInt("Debug", "TraceD3D7", 0)) TraceInstallExports(g_fn);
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

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
    if (reason == DLL_PROCESS_DETACH) {
        if (IniInt("Debug", "TraceD3D7", 0)) TraceDump("exit");
        LogProcessDetach(reserved);
    }
    return TRUE;
}
