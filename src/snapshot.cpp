#include "snapshot.h"
#include <stdio.h>
#include <vector>
#include <wchar.h>

std::wstring SnapshotStem() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%04u%02u%02u-%02u%02u%02u-%03u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return name;
}

std::wstring SaveSnapshot(const uint32_t* px, UINT w, UINT h, const std::wstring& stem) {
    if (!px || !w || !h) return L"";
    std::wstring dir = std::wstring(ModuleDir()) + L"gothic_d3d12_snapshots\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring path = dir + (stem.empty() ? SnapshotStem() : stem) + L".bmp";
    size_t row = ((size_t)w * 3 + 3) & ~(size_t)3;
    BITMAPFILEHEADER fh = {};
    BITMAPINFOHEADER ih = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = (DWORD)(fh.bfOffBits + row * h);
    ih.biSize = sizeof(ih); ih.biWidth = (LONG)w; ih.biHeight = (LONG)h; ih.biPlanes = 1; ih.biBitCount = 24; ih.biCompression = BI_RGB;
    ih.biSizeImage = (DWORD)(row * h);
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) { Log("snapshot: cannot write %ls", path.c_str()); return L""; }
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);
    std::vector<uint8_t> line(row, 0);
    for (UINT y = 0; y < h; ++y) {
        const uint32_t* s = px + (size_t)(h - 1 - y) * w;   // BMP rows are bottom first
        for (UINT x = 0; x < w; ++x) { line[x * 3] = (uint8_t)s[x]; line[x * 3 + 1] = (uint8_t)(s[x] >> 8); line[x * 3 + 2] = (uint8_t)(s[x] >> 16); }
        fwrite(line.data(), 1, row, f);
    }
    bool ok = ferror(f) == 0;
    fclose(f);
    if (!ok) { DeleteFileW(path.c_str()); return L""; }
    Log("snapshot: %ls (%ux%u)", path.c_str(), w, h);
    return path;
}

bool SnapshotChordDown(bool keypadMinus, bool f12, bool ctrl, bool shift) { return keypadMinus || (f12 && ctrl && shift); }
bool SnapshotKeyPressed() {
    static bool wasDown = false;
    const bool down = SnapshotChordDown((GetAsyncKeyState(VK_SUBTRACT) & 0x8000) != 0, (GetAsyncKeyState(VK_F12) & 0x8000) != 0,
                                        (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0, (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    bool pressed = down && !wasDown;
    wasDown = down;
    return pressed && ForegroundIsOurs();
}
