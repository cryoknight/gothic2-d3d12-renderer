// World mesh reading and dump (Phase 1B Task 1): reads zCBspTree polygons fault-safely and writes
// <ModuleDir>\gothic_d3d12_world.bin for tools/world_dump.py.
#pragma once
#include <stdint.h>
#include <stddef.h>

constexpr int kMaxPolyVerts = 16;
struct WorldPoly {
    uint8_t n;
    float pos[kMaxPolyVerts][3];
    float nrm[kMaxPolyVerts][3];
    float uv[kMaxPolyVerts][2];
    uint32_t lightStat[kMaxPolyVerts];   // zCOLOR as stored (bytes B,G,R,A)
    uintptr_t feature[kMaxPolyVerts];    // zCVertFeature* (diagnostics)
    uintptr_t material;
    uintptr_t lightmap;                  // zCLightMap*, 0 if none
    float lmOrigin[3], lmUp[3], lmRight[3];
    uintptr_t lmTexture;
};
// False (and *out unspecified) for an unreadable polygon or n outside 1..kMaxPolyVerts.
bool ReadWorldPoly(const void* poly, WorldPoly* out);
// Reads a zSTRING's characters (fault-safe, at most cap-1 chars). False if unreadable.
bool ReadZString(const void* zstring, char* buf, size_t cap);
void ReadObjectName(const void* object, char (&out)[64]);   // zCObject::objectName in upper case, without extension; empty if unreadable

// Writes the dump of bspTree (zCBspTree*). Returns the number of polygons written (0 on failure).
uint32_t DumpWorld(const void* bspTree, const wchar_t* path);
