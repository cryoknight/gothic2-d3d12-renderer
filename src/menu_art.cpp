#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "menu_art.h"

namespace {
using Bytes = std::vector<uint8_t>;
constexpr uint32_t kMaxFile = 64u << 20;

FILE* Open(const std::wstring& path) { return _wfsopen(path.c_str(), L"rb", _SH_DENYNO); }

bool ReadAll(const std::wstring& path, Bytes* out) {
    FILE* f = Open(path);
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    out->resize(n > 0 && (uint32_t)n < kMaxFile ? n : 0);
    const bool ok = !out->empty() && fread(out->data(), 1, out->size(), f) == out->size();
    fclose(f);
    return ok;
}

// One archive: a 296 byte header (comment 256, signature 16, entries, files, time, data size, catalog offset, version), a
// catalog of 80 byte entries (name 64 padded with spaces, offset or child, size, type, attributes). True: a file of that name.
bool FromArchive(const std::wstring& path, const char* name, uint32_t* time, Bytes* out) {
    FILE* f = Open(path);
    if (!f) return false;
    uint8_t h[296];
    uint32_t v[6] = {};
    bool found = false;
    if (fread(h, 1, sizeof(h), f) == sizeof(h) && !memcmp(h + 256, "PSVDSC_V2.00", 12)) {
        memcpy(v, h + 272, sizeof(v));
        if (v[0] <= 200000 && v[2] >= *time && !fseek(f, (long)v[4], SEEK_SET)) {
            Bytes cat((size_t)v[0] * 80);
            const size_t n = cat.empty() ? 0 : fread(cat.data(), 80, v[0], f);
            const size_t len = strlen(name);
            for (size_t i = 0; i < n && !found; ++i) {
                const uint8_t* e = &cat[i * 80];
                uint32_t a[3];                       // offset, size, type
                memcpy(a, e + 64, sizeof(a));
                if (a[2] & 0x80000000u) continue;    // a directory
                size_t end = 64;
                while (end && (e[end - 1] == ' ' || !e[end - 1])) --end;
                if (end != len || _strnicmp((const char*)e, name, len) || !a[1] || a[1] > kMaxFile) continue;
                Bytes b(a[1]);
                if (fseek(f, (long)a[0], SEEK_SET) || fread(b.data(), 1, b.size(), f) != b.size()) break;
                out->swap(b);
                *time = v[2];
                found = true;
            }
        }
    }
    fclose(f);
    return found;
}

bool GameFile(const std::wstring& game, const std::string& name, const wchar_t* looseDir, Bytes* out, uint32_t* time) {
    const std::wstring wide(name.begin(), name.end());
    if (ReadAll(game + looseDir + wide, out)) { *time = UINT32_MAX; return true; }
    *time = 0;
    bool found = false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((game + L"Data\\*.vdf").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    do found |= FromArchive(game + L"Data\\" + fd.cFileName, name.c_str(), time, out);
    while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

uint32_t From565(uint32_t c) {
    const uint32_t r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}
uint32_t Mix(uint32_t a, uint32_t b) {   // two thirds a, one third b
    uint32_t r = 0;
    for (int s = 0; s < 24; s += 8) r |= (((a >> s & 255) * 2 + (b >> s & 255)) / 3) << s;
    return r;
}
// ZTEX: 36 byte header, mip levels from the smallest to the largest. Only the format of the menu's pictures: DXT3 (12).
bool DecodeTex(const Bytes& b, MenuPicture* out) {
    uint32_t h[9];
    if (b.size() < sizeof(h)) return false;
    memcpy(h, b.data(), sizeof(h));
    const uint32_t w = h[3], ht = h[4];
    if (memcmp(b.data(), "ZTEX", 4) || h[2] != 12 || !w || !ht || w > 4096 || ht > 4096 || w % 4 || ht % 4) return false;
    const size_t size = (size_t)w * ht;              // of the largest level: one byte per pixel
    if (b.size() < sizeof(h) + size) return false;
    const uint8_t* p = b.data() + b.size() - size;
    out->w = w; out->h = ht;
    out->argb.resize(size);
    for (uint32_t by = 0; by < ht; by += 4)
        for (uint32_t bx = 0; bx < w; bx += 4, p += 16) {
            const uint32_t c0 = p[8] | p[9] << 8, c1 = p[10] | p[11] << 8;
            const uint32_t a = From565(c0), d = From565(c1);
            const uint32_t c[4] = {a, d, Mix(a, d), Mix(d, a)};
            for (uint32_t i = 0; i < 16; ++i) {
                const uint32_t alpha = (p[i / 2] >> (i % 2 * 4) & 15) * 17;
                out->argb[(size_t)(by + i / 4) * w + bx + i % 4] = alpha << 24 | c[p[12 + i / 4] >> (i % 4 * 2) & 3];
            }
        }
    return true;
}
}  // namespace

bool LoadMenuPicture(const wchar_t* gameDir, const char* name, MenuPicture* out) {
    Bytes b;
    uint32_t time;
    return GameFile(gameDir, std::string(name) + "-C.TEX", L"_work\\Data\\Textures\\_compiled\\", &b, &time) && DecodeTex(b, out);
}

bool LoadMenuFont(const wchar_t* gameDir, const char* name, MenuFont* out) {
    Bytes b;
    uint32_t time;
    if (!GameFile(gameDir, std::string(name) + ".FNT", L"_work\\Data\\Textures\\Fonts\\_compiled\\", &b, &time) &&
        !GameFile(gameDir, std::string(name) + ".FNT", L"_work\\Data\\Textures\\_compiled\\", &b, &time)) return false;
    // "1", the picture's name, height, 256, a width for each character, its top left and bottom right in the picture
    size_t at = 0;
    std::string line[2];
    for (std::string& l : line) {
        while (at < b.size() && b[at] != '\n') l += (char)b[at++];
        ++at;
    }
    constexpr size_t kRest = 8 + 256 + 2 * 2048;
    if (line[0] != "1" || at + kRest > b.size()) return false;
    int32_t head[2];
    memcpy(head, &b[at], 8);
    if (head[0] < 4 || head[0] > 200 || head[1] != 256) return false;
    out->height = head[0];
    memcpy(out->width, &b[at + 8], 256);
    memcpy(out->uv0, &b[at + 264], 2048);
    memcpy(out->uv1, &b[at + 264 + 2048], 2048);
    const size_t dot = line[1].rfind('.');
    return LoadMenuPicture(gameDir, line[1].substr(0, dot).c_str(), &out->pic);
}
