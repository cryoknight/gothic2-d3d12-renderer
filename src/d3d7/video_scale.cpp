#include "d3d7/video_scale.h"
#include <string.h>
#include <wchar.h>

namespace {
struct Copy { const uint8_t* dest; UINT pitch, x, y, w, h; bool valid; };
Copy g_copy = {};
CRITICAL_SECTION g_cs;
INIT_ONCE g_csOnce = INIT_ONCE_STATIC_INIT;
BOOL CALLBACK InitCs(PINIT_ONCE, PVOID, PVOID*) { InitializeCriticalSection(&g_cs); return TRUE; }
struct Guard {
    Guard() { InitOnceExecuteOnce(&g_csOnce, InitCs, nullptr, nullptr); EnterCriticalSection(&g_cs); }
    ~Guard() { LeaveCriticalSection(&g_cs); }
};

typedef int(__stdcall* BinkCopy_t)(void* bink, void* dest, int pitch, unsigned height, unsigned x, unsigned y, unsigned flags);
BinkCopy_t g_origCopy = nullptr;

int __stdcall HookedBinkCopy(void* bink, void* dest, int pitch, unsigned height, unsigned x, unsigned y, unsigned flags) {
    int r = g_origCopy(bink, dest, pitch, height, x, y, flags);
    if (bink && pitch > 0) {
        const UINT* hdr = (const UINT*)bink;   // BINK starts with Width, Height
        RecordVideoCopy(dest, (UINT)pitch, x, y, hdr[0], hdr[1], flags);
        LogDistinct("video: Bink frame %ux%u copied to %u,%u (pitch %d, height %u, flags %X)", hdr[0], hdr[1], x, y, pitch, height, flags);
    }
    return r;
}
}  // namespace

void RecordVideoCopy(const void* dest, UINT pitch, UINT x, UINT y, UINT w, UINT h, UINT flags) {
    switch (flags & 0xF0000000u) {   // BINKCOPY2XH / 2XHI double height, 2XW width, 2XWH / 2XWHI both
    case 0x10000000u: case 0x20000000u: h *= 2; break;
    case 0x30000000u: w *= 2; break;
    case 0x40000000u: case 0x50000000u: w *= 2; h *= 2; break;
    }
    Guard g;
    g_copy = Copy{(const uint8_t*)dest, pitch, x, y, w, h, dest && w && h};
}

bool TakeVideoRect(const void* mem, size_t size, UINT bpp, RECT& r) {
    Guard g;
    const uint8_t* m = (const uint8_t*)mem;
    if (!g_copy.valid || !bpp || g_copy.dest < m || g_copy.dest >= m + size) return false;
    size_t off = (size_t)(g_copy.dest - m);
    LONG row = (LONG)(off / g_copy.pitch), col = (LONG)((off % g_copy.pitch) / bpp);
    r = RECT{col + (LONG)g_copy.x, row + (LONG)g_copy.y, col + (LONG)(g_copy.x + g_copy.w), row + (LONG)(g_copy.y + g_copy.h)};
    g_copy.valid = false;
    return true;
}

RECT FitRect(UINT sw, UINT sh, UINT dw, UINT dh) {
    if (!sw || !sh) return RECT{0, 0, (LONG)dw, (LONG)dh};
    UINT w = dw, h = (UINT)((uint64_t)dw * sh / sw);
    if (h > dh) { h = dh; w = (UINT)((uint64_t)dh * sw / sh); }
    LONG x = (LONG)(dw - w) / 2, y = (LONG)(dh - h) / 2;
    return RECT{x, y, x + (LONG)w, y + (LONG)h};
}

bool ScaleVideos() {
    static int v = -1;
    if (v < 0) {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%sGothic.ini", ModuleDir());
        v = GetPrivateProfileIntW(L"GAME", L"scaleVideos", 1, path) ? 1 : 0;
    }
    return v != 0;
}

bool InstallBinkCopyHook(HMODULE exe) {
    auto base = (uint8_t*)exe;
    if (!base) return false;
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp((const char*)(base + imp->Name), "binkw32.dll") || !imp->OriginalFirstThunk) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + imp->OriginalFirstThunk);
        auto iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto byName = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)byName->Name, "_BinkCopyToBuffer@28")) continue;
            DWORD old;
            if (!VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), PAGE_READWRITE, &old)) return false;
            g_origCopy = (BinkCopy_t)iat->u1.Function;
            iat->u1.Function = (decltype(iat->u1.Function))&HookedBinkCopy;
            VirtualProtect(&iat->u1.Function, sizeof(iat->u1.Function), old, &old);
            Log("video: BinkCopyToBuffer hooked (scaleVideos=%d)", ScaleVideos() ? 1 : 0);
            return true;
        }
    }
    return false;
}
