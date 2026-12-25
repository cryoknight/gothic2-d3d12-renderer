// Phase 1C Task 1: static-mesh visuals (zCProgMeshProto, ".3DS"). Reads a mesh fault-safely, marks the stream draws
// a visual's render issues (a stack: visuals may render nested visuals), and with [Debug] VobProbe=1 hooks the
// render virtual, dumps meshes to system\gothic_d3d12_vobmesh.bin and logs what the session needs to confirm.
#pragma once
#include <stdint.h>
#include <stddef.h>

// zCProgMeshProto (offsets from the reference table) and zCSubMesh (ZenGin MRM layout; confirmed by the Task 1 dump).
namespace pm {
constexpr size_t Proto_Positions = 0x34, Proto_NumPositions = 0x38;   // zCArrayAdapt<zVEC3> {ptr, count}
constexpr size_t Proto_Normals = 0x3C, Proto_NumNormals = 0x40;
constexpr size_t Proto_Submeshes = 0xA4, Proto_NumSubmeshes = 0xA8;   // zCSubMesh* array, count
constexpr size_t Sub_Size = 0x58;
constexpr size_t Sub_Material = 0x00, Sub_Tris = 0x04, Sub_NumTris = 0x08, Sub_Wedges = 0x0C, Sub_NumWedges = 0x10;
constexpr size_t Tri_Size = 6;          // 3 x uint16 wedge ids
constexpr size_t Wedge_Size = 24;       // normal float3, uv float2, uint16 position index (+2 pad)
constexpr size_t Wedge_Normal = 0, Wedge_Uv = 12, Wedge_Pos = 20;
constexpr uint32_t kMaxSub = 32;
}  // namespace pm

struct ProgMeshView {
    uint32_t numPos;
    const float* pos;      // numPos x float3
    const float* nrm;      // numPos x float3 (may be null)
    uint32_t numSub;
    struct Sub {
        uintptr_t material;
        uint32_t numTri;
        const uint16_t* tri;      // numTri x 3 wedge ids
        uint32_t numWedge;
        const uint8_t* wedge;     // numWedge x pm::Wedge_Size
    } sub[pm::kMaxSub];
};
// False for an unreadable mesh, counts out of range, or any index out of range (wedge id >= numWedge, position
// index >= numPos). The pointers point into the engine's memory: read them right away.
bool ReadProgMesh(const void* visual, ProgMeshView* out);

// The visual whose render is running (innermost); vob may be null when not known.
void VisualMarkerPush(const void* vob, const void* visual);
void VisualMarkerPop();
const void* CurrentStaticVisual();
const void* CurrentStaticVob();
void VisualMarkerReset();

// MSVC RTTI type name of a vtable (".?AV<class>@@"), read from the complete object locator at vtable[-1]. Static
// data in the exe: valid from load, unlike the engine's zCClassDef names (built by the exe's startup code). Fault-safe.
bool VtableRttiName(const void* vtable, char* buf, size_t cap);

// Hooks zCProgMeshProto::Render (the visual marker) - with [World] Source=engine or [Debug] VobProbe=1;
// diagnostics (VobProbe): draw counts, the mesh dump, #vob rows. Called once at init.
void VobProbeInstall(bool diagnostics);
// d3d7 draw notification: counts draws inside the marker per (fvf, blend) and logs every 3600 frames.
// Phase 1D: hooks the render slot of this visual's own vtable too (zCMeshSoftSkin shares zCProgMeshProto's Render but
// has its own vtable), so its draws are marked with it. Only when the slot holds the same original Render; once per vtable.
void VobProbeHookRenderOf(const void* visual);
// The same for zCMorphMesh (bows, crossbows), whose Render does not go through its mesh's: marked with the morph mesh, for item
// pictures and what the game draws after the world; in the world model_probe.cpp has them. Not while it moves. Any one of them gives the vtable.
void VobProbeHookMorphRender(const void* morphMesh);
bool MorphIsStill(const void* morphMesh);
void VobProbeNoteDraw(uint32_t fvf, bool blend);
void VobProbeOnFrame();
// Writes system\gothic_d3d12_vobmesh.bin from the visuals rendered so far (once; also after 300 distinct visuals).
void VobProbeDumpMeshes();
