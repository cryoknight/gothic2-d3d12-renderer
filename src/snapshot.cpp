#include "snapshot.h"
#include <stdio.h>
#include <vector>
#include <wchar.h>

std::wstring SaveSnapshot(const uint32_t* px, UINT w, UINT h) {
    if (!px || !w || !h) return L"";
    std::wstring dir = std::wstring(ModuleDir()) + L"gothic_d3d12_snapshots\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%04u%02u%02u-%02u%02u%02u-%03u.bmp", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::wstring path = dir + name;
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

static bool ForegroundIsOurs() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}

bool SnapshotKeyPressed() {
    static bool wasDown = false;
    bool down = (GetAsyncKeyState(VK_F12) & 0x8000) && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    bool pressed = down && !wasDown;
    wasDown = down;
    return pressed && ForegroundIsOurs();
}

// GDI copy of a window's client area (PrintWindow asks the window to render, which also works for DWM-composed
// D3D9 windows; BitBlt from the screen is the fallback).
static bool CaptureWindowGdi(HWND hwnd, std::vector<uint32_t>& px, UINT& w, UINT& h) {
    RECT rc;
    if (!GetClientRect(hwnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return false;
    w = (UINT)rc.right; h = (UINT)rc.bottom;
    HDC wdc = GetDC(hwnd);
    HDC mdc = CreateCompatibleDC(wdc);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = (LONG)w; bi.bmiHeader.biHeight = -(LONG)h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mdc, bmp);
        ok = PrintWindow(hwnd, mdc, PW_CLIENTONLY | 2 /* PW_RENDERFULLCONTENT */) != FALSE;
        if (!ok) ok = BitBlt(mdc, 0, 0, (int)w, (int)h, wdc, 0, 0, SRCCOPY) != FALSE;
        GdiFlush();
        if (ok) px.assign((const uint32_t*)bits, (const uint32_t*)bits + (size_t)w * h);
        SelectObject(mdc, old);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(hwnd, wdc);
    return ok;
}

static DWORD WINAPI GdiSnapshotThread(LPVOID) {
    for (;;) {
        Sleep(50);
        if (!SnapshotKeyPressed()) continue;
        HWND fg = GetForegroundWindow();
        std::vector<uint32_t> px;
        UINT w = 0, h = 0;
        if (CaptureWindowGdi(fg, px, w, h)) SaveSnapshot(px.data(), w, h);
        else Log("snapshot: GDI capture failed");
    }
}

void StartGdiSnapshotThread() {
    static LONG started = 0;
    if (InterlockedExchange(&started, 1)) return;
    HANDLE t = CreateThread(nullptr, 0, GdiSnapshotThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}
