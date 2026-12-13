// Session 1C-8: the game's frame time grew steadily over half an hour (144 -> 50 fps). Per-stage CPU time of our
// per-frame work, logged every 3600 frames, shows which stage grows.
#pragma once
#include <windows.h>
#include <string>

enum ProfileStage { kProfPresent, kProfTexFeed, kProfVobEnd, kProfMeshFeed, kProfDrawOrigin, kProfVobProbe,
                    kProfWorldDraw, kProfWorldEnd, kProfVobNote, kProfStages };

// "profile: <frames> frames, frame avg X ms | present a | texfeed b | ..." (averages per frame) + extra
std::string ProfileLine(const double* sumsMs, int frames, double frameSumMs, const char* extra);
void ProfileAdd(int stage, double ms);
// at every presented frame; logs and resets every 3600 frames, appending extra (container sizes)
void ProfileFrame(const char* extra);
double ProfileNowMs();

struct ProfileScope {
    int stage; double t0;
    explicit ProfileScope(int s) : stage(s), t0(ProfileNowMs()) {}
    ~ProfileScope() { ProfileAdd(stage, ProfileNowMs() - t0); }
};
