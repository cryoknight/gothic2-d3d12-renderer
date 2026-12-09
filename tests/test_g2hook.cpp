// Unit tests for g2hook. Build: build_test.bat; run: build\test_g2hook.exe (exit code = failures).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <stdint.h>
#include "common.h"
#include "build_id.h"
#include "hook.h"
#include "g2hook_init.h"
#include "engine_probe.h"
#include "g2_addresses.h"

static int g_fail = 0;
#define CHECK(e) do { if (!(e)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); ++g_fail; } } while (0)
#define RUN(t) do { printf("%s\n", #t); t(); } while (0)

static std::string ReadFileStr(const std::wstring& path) {
    std::string s; FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return s;
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f); return s;
}

static std::wstring ExeDir() {
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p); return s.substr(0, s.find_last_of(L"\\/") + 1);
}

static void test_identify_checksum() {
    CHECK(IdentifyChecksum(0x008A3E89) == ExeBuild::G2_26Fix);
    CHECK(IdentifyChecksum(0x008A3EA9) == ExeBuild::G2_26Fix4GB);
    CHECK(IdentifyChecksum(0x008AE133) == ExeBuild::Unknown);
}

static void test_unsupported_checksum_passthrough() {
    G2HookInitWithChecksum(0x008AE133);
    CHECK(HookCount() == 0);
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("unsupported exe checksum 0x008AE133 - pass-through") != std::string::npos);
}

static void test_paths_from_module_dir() {
    wchar_t old[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, old);
    SetCurrentDirectoryW(L"C:\\Windows");
    CHECK(ExeDir() == ModuleDir());
    Log("path test line");
    std::string log = ReadFileStr(ExeDir() + L"gothic_d3d12.log");
    CHECK(log.find("path test line") != std::string::npos);
    SetCurrentDirectoryW(old);
}

static int g_devices = 0;
static BOOL WINAPI CountDev(GUID*, LPSTR, LPSTR, LPVOID, HMONITOR) { ++g_devices; return TRUE; }

static void test_forwarding_resolves_all_exports() {
    // build\fwd\ddraw.dll (ours) + build\fwd\ddraw_gog.dll (copy of GOG's), prepared by build_test.bat
    HMODULE m = LoadLibraryW((ExeDir() + L"fwd\\ddraw.dll").c_str());
    CHECK(m != nullptr);
    if (!m) return;
    const char* names[] = {"AcquireDDThreadLock", "CompleteCreateSysmemSurface", "D3DParseUnknownCommand",
        "DDInternalLock", "DDInternalUnlock", "DirectDrawCreate", "DirectDrawCreateClipper", "DirectDrawCreateEx",
        "DirectDrawEnumerateA", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW", "DirectDrawEnumerateW",
        "DllGetClassObject", "ReleaseDDThreadLock"};
    for (const char* n : names) {
        bool ok = GetProcAddress(m, n) != nullptr;
        if (!ok) printf("  missing export %s\n", n);
        CHECK(ok);
    }
    auto en = (HRESULT(WINAPI*)(LPDDENUMCALLBACKEXA, LPVOID, DWORD))GetProcAddress(m, "DirectDrawEnumerateExA");
    CHECK(en && en(CountDev, nullptr, 0) == DD_OK);
    CHECK(g_devices >= 1);
    std::string log = ReadFileStr(ExeDir() + L"fwd\\gothic_d3d12.log");
    CHECK(log.find("exe checksum 0x") != std::string::npos);
}

// Hook target with a known 6-byte prologue (push ebp; mov ebp,esp; sub esp,8): returns a*3+1.
extern "C" __declspec(naked) int __cdecl HookTarget(int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 8
        mov eax, [ebp + 8]
        lea eax, [eax + eax * 2 + 1]
        mov esp, ebp
        pop ebp
        ret
    }
}
static const uint8_t kTargetPrologue[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08};
static int (__cdecl* g_tramp)(int) = nullptr;
static int g_detourCalls = 0;
static int __cdecl HookDetour(int a) { ++g_detourCalls; return g_tramp(a); }

static void test_hook_local_function() {
    uint8_t before[6]; memcpy(before, (void*)&HookTarget, 6);
    CHECK(memcmp(before, kTargetPrologue, 6) == 0);
    int n0 = HookCount();
    CHECK(InstallJmpHook((uintptr_t)&HookTarget, (void*)&HookDetour, kTargetPrologue, 6, (void**)&g_tramp));
    CHECK(HookCount() == n0 + 1);
    CHECK(HookTarget(5) == 16);
    CHECK(g_detourCalls == 1);
    RemoveAllHooks();
    CHECK(memcmp((void*)&HookTarget, kTargetPrologue, 6) == 0);
    CHECK(HookTarget(2) == 7);
    CHECK(g_detourCalls == 1);
}

static void test_hook_rejects_mismatched_prologue() {
    const uint8_t wrong[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10};
    void* tramp = nullptr;
    CHECK(!InstallJmpHook((uintptr_t)&HookTarget, (void*)&HookDetour, wrong, 6, &tramp));
    CHECK(memcmp((void*)&HookTarget, kTargetPrologue, 6) == 0);
    CHECK(tramp == nullptr);
}

// ---------------------------------------------------------------- engine probe (simulated engine objects)
// A fake engine object: vtable slot 0 points at "mov eax, classdef; ret" bytes (never executed, only read).
struct FakeObj {
    uint8_t code[8];
    void* vtable[4];
    alignas(4) uint8_t mem[0x200];
    explicit FakeObj(uintptr_t classDef) {
        memset(mem, 0, sizeof(mem));
        code[0] = 0xB8; memcpy(code + 1, &classDef, 4); code[5] = 0xC3;
        vtable[0] = code;
        *(void**)mem = vtable;
    }
    void* ptr() { return mem; }
    template <class T> void set(size_t off, T v) { memcpy(mem + off, &v, sizeof(T)); }
};

static void test_classdef_read_without_calling() {
    FakeObj v(g2::ClassDef_oCNpc);
    CHECK(ProbeClassDefOf(v.ptr()) == g2::ClassDef_oCNpc);
}

static void test_vob_set_tracks_add_remove() {
    ProbeOnDispose();
    FakeObj a(1), b(2), c(3);
    ProbeOnVobAdded(a.ptr()); ProbeOnVobAdded(b.ptr()); ProbeOnVobAdded(c.ptr());
    ProbeOnVobRemoved(b.ptr());
    CHECK(VobCount() == 2);
    ProbeOnDispose();
}

static void test_world_cleared_on_dispose() {
    auto world = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    auto vob = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ProbeOnFrame(world);
    ProbeOnVobAdded(vob);
    ProbeOnDispose();
    VirtualFree(world, 0, MEM_RELEASE);
    VirtualFree(vob, 0, MEM_RELEASE);
    CHECK(VobCount() == 0);
    ProbeSampleNow();   // must not touch the freed world or vob
    CHECK(true);
}

static void test_probe_survives_bad_pointer() {
    ProbeOnDispose();
    auto page = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    ProbeOnVobAdded(page);
    for (int i = 0; i < 3; ++i) ProbeSampleNow();
    CHECK(ProbeItemDisabled("vobs"));
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("probe: vobs faults=3 (disabled)") != std::string::npos);
    ProbeOnDispose();
    VirtualFree(page, 0, MEM_RELEASE);
}

static void test_light_fields_decode() {
    FakeObj l(g2::ClassDef_zCVobLight);
    l.set<float>(g2::Vob_WorldPosX, 100.0f); l.set<float>(g2::Vob_WorldPosY, 200.0f); l.set<float>(g2::Vob_WorldPosZ, -300.0f);
    l.set<uint32_t>(g2::Light_Color, 0xFF8040C0u);
    l.set<float>(g2::Light_Range, 1500.0f);
    l.set<uint32_t>(g2::Light_Info, 0x20u);
    ProbeLight li;
    CHECK(ProbeDecodeLight(l.ptr(), &li));
    CHECK(li.enabled);
    CHECK(li.range == 1500.0f);
    CHECK(li.r == 0x80 && li.g == 0x40 && li.b == 0xC0);
    CHECK(li.pos[0] == 100.0f && li.pos[1] == 200.0f && li.pos[2] == -300.0f);
    FakeObj notLight(g2::ClassDef_oCItem);
    CHECK(!ProbeDecodeLight(notLight.ptr(), &li));
}

int main() {
    RUN(test_identify_checksum);
    RUN(test_paths_from_module_dir);
    RUN(test_unsupported_checksum_passthrough);
    RUN(test_forwarding_resolves_all_exports);
    RUN(test_hook_local_function);
    RUN(test_hook_rejects_mismatched_prologue);
    RUN(test_classdef_read_without_calling);
    RUN(test_vob_set_tracks_add_remove);
    RUN(test_world_cleared_on_dispose);
    RUN(test_probe_survives_bad_pointer);
    RUN(test_light_fields_decode);
    printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail;
}
