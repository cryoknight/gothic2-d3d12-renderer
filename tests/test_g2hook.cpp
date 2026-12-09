// Unit tests for g2hook. Build: build_test.bat; run: build\test_g2hook.exe (exit code = failures).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string>
#include "common.h"
#include "build_id.h"
#include "hook.h"
#include "g2hook_init.h"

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

int main() {
    RUN(test_identify_checksum);
    RUN(test_paths_from_module_dir);
    RUN(test_unsupported_checksum_passthrough);
    RUN(test_forwarding_resolves_all_exports);
    printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail;
}
