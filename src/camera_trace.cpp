#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "camera_trace.h"
#include "g2_addresses.h"
#include "input_trace.h"
#include "world_dump.h"

namespace {
struct Sample {
    double t; float pos[3], at[3], up[3]; float playerY; bool hasPlayer; uintptr_t vob;
    float heroX, heroZ, heroAtX, heroAtZ; bool hasHero;   // the hero's trafo (position, forward axis)
    InputFrame in; bool hasInput;
    char ani[24]; float aniFrame;                         // what he plays: the first of his animations
};
Sample g_ring[kCameraTraceSamples];
int g_next = 0, g_count = 0;

// zMAT4 row-major, column vectors: column 3 = position, column 2 = at (forward), column 1 = up.
bool ReadCamera(const void* camera, Sample* s) {
    __try {
        const uint8_t* vob = *(const uint8_t* const*)((const uint8_t*)camera + g2::Cam_ConnectedVob);
        if (!vob) return false;
        float t[16];
        memcpy(t, vob + g2::Vob_TrafoObjToWorld, sizeof(t));
        for (int k = 0; k < 3; ++k) { s->pos[k] = t[k * 4 + 3]; s->at[k] = t[k * 4 + 2]; s->up[k] = t[k * 4 + 1]; }
        s->vob = (uintptr_t)vob;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadPlayerY(const void* player, float* y) {
    if (!player) return false;
    __try { *y = *(const float*)((const uint8_t*)player + g2::Vob_WorldPosY); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadHero(const void* player, Sample* s) {
    if (!player) return false;
    __try {
        float t[16];
        memcpy(t, (const uint8_t*)player + g2::Vob_TrafoObjToWorld, sizeof(t));
        s->heroX = t[3]; s->heroZ = t[11]; s->heroAtX = t[2]; s->heroAtZ = t[10];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void ReadAni(const void* player, Sample* s) {
    if (!player) return;
    __try {
        const uint8_t* m = *(const uint8_t* const*)((const uint8_t*)player + g2::Vob_Visual);
        if (!m || *(const int*)(m + g2::Model_NumActiveAnis) < 1) return;
        const uint8_t* active = *(const uint8_t* const*)(m + g2::Model_AniChannels);
        if (!active || !ReadZString(*(const uint8_t* const*)active + g2::Ani_Name, s->ani, sizeof(s->ani))) return;
        s->aniFrame = *(const float*)(active + g2::AniActive_Frame);
    } __except (EXCEPTION_EXECUTE_HANDLER) { s->ani[0] = 0; }
}
}  // namespace

void CameraTraceReset() { g_next = g_count = 0; }

bool CameraTraceSample(const void* camera, const void* player, double seconds, const InputFrame* input) {
    if (!camera) return false;
    Sample s = {};
    if (!ReadCamera(camera, &s)) return false;
    s.t = seconds;
    s.hasPlayer = ReadPlayerY(player, &s.playerY);
    s.hasHero = ReadHero(player, &s);
    ReadAni(player, &s);
    if (input) { s.in = *input; s.hasInput = true; }
    g_ring[g_next] = s;
    g_next = (g_next + 1) % kCameraTraceSamples;
    if (g_count < kCameraTraceSamples) ++g_count;
    return true;
}

std::string CameraTraceCsv() {
    std::string out = "t,camX,camY,camZ,atX,atY,atZ,upX,upY,upZ,playerY,camVob,playerX,playerZ,heroAtX,heroAtZ,keys,mdx,mdy,mbtn,ani,aniFrame\n";
    char line[384];
    for (int i = 0; i < g_count; ++i) {
        const Sample& s = g_ring[(g_next - g_count + i + kCameraTraceSamples) % kCameraTraceSamples];
        int n = sprintf_s(line, "%.5f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,", s.t, s.pos[0], s.pos[1], s.pos[2],
                          s.at[0], s.at[1], s.at[2], s.up[0], s.up[1], s.up[2]);
        if (s.hasPlayer) n += sprintf_s(line + n, sizeof(line) - n, "%.2f", s.playerY);
        n += sprintf_s(line + n, sizeof(line) - n, ",%08X,", (unsigned)s.vob);
        if (s.hasHero) n += sprintf_s(line + n, sizeof(line) - n, "%.2f,%.2f,%.4f,%.4f,", s.heroX, s.heroZ, s.heroAtX, s.heroAtZ);
        else n += sprintf_s(line + n, sizeof(line) - n, ",,,,");
        if (s.hasInput) {
            for (int k = 0; k < s.in.nHeld; ++k) n += sprintf_s(line + n, sizeof(line) - n, k ? " %02X" : "%02X", s.in.held[k]);
            n += sprintf_s(line + n, sizeof(line) - n, ",%d,%d,%u", s.in.dx, s.in.dy, (unsigned)s.in.buttons);
        } else n += sprintf_s(line + n, sizeof(line) - n, ",,,");
        if (s.ani[0]) n += sprintf_s(line + n, sizeof(line) - n, ",%s,%.3f", s.ani, s.aniFrame);
        else n += sprintf_s(line + n, sizeof(line) - n, ",,");
        sprintf_s(line + n, sizeof(line) - n, "\n");
        out += line;
    }
    return out;
}

namespace {
bool CopyChunk(uint8_t* dst, const uint8_t* src, unsigned n) {
    __try { memcpy(dst, src, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}  // namespace
bool HeroDumpWrite(const void* hero, const wchar_t* path) {
    if (!hero || !path) return false;
    static uint8_t buf[kHeroDumpBytes];
    const unsigned chunk = 16;   // an unreadable page past the object only zeroes its own chunks
    for (unsigned i = 0; i < kHeroDumpBytes; i += chunk)
        if (!CopyChunk(buf + i, (const uint8_t*)hero + i, chunk)) memset(buf + i, 0, chunk);
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"wb") || !f) return false;
    const bool ok = fwrite(buf, 1, sizeof(buf), f) == sizeof(buf);
    fclose(f);
    return ok;
}

bool HeroDumpWriteCurrent(const wchar_t* path) {
    const void* hero = nullptr;
    __try { hero = *(const void* const*)g2::Var_Player; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return HeroDumpWrite(hero, path);
}

bool CameraTraceWrite(const wchar_t* path) {
    FILE* f = nullptr;
    if (!path || _wfopen_s(&f, path, L"wb") || !f) return false;
    const std::string csv = CameraTraceCsv();
    const bool ok = fwrite(csv.data(), 1, csv.size(), f) == csv.size();
    fclose(f);
    return ok;
}
