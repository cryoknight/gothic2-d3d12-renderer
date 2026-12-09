#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include <string>
#include "draw_origin.h"
#include "common.h"
#include "hook.h"
#include "g2_addresses.h"
#include "g2_prologues.h"
#include "world_dump.h"

int ScanCallers(const uint32_t* stack, size_t n, uintptr_t lo, uintptr_t hi, bool (*isCallSite)(uintptr_t), uintptr_t out[2]) {
    int found = 0;
    for (size_t i = 0; i < n && found < 2; ++i) {
        uintptr_t v = stack[i];
        if (v >= lo && v < hi && isCallSite(v)) out[found++] = v;
    }
    return found;
}

bool IsCallSite(uintptr_t ra) {
    const uint8_t* p = (const uint8_t*)ra;
    if (p[-5] == 0xE8) return true;                                   // call rel32
    auto isCallModrm = [](uint8_t m) { return ((m >> 3) & 7) == 2; };   // FF /2
    if (p[-2] == 0xFF && isCallModrm(p[-1]) && ((p[-1] >> 6) == 3 || ((p[-1] >> 6) == 0 && (p[-1] & 7) != 4 && (p[-1] & 7) != 5))) return true;
    if (p[-3] == 0xFF && isCallModrm(p[-2]) && (p[-2] >> 6) == 1 && (p[-2] & 7) != 4) return true;   // [reg+disp8]
    if (p[-4] == 0xFF && isCallModrm(p[-3]) && (p[-3] >> 6) == 1 && (p[-3] & 7) == 4) return true;   // [sib+disp8]
    if (p[-6] == 0xFF && isCallModrm(p[-5]) && (((p[-5] >> 6) == 0 && (p[-5] & 7) == 5) || ((p[-5] >> 6) == 2 && (p[-5] & 7) != 4))) return true;
    if (p[-7] == 0xFF && isCallModrm(p[-6]) && (p[-6] >> 6) == 2 && (p[-6] & 7) == 4) return true;   // [sib+disp32]
    return false;
}

namespace {
struct Key {
    uint32_t fvf; int prim; uintptr_t c1, c2; bool bsp;
    bool operator==(const Key& o) const { return fvf == o.fvf && prim == o.prim && c1 == o.c1 && c2 == o.c2 && bsp == o.bsp; }
};
struct KeyHash {
    size_t operator()(const Key& k) const { return (k.c1 * 2654435761u) ^ (k.c2 * 40503u) ^ k.fvf ^ ((size_t)k.prim << 20) ^ (k.bsp ? 0x5bd1e995 : 0); }
};
std::unordered_map<Key, uint32_t, KeyHash> g_counts;
bool g_on = false, g_inBsp = false;
uintptr_t g_lo = 0, g_hi = 0;
uint32_t g_frames = 0;
const void* g_dumpedTree = nullptr;
void* t_bsp = nullptr;

bool NumPolys(const void* tree, int* n) {
    __try { *n = *(const int*)((const uint8_t*)tree + 0x24); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// zCBspTree::Render (thiscall, no arguments): marks its draws; dumps each new level's world mesh once.
void __fastcall D_BspRender(void* self, void*) {
    int n = 0;
    if (self != g_dumpedTree && NumPolys(self, &n) && n > 1000) {
        g_dumpedTree = self;
        DrawOriginDump("before world dump");
        std::wstring path = std::wstring(ModuleDir()) + L"gothic_d3d12_world.bin";
        DumpWorld(self, path.c_str());
    }
    g_inBsp = true;
    ((void(__fastcall*)(void*, void*))t_bsp)(self, nullptr);
    g_inBsp = false;
}
}  // namespace

void DrawOriginInstall() {
    g_on = IniInt("Debug", "DrawOrigins", 0) != 0;
    if (!g_on) return;
    auto base = (uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
        if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            g_lo = (uintptr_t)base + sec->VirtualAddress;
            g_hi = g_lo + sec->Misc.VirtualSize;
            break;
        }
    const HookSpec hooks[] = {{g2::zCBspTree_Render, (void*)&D_BspRender, g2::zCBspTree_Render_prologue,
                               sizeof(g2::zCBspTree_Render_prologue), &t_bsp, "zCBspTree::Render"}};
    bool ok = InstallHookSet(hooks, 1);
    Log("origins: on, exe code %08X-%08X, zCBspTree::Render hook %s", (unsigned)g_lo, (unsigned)g_hi, ok ? "installed" : "NOT installed");
}
bool DrawOriginsOn() { return g_on; }

void NoteDrawOrigin(uint32_t fvf, int prim) {
    if (!g_on || !g_lo) return;
    const uint32_t* sp = (const uint32_t*)_AddressOfReturnAddress();
    auto top = (const uint32_t*)((NT_TIB*)NtCurrentTeb())->StackBase;
    size_t n = std::min<size_t>(top - sp, 2048);
    uintptr_t c[2] = {0, 0};
    ScanCallers(sp, n, g_lo, g_hi, IsCallSite, c);
    NoteDrawOriginFor(fvf, prim, c[0], c[1]);
}
void NoteDrawOriginFor(uint32_t fvf, int prim, uintptr_t c1, uintptr_t c2) { ++g_counts[Key{fvf, prim, c1, c2, g_inBsp}]; }
void SetInBspRender(bool on) { g_inBsp = on; }
uint32_t DrawOriginCount(uint32_t fvf, uintptr_t c1, bool inBsp) {
    uint32_t n = 0;
    for (auto& kv : g_counts) if (kv.first.fvf == fvf && kv.first.c1 == c1 && kv.first.bsp == inBsp) n += kv.second;
    return n;
}
void DrawOriginReset() { g_counts.clear(); g_inBsp = false; }
void DrawOriginDump(const char* why) {
    std::vector<std::pair<Key, uint32_t>> v(g_counts.begin(), g_counts.end());
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
    Log("origins: %s (%u distinct)", why, (unsigned)v.size());
    for (size_t i = 0; i < v.size() && i < 40; ++i)
        Log("origin fvf=%03X prim=%d c1=%08X c2=%08X bsp=%d n=%u", v[i].first.fvf, v[i].first.prim, (unsigned)v[i].first.c1,
            (unsigned)v[i].first.c2, v[i].first.bsp ? 1 : 0, v[i].second);
}
void DrawOriginOnFrame() {
    if (g_on && ++g_frames % 3000 == 0) DrawOriginDump("every 3000 frames");
}
