// Phase 3: the scene the rays see - the level, the objects and the characters of the frame as DXR 1.1 acceleration
// structures, and the tables a hit finds its triangle and texture with (rt_common.hlsli). Grass, water, glass and
// effects are not in it; trees stand still. World renderer internals: world.cpp gathers, this file builds.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
enum RtMask : uint32_t { RT_LEVEL = 1, RT_OBJECT = 2, RT_CHARACTER = 4 };

struct RtPart { uint32_t firstIndex, indexCount, tex; bool cutout, known, house = false; };   // house: built, not nature; tex: descriptor slot; known: the texture has arrived
struct RtMesh {                       // vertices with the position at byte 0 and the uv at byte 24; 32-bit indices
    ID3D12Resource *vb, *ib;          // may be one buffer
    uint64_t vbByte, ibByte;
    uint32_t stride, vtxCount;
    std::vector<RtPart> parts;
};
struct RtDeform {                     // a mesh the graphics card moves into model space: a skin, or a head at its node
    D3D12_GPU_VIRTUAL_ADDRESS vb;
    ID3D12Resource* ib;
    uint64_t ibByte;
    uint32_t vtxCount, skinned;       // skinned: SkinVertex, else MeshVertex at `node`
    uint32_t firstNode, nodeCount, node, firstMorph, morphCount;
    float fatness;
    std::vector<RtPart> parts;
};

void RtRefuse(const char* why);       // something they need could not be made: no rays until the next start
bool RtAvailable();                   // the card and the driver can trace rays from a compute shader
// heap: shader-visible, its first texSlots descriptors are world.cpp's, the kRtSlots after them this file's.
constexpr uint32_t kRtSlots = 8192;
bool RtSetup(ID3D12DescriptorHeap* heap, uint32_t texSlots);
void RtReset();                       // shutdown; the graphics card is idle
void RtNewLevel();                    // forgets everything; the graphics card is idle
void RtForgetMesh(uint32_t id, ID3D12Resource* buf);   // about to be replaced by another
void RtTexturesChanged();             // some texture is new, or has holes now: meshes are asked for again
// One frame: Begin, then the level, objects and characters, then Build. Until Build has succeeded RtTlas() is 0.
bool RtBegin(ID3D12GraphicsCommandList* cl, uint32_t frameSlot, const FramePacket& p);
bool RtWantsLevel();
void RtLevel(const RtMesh& m);
bool RtWantsMesh(uint32_t id);        // RtObjectMesh first
void RtObjectMesh(uint32_t id, const RtMesh& m);
void RtObject(uint32_t id, const float world[16], uint32_t mask, const uint32_t (*remap)[2] = nullptr, uint32_t remaps = 0);   // remap: slot -> slot
// nodes, morphs: buffers of 48 and 12 byte entries the parts index
void RtCharacter(const float world[16], const std::vector<RtDeform>& parts, D3D12_GPU_VIRTUAL_ADDRESS nodes, D3D12_GPU_VIRTUAL_ADDRESS morphs);
bool RtBuild();
void RtNone();                        // this frame has no rays
D3D12_GPU_VIRTUAL_ADDRESS RtTlas();
D3D12_GPU_VIRTUAL_ADDRESS RtGeometryTable();
ID3D12RootSignature* RtRoot();        // 0 b0; 1 t0 scene; 2 t1 table; 3 textures and buffers; 4 u0; 5 a pass's own 16 textures and 8 targets; 6 t2
ID3D12DescriptorHeap* RtHeap();
const float* RtCamera();              // position, alpha reference at [7], dirX at [4], dirY at [8], dir0 at [12]
constexpr uint32_t kRtPasses = 16;    // tables of 24: t0..t15 in space 3, u0..u7 in space 1
D3D12_CPU_DESCRIPTOR_HANDLE RtPassSrv(uint32_t pass, uint32_t i);
D3D12_CPU_DESCRIPTOR_HANDLE RtPassUav(uint32_t pass, uint32_t i);
D3D12_GPU_DESCRIPTOR_HANDLE RtPassTable(uint32_t pass);
constexpr uint32_t kRtDrawParams = 6; // what rt_draw.hlsli reads, as the last parameters of a drawing root signature; and its sampler
void RtDrawParams(D3D12_ROOT_PARAMETER* p);
D3D12_STATIC_SAMPLER_DESC RtDrawSampler();

void WantRays(bool on);               // tests: without the ray-traced light (world.cpp)
struct RtHit { float t; uint32_t mask, geometry, prim; };   // t: view-space z, negative: nothing hit
bool ReadBackRays(uint32_t n, RtHit* out);   // tests: through the pixel centres of n x n pixels, for the frame drawn last
}  // namespace g2r
