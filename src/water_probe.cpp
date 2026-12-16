#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "water_probe.h"
#include "common.h"
#include "world_dump.h"

namespace {
// zCMaterial (reference header, values only): matGroup +0x40, flags +0x70, alpha func +0x74, wave mode/speed/max
// amplitude/grid +0x7C..+0x88, texAniMapDelta +0x94 (zVEC2); texture +0x34; zCObject name +0x10.
constexpr size_t Mat_Texture = 0x34, Mat_Group = 0x40, Mat_Flags = 0x70, Mat_AlphaFunc = 0x74, Mat_WaveMode = 0x7C,
                 Mat_WaveSpeed = 0x80, Mat_WaveAmp = 0x84, Mat_WaveGrid = 0x88, Mat_AniDelta = 0x94, Obj_Name = 0x10;
template <class T> T At(const void* b, size_t o) { T v; memcpy(&v, (const uint8_t*)b + o, sizeof(T)); return v; }
bool g_on = false;
}  // namespace

bool ReadMaterialWaterInfo(const void* mat, MaterialWaterInfo* out) {
    if (!mat || !out) return false;
    memset(out, 0, sizeof(*out));
    uintptr_t tex = 0;
    __try {
        out->matGroup = At<uint32_t>(mat, Mat_Group);
        out->flags = At<uint32_t>(mat, Mat_Flags);
        out->alphaFunc = At<uint32_t>(mat, Mat_AlphaFunc);
        out->waveMode = At<uint32_t>(mat, Mat_WaveMode);
        out->waveSpeed = At<float>(mat, Mat_WaveSpeed);
        out->waveMaxAmp = At<float>(mat, Mat_WaveAmp);
        out->waveGrid = At<float>(mat, Mat_WaveGrid);
        out->flow[0] = At<float>(mat, Mat_AniDelta);
        out->flow[1] = At<float>(mat, Mat_AniDelta + 4);
        tex = At<uintptr_t>(mat, Mat_Texture);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (tex) ReadZString((const uint8_t*)tex + Obj_Name, out->texName, sizeof(out->texName));
    return true;
}

void WaterProbeEnable(bool on) { g_on = on; }
bool WaterProbeEnabled() { return g_on; }

void WaterProbeNoteMaterial(const void* mat, uint32_t polys, const float bmin[3], const float bmax[3]) {
    if (!g_on) return;
    MaterialWaterInfo w;
    char name[48] = {};
    if (!ReadMaterialWaterInfo(mat, &w)) { Log("waterprobe: material %p unreadable", mat); return; }
    ReadZString((const uint8_t*)mat + Obj_Name, name, sizeof(name));
    Log("waterprobe: mat %p '%s' tex '%s' group %u alpha %u flags %08X wave %u speed %.3f amp %.1f grid %.1f flow %.5f %.5f "
        "polys %u bounds (%.0f %.0f %.0f)-(%.0f %.0f %.0f)", mat, name, w.texName, w.matGroup, w.alphaFunc, w.flags,
        w.waveMode, w.waveSpeed, w.waveMaxAmp, w.waveGrid, w.flow[0], w.flow[1], polys, bmin[0], bmin[1], bmin[2], bmax[0],
        bmax[1], bmax[2]);
}
