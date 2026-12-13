#include "frame_profile.h"
#include "common.h"
#include <stdio.h>

namespace {
const char* const kNames[kProfStages] = {"present", "texfeed", "vobend", "meshfeed", "draworigin", "vobprobe",
                                         "worlddraw", "worldend", "vobnote"};
double g_sum[kProfStages];
int g_frames;
double g_last, g_frameSum;
}  // namespace

std::string ProfileLine(const double* sumsMs, int frames, double frameSumMs, const char* extra) {
    if (frames <= 0) return std::string();
    char buf[512];
    int n = sprintf_s(buf, "profile: %d frames, frame avg %.2f ms", frames, frameSumMs / frames);
    for (int i = 0; i < kProfStages && n < (int)sizeof(buf) - 32; ++i)
        n += sprintf_s(buf + n, sizeof(buf) - n, " | %s %.3f", kNames[i], sumsMs[i] / frames);
    std::string l(buf);
    if (extra && *extra) { l += " | "; l += extra; }
    return l;
}

double ProfileNowMs() {
    static LARGE_INTEGER f = {};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

void ProfileAdd(int stage, double ms) { if (stage >= 0 && stage < kProfStages) g_sum[stage] += ms; }

void ProfileFrame(const char* extra) {
    const double now = ProfileNowMs();
    if (g_last > 0) g_frameSum += now - g_last;
    g_last = now;
    if (++g_frames < 3600) return;
    Log("%s", ProfileLine(g_sum, g_frames, g_frameSum, extra).c_str());
    for (double& s : g_sum) s = 0;
    g_frames = 0; g_frameSum = 0;
}
