#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "camera_trace.h"
#include "g2_addresses.h"

namespace {
struct Sample { double t; float pos[3], at[3], up[3]; float playerY; bool hasPlayer; uintptr_t vob; };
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
}  // namespace

void CameraTraceReset() { g_next = g_count = 0; }

bool CameraTraceSample(const void* camera, const void* player, double seconds) {
    if (!camera) return false;
    Sample s = {};
    if (!ReadCamera(camera, &s)) return false;
    s.t = seconds;
    s.hasPlayer = ReadPlayerY(player, &s.playerY);
    g_ring[g_next] = s;
    g_next = (g_next + 1) % kCameraTraceSamples;
    if (g_count < kCameraTraceSamples) ++g_count;
    return true;
}

std::string CameraTraceCsv() {
    std::string out = "t,camX,camY,camZ,atX,atY,atZ,upX,upY,upZ,playerY,camVob\n";
    char line[256];
    for (int i = 0; i < g_count; ++i) {
        const Sample& s = g_ring[(g_next - g_count + i + kCameraTraceSamples) % kCameraTraceSamples];
        int n = sprintf_s(line, "%.5f,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,", s.t, s.pos[0], s.pos[1], s.pos[2],
                          s.at[0], s.at[1], s.at[2], s.up[0], s.up[1], s.up[2]);
        if (s.hasPlayer) n += sprintf_s(line + n, sizeof(line) - n, "%.2f", s.playerY);
        sprintf_s(line + n, sizeof(line) - n, ",%08X\n", (unsigned)s.vob);
        out += line;
    }
    return out;
}

bool CameraTraceWrite(const wchar_t* path) {
    FILE* f = nullptr;
    if (!path || _wfopen_s(&f, path, L"wb") || !f) return false;
    const std::string csv = CameraTraceCsv();
    const bool ok = fwrite(csv.data(), 1, csv.size(), f) == csv.size();
    fclose(f);
    return ok;
}
