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

static std::wstring SnapshotDir() { return std::wstring(ModuleDir()) + L"gothic_d3d12_snapshots\\"; }

int ClearSnapshots() {
    const std::wstring dir = SnapshotDir();
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int gone = 0, left = 0;
    do {
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        bool stamp = true;                              // SnapshotStem: 8 digits, '-', 6 digits, '-', 3 digits
        for (int i = 0; i < 19 && stamp; ++i) stamp = i == 8 || i == 15 ? d.cFileName[i] == L'-' : d.cFileName[i] >= L'0' && d.cFileName[i] <= L'9';
        if (!stamp) continue;
        if (DeleteFileW((dir + d.cFileName).c_str())) ++gone; else ++left;
    } while (FindNextFileW(h, &d));
    FindClose(h);
    if (gone || left) Log("snapshots: %d files of earlier sessions deleted, %d could not be", gone, left);
    return gone;
}

std::wstring SaveSnapshot(const uint32_t* px, UINT w, UINT h, const std::wstring& stem) {
    if (!px || !w || !h) return L"";
    const std::wstring dir = SnapshotDir();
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

static uint32_t FvfStride(uint32_t fvf) {
    uint32_t s = 12;                                   // D3DFVF_XYZ
    if (fvf & 0x10) s += 12;                           // normal
    if (fvf & 0x40) s += 4;                            // diffuse
    if (fvf & 0x80) s += 4;                            // specular
    return s + ((fvf >> 8) & 15) * 8;                  // 2D texture coordinates
}
bool DrawScreenBox(const uint8_t* v, uint32_t fvf, uint32_t nv, const float m[16], const float vp[4], float box[4]) {
    if (!v || (fvf & 0x0E) != 0x02) return false;     // untransformed positions only
    const uint32_t stride = FvfStride(fvf);
    bool any = false;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (uint32_t i = 0; i < nv; ++i) {
        const float* p = (const float*)(v + (size_t)i * stride);
        const float w = p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15];
        if (w <= 1e-4f) continue;
        const float x = (p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12]) / w;
        const float y = (p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13]) / w;
        const float sx = vp[0] + (x * 0.5f + 0.5f) * vp[2], sy = vp[1] + (0.5f - y * 0.5f) * vp[3];
        if (!any) { x0 = x1 = sx; y0 = y1 = sy; any = true; continue; }
        x0 = sx < x0 ? sx : x0; x1 = sx > x1 ? sx : x1;
        y0 = sy < y0 ? sy : y0; y1 = sy > y1 ? sy : y1;
    }
    if (!any) return false;
    auto clampX = [&](float a) { return a < vp[0] ? vp[0] : a > vp[0] + vp[2] ? vp[0] + vp[2] : a; };
    auto clampY = [&](float a) { return a < vp[1] ? vp[1] : a > vp[1] + vp[3] ? vp[1] + vp[3] : a; };
    box[0] = clampX(x0); box[1] = clampY(y0); box[2] = clampX(x1); box[3] = clampY(y1);
    return true;
}
