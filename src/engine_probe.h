// Read-only engine probe ([Debug] EngineProbe=1): proves full-scene access by logging the whole world's
// vobs, lights, camera, sky and animated models every [Debug] ProbeEveryFrames frames. Never calls engine code.
#pragma once
#include <stdint.h>
#include <stddef.h>

struct ProbeStats {
    uint32_t frames, worldLoads, worldDisposes, vobAdds, vobRemoves, advanceAnisCalls;
};
struct ProbeLight {
    float pos[3];
    uint8_t r, g, b;
    float range;
    uint32_t info;   // raw dword at Light_Info (session 1: bit 0x20 is set on every light, so not an enable flag)
};

void EngineProbeInstall(bool probe = true);   // false: only the hooks that follow vobs, no sampling
const ProbeStats& GetProbeStats();

// Entry points used by the detours (and by tests with simulated engine objects).
// Vobs are tracked per world: the game renders and disposes small extra worlds (inventory/item views).
void ProbeOnFrame(void* world);      // zCWorld::Render; samples every ProbeEveryFrames frames
void ProbeOnVobAdded(void* world, void* vob);
void ProbeOnVobRemoved(void* world, void* vob);
void ProbeOnDispose(void* world);    // forget this world and its vobs
void ProbeSampleNow();               // log one sample block immediately (samples ProbeSampledWorld())
size_t VobCount(void* world);
void* ProbeSampledWorld();           // the world with the most vobs (the loaded level); nullptr if none
uint32_t ProbeMemQueries();
void ProbeSetMainThread(unsigned long tid);   // only this thread may change the vob sets
uint32_t ProbeForeignThreadCalls();          // bookkeeping calls ignored because they came from another thread          // VirtualQuery calls made so far (sampling cost)
bool ProbeItemDisabled(const char* item);
int ProbeItemFaults(const char* item);
bool ProbeReadable(const void* p, size_t n);      // committed, readable, not a guard page
// Reads pose from a zCCamera (menus/cutscenes: no connected vob -> false, not a fault).
bool ProbeCameraFrom(void* cam, float pos[3], float fwd[3], float fov[2], float clip[2]);   // items: vobs, camera, sky, player

// Decoding helpers (read-only, fault-safe).
uintptr_t ProbeClassDefOf(const void* obj);  // parses vtable[0] = "mov eax, imm32; ret"; 0 if not that shape
bool ProbeDecodeLight(const void* vob, ProbeLight* out);  // false unless obj is a zCVobLight
