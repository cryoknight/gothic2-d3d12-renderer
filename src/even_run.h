// The hero's run is uneven: one leg slows him to 253 cm/s, the other throws him on at 440 (HUMANS-S_RUNL, 20 frames), so he goes to and fro
// by 14 cm against an even run, and the camera with him (user: "fix the hero's run so he doesn't surge, making each leg
// push the same"). The way is evened out in the loaded animation, at the same speed, and the legs are bent anew so that the
// feet stand exactly where they stood: without that they slide. The game's files are not touched.
#pragma once
#include <stdint.h>

struct AniSample { uint16_t rot[3], pos[3]; };   // zTMdl_AniSample
struct RunLoop {
    AniSample* samples;          // frames rows of nodes columns
    int frames, nodes;
    float posMin, posScale;
    int chain[2][5];             // columns of root, pelvis, thigh, calf, foot, for each leg
};
// Returns how far he went to and fro (cm); 0: even already, or not such an animation, and left as it is.
float EvenRun(const RunLoop& a);
// Each frame: evens the run that the hero's model plays or is about to play, once.
void EvenRunFrame(const void* heroModel);
