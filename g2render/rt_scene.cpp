#include "rt_scene.h"
#include "device.h"
#include "log.h"
#include <wrl/client.h>
#include <string.h>
#include <array>
#include <memory>
#include <unordered_map>
#include "rt_debug_cs.h"
#include "rt_skin_cs.h"

using Microsoft::WRL::ComPtr;
#define LOG_RT_ONCE(...) do { static bool said = false; if (!said) { said = true; RLog(__VA_ARGS__); } } while (0)

namespace g2r {
namespace {
constexpr uint32_t kSlots = 3;                      // frames on their way (world.cpp kFrames)
constexpr uint32_t kMaxInstances = 12288, kMaxGeometry = 65536, kMaxMoved = 600000;   // moved: character vertices a frame
constexpr uint64_t kScratch = 32ull << 20, kBlock = 16ull << 20, kCharacters = 64ull << 20;
constexpr uint32_t kWait = 60;                      // frames an object waits for its textures
constexpr uint32_t kPassSlots = 24, kPassAt = kRtSlots - kRtPasses * kPassSlots;
constexpr uint32_t kFirstMeshSlot = 1;              // 0: the moved character vertices

struct GeoGpu { uint32_t vb, ib, vbByte, ibByte, tex, stride, flags, pad; };
struct Blas {
    RtMesh mesh;
    D3D12_GPU_VIRTUAL_ADDRESS va = 0;
    std::vector<bool> opaque;                       // as built
    uint32_t vbSlot = 0, ibSlot = 0, age = 0, table = 0;
    uint64_t tableFrame = 0, version = 0;
};
struct Pending { uint32_t id, mask; float world[16]; std::vector<std::array<uint32_t, 2>> remap; };

int g_can = -1;
bool g_setup = false, g_failed = false;
ComPtr<ID3D12Device5> g_dev5;
ID3D12DescriptorHeap* g_heap = nullptr;
uint32_t g_base = 0, g_inc = 0;
ComPtr<ID3D12RootSignature> g_root, g_skinRoot;
ComPtr<ID3D12PipelineState> g_debugPso, g_skinPso;
ComPtr<ID3D12Resource> g_scratch, g_moved, g_charAs, g_tlas, g_instances, g_table, g_sizeGpu, g_sizeRead;
D3D12_RAYTRACING_INSTANCE_DESC* g_instCpu = nullptr;
GeoGpu* g_tableCpu = nullptr;
std::vector<std::pair<uint64_t, ComPtr<ID3D12Resource>>> g_retired;   // frame, what it may still use
std::vector<ComPtr<ID3D12Resource>> g_blocks;       // the objects' structures
uint64_t g_blockUsed = kBlock;
std::unordered_map<ID3D12Resource*, uint32_t> g_slotOf;
std::vector<uint32_t> g_freeSlots;
uint32_t g_nextSlot = kFirstMeshSlot;

Blas g_level;
bool g_haveLevel = false;
ComPtr<ID3D12Resource> g_levelAs;
uint64_t g_levelBuilt = 0, g_sizeFrame = 0;         // frame of its last build; of the size to read (0: none)
std::unordered_map<uint32_t, Blas> g_objects;

// this frame
ComPtr<ID3D12GraphicsCommandList4> g_cl;
uint32_t g_slot = 0, g_geoCount = 0, g_instCount = 0, g_movedCount = 0;
uint64_t g_frame = 0, g_version = 1, g_scratchUsed = 0, g_charUsed = 0;
bool g_movedWritable = false;
std::vector<Pending> g_pending;
struct Character { float world[16]; std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geo; uint32_t table; };
std::vector<Character> g_characters;
D3D12_GPU_VIRTUAL_ADDRESS g_ready = 0;
float g_camera[16] = {};                            // the debug pass's constants

ComPtr<ID3D12Resource> Make(D3D12_HEAP_TYPE type, uint64_t size, D3D12_RESOURCE_STATES state, bool uav) {
    const D3D12_HEAP_PROPERTIES hp = {type};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                   uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
    ComPtr<ID3D12Resource> r;
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r))))
        RLog("rays: no memory (%llu MB)", (unsigned long long)(size >> 20));
    return r;
}
ComPtr<ID3D12Resource> MakeAs(uint64_t size) { return Make(D3D12_HEAP_TYPE_DEFAULT, size, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, true); }
void Retire(ComPtr<ID3D12Resource>& r) { if (r) g_retired.emplace_back(g_frame, std::move(r)); r.Reset(); }
void UavBarrier() {
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    g_cl->ResourceBarrier(1, &b);
}
void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER t = {};
    t.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    g_cl->ResourceBarrier(1, &t);
}
uint64_t Up(uint64_t n) { return (n + 255) & ~255ull; }

uint32_t SlotOfBuffer(ID3D12Resource* r) {          // its raw view, relative to this file's part of the heap; UINT32_MAX: full
    auto it = g_slotOf.find(r);
    if (it != g_slotOf.end()) return it->second;
    uint32_t s;
    if (!g_freeSlots.empty()) { s = g_freeSlots.back(); g_freeSlots.pop_back(); }
    else if (g_nextSlot < kPassAt) s = g_nextSlot++;
    else return UINT32_MAX;
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {DXGI_FORMAT_R32_TYPELESS, D3D12_SRV_DIMENSION_BUFFER, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    v.Buffer = {0, (UINT)(r->GetDesc().Width / 4), 0, D3D12_BUFFER_SRV_FLAG_RAW};
    auto h = g_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)(g_base + s) * g_inc;
    Device()->CreateShaderResourceView(r, &v, h);
    return g_slotOf[r] = s;
}
bool Opaque(const RtPart& p) { return p.known && !p.cutout; }   // unknown: the shader looks at the table each time

D3D12_RAYTRACING_GEOMETRY_DESC Triangles(D3D12_GPU_VIRTUAL_ADDRESS vb, uint32_t stride, uint32_t count, D3D12_GPU_VIRTUAL_ADDRESS ib, const RtPart& p) {
    D3D12_RAYTRACING_GEOMETRY_DESC g = {D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, Opaque(p) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE};
    g.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
    g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    g.Triangles.IndexCount = p.indexCount;
    g.Triangles.VertexCount = count;
    g.Triangles.IndexBuffer = ib + p.firstIndex * 4ull;
    g.Triangles.VertexBuffer = {vb, stride};
    return g;
}
std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> TrianglesOf(const RtMesh& m) {
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> v;
    for (const RtPart& p : m.parts) v.push_back(Triangles(m.vb->GetGPUVirtualAddress() + m.vbByte, m.stride, m.vtxCount, m.ib->GetGPUVirtualAddress() + m.ibByte, p));
    return v;
}
D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS Inputs(const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC>& g, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS f) {
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in = {D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, f, (UINT)g.size(), D3D12_ELEMENTS_LAYOUT_ARRAY};
    in.pGeometryDescs = g.data();
    return in;
}
D3D12_GPU_VIRTUAL_ADDRESS ObjectSpace(uint64_t size) {
    if (size > kBlock) {
        auto own = MakeAs(size);
        if (!own) return 0;
        g_blocks.insert(g_blocks.begin(), own);     // the last block stays the one being filled
        return own->GetGPUVirtualAddress();
    }
    if (g_blockUsed + size > kBlock) {
        auto b = MakeAs(kBlock);
        if (!b) return 0;
        g_blocks.push_back(b);
        g_blockUsed = 0;
    }
    const auto va = g_blocks.back()->GetGPUVirtualAddress() + g_blockUsed;
    g_blockUsed += size;
    return va;
}
uint32_t AddToTable(const RtMesh& m, uint32_t vbSlot, uint32_t ibSlot, const std::vector<std::array<uint32_t, 2>>* remap) {
    if (g_geoCount + m.parts.size() > kMaxGeometry) return UINT32_MAX;
    const uint32_t first = g_geoCount;
    GeoGpu* t = g_tableCpu + (size_t)g_slot * kMaxGeometry;
    for (const RtPart& p : m.parts) {
        uint32_t tex = p.tex;
        if (remap) for (auto& r : *remap) if (r[0] == p.tex) { tex = r[1]; break; }
        t[g_geoCount++] = {g_base + vbSlot, g_base + ibSlot, (uint32_t)m.vbByte, (uint32_t)(m.ibByte + p.firstIndex * 4ull), tex, m.stride, (p.cutout ? 1u : 0u) | (p.house ? 2u : 0u), 0};
    }
    return first;
}
void AddInstance(D3D12_GPU_VIRTUAL_ADDRESS blas, const float* world, uint32_t mask, uint32_t table) {
    if (g_instCount >= kMaxInstances) return;
    D3D12_RAYTRACING_INSTANCE_DESC d = {};
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) d.Transform[r][c] = world[c * 4 + r];
    d.InstanceID = table;
    d.InstanceMask = mask;
    d.InstanceContributionToHitGroupIndex = mask;   // told to the shader: no hit groups here
    d.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
    d.AccelerationStructure = blas;
    g_instCpu[g_slot * kMaxInstances + g_instCount++] = d;
}

bool BuildLevel() {
    const auto geo = TrianglesOf(g_level.mesh);
    if (geo.empty()) return true;                   // a level of nothing: no hits
    auto in = Inputs(geo, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    g_dev5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
    auto as = MakeAs(info.ResultDataMaxSizeInBytes), scratch = Make(D3D12_HEAP_TYPE_DEFAULT, info.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_COMMON, true);
    if (!as || !scratch) return false;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b = {as->GetGPUVirtualAddress(), in, 0, scratch->GetGPUVirtualAddress()};
    const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC post = {g_sizeGpu->GetGPUVirtualAddress(), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE};
    g_cl->BuildRaytracingAccelerationStructure(&b, 1, &post);
    Transition(g_sizeGpu.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g_cl->CopyBufferRegion(g_sizeRead.Get(), 0, g_sizeGpu.Get(), 0, 8);
    Transition(g_sizeGpu.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Retire(scratch);
    Retire(g_levelAs);
    g_levelAs = as;
    g_level.va = as->GetGPUVirtualAddress();
    g_level.opaque.clear();
    size_t solid = 0;
    for (const RtPart& p : g_level.mesh.parts) { g_level.opaque.push_back(Opaque(p)); solid += Opaque(p); }
    g_levelBuilt = g_sizeFrame = g_frame;
    RLog("rays: level structure of %zu parts (%zu without holes), %llu MB before packing", geo.size(), solid, (unsigned long long)(info.ResultDataMaxSizeInBytes >> 20));
    return true;
}
void PackLevel() {                                  // the size is known: a tight copy
    uint64_t* p = nullptr, size = 0;
    const D3D12_RANGE r = {0, 8}, none = {0, 0};
    g_sizeFrame = 0;
    if (FAILED(g_sizeRead->Map(0, &r, (void**)&p))) return;
    size = *p;
    g_sizeRead->Unmap(0, &none);
    if (!size || size >= g_levelAs->GetDesc().Width) return;
    auto as = MakeAs(size);
    if (!as) return;
    g_cl->CopyRaytracingAccelerationStructure(as->GetGPUVirtualAddress(), g_level.va, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
    UavBarrier();
    Retire(g_levelAs);
    g_levelAs = as;
    g_level.va = as->GetGPUVirtualAddress();
    RLog("rays: level structure packed to %llu MB", (unsigned long long)(size >> 20));
}
bool LevelStale() {
    if (!g_level.va) return true;
    if (g_frame - g_levelBuilt < kWait) return false;
    bool wrong = false, better = false, all = true;
    for (size_t i = 0; i < g_level.mesh.parts.size(); ++i) {
        const RtPart& p = g_level.mesh.parts[i];
        wrong |= g_level.opaque[i] && !Opaque(p);   // holes the structure does not know of
        better |= !g_level.opaque[i] && Opaque(p);
        all &= p.known;
    }
    return wrong || (better && (all || g_frame - g_levelBuilt > 10 * kWait));
}
bool BuildObject(Blas& b) {
    const auto geo = TrianglesOf(b.mesh);
    auto in = Inputs(geo, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    g_dev5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
    const uint64_t need = Up(info.ScratchDataSizeInBytes);
    if (need > kScratch) { LOG_RT_ONCE("rays: an object too large for them is left out"); return false; }
    if (g_scratchUsed + need > kScratch) return false;   // next frame
    const auto va = ObjectSpace(Up(info.ResultDataMaxSizeInBytes));
    if (!va) return false;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d = {va, in, 0, g_scratch->GetGPUVirtualAddress() + g_scratchUsed};
    g_scratchUsed += need;
    g_cl->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
    b.va = va;
    b.opaque.clear();
    for (const RtPart& p : b.mesh.parts) b.opaque.push_back(Opaque(p));
    return true;
}
bool Fail(const char* what) { RLog("rays: %s - the light stays as it was", what); g_failed = true; g_ready = 0; return false; }
}  // namespace

void RtRefuse(const char* why) { Fail(why); }
bool RtAvailable() {
    if (g_can < 0) {
        if (!Device()) return false;
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 o = {};
        D3D12_FEATURE_DATA_SHADER_MODEL sm = {D3D_SHADER_MODEL_6_5};
        g_can = SUCCEEDED(Device()->QueryInterface(IID_PPV_ARGS(&g_dev5))) &&
                SUCCEEDED(Device()->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o, sizeof(o))) && o.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 &&
                SUCCEEDED(Device()->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) && sm.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
        RLog("rays: this card %s", g_can ? "can trace them" : "cannot trace them (DXR 1.1 is needed)");
    }
    return g_can == 1 && !g_failed;
}

bool RtSetup(ID3D12DescriptorHeap* heap, uint32_t texSlots) {
    if (g_setup) return true;
    if (!RtAvailable()) return false;
    g_heap = heap;
    g_base = texSlots;
    g_inc = Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto root = [](const D3D12_ROOT_SIGNATURE_DESC& d, ComPtr<ID3D12RootSignature>* out) {
        ComPtr<ID3DBlob> b, e;
        return SUCCEEDED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e)) &&
               SUCCEEDED(Device()->CreateRootSignature(0, b->GetBufferPointer(), b->GetBufferSize(), IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
    };
    {
        const D3D12_DESCRIPTOR_RANGE r[2] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 1, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 2, 0}};
        const D3D12_DESCRIPTOR_RANGE own[2] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 16, 0, 3, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 8, 0, 1, 16}};
        D3D12_ROOT_PARAMETER p[7] = {};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[1].ParameterType = p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[2].Descriptor.ShaderRegister = 1;
        p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[3].DescriptorTable = {2, r};
        p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[5].DescriptorTable = {2, own};
        p[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[6].Descriptor.ShaderRegister = 2;
        D3D12_STATIC_SAMPLER_DESC s = {};
        s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        s.MaxLOD = D3D12_FLOAT32_MAX;
        if (!root({7, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_NONE}, &g_root)) return Fail("root signature failed");
    }
    {
        D3D12_ROOT_PARAMETER p[5] = {};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants.Num32BitValues = 9;
        for (UINT i = 0; i < 3; ++i) { p[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[1 + i].Descriptor.ShaderRegister = i; }
        p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        if (!root({5, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE}, &g_skinRoot)) return Fail("skin root signature failed");
    }
    D3D12_COMPUTE_PIPELINE_STATE_DESC c = {g_root.Get(), {g_rtDebugCS, sizeof(g_rtDebugCS)}};
    if (FAILED(Device()->CreateComputePipelineState(&c, IID_PPV_ARGS(&g_debugPso)))) return Fail("ray shader refused");
    c = {g_skinRoot.Get(), {g_rtSkinCS, sizeof(g_rtSkinCS)}};
    if (FAILED(Device()->CreateComputePipelineState(&c, IID_PPV_ARGS(&g_skinPso)))) return Fail("skin shader refused");
    const D3D12_RESOURCE_STATES common = D3D12_RESOURCE_STATE_COMMON, read = D3D12_RESOURCE_STATE_GENERIC_READ;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in = {D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE, kMaxInstances, D3D12_ELEMENTS_LAYOUT_ARRAY};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    g_dev5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
    g_tlas = MakeAs(info.ResultDataMaxSizeInBytes);
    g_charAs = MakeAs(kCharacters);
    g_scratch = Make(D3D12_HEAP_TYPE_DEFAULT, kScratch, common, true);
    g_moved = Make(D3D12_HEAP_TYPE_DEFAULT, kMaxMoved * 32ull, common, true);
    g_instances = Make(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * kMaxInstances * kSlots, read, false);
    g_table = Make(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)sizeof(GeoGpu) * kMaxGeometry * kSlots, read, false);
    g_sizeGpu = Make(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true);
    g_sizeRead = Make(D3D12_HEAP_TYPE_READBACK, 256, D3D12_RESOURCE_STATE_COPY_DEST, false);
    if (!g_tlas || !g_charAs || !g_scratch || !g_moved || !g_instances || !g_table || !g_sizeGpu || !g_sizeRead || info.ScratchDataSizeInBytes > kScratch ||
        FAILED(g_instances->Map(0, nullptr, (void**)&g_instCpu)) || FAILED(g_table->Map(0, nullptr, (void**)&g_tableCpu))) return Fail("buffers failed");
    g_slotOf.clear(); g_freeSlots.clear();
    g_nextSlot = 0;
    SlotOfBuffer(g_moved.Get());                    // slot 0
    g_setup = true;
    return true;
}

void RtNewLevel() {
    if (!g_setup) return;
    g_level = {}; g_haveLevel = false; g_levelAs.Reset(); g_levelBuilt = g_sizeFrame = 0;
    g_objects.clear(); g_blocks.clear(); g_blockUsed = kBlock;
    g_retired.clear();
    g_slotOf.clear(); g_freeSlots.clear();
    g_slotOf[g_moved.Get()] = 0;
    g_nextSlot = kFirstMeshSlot;
    g_ready = 0;
}
void RtReset() {
    RtNewLevel();
    g_setup = g_failed = false;
    g_can = -1;
    g_cl.Reset();
    g_root.Reset(); g_skinRoot.Reset(); g_debugPso.Reset(); g_skinPso.Reset();
    g_scratch.Reset(); g_moved.Reset(); g_charAs.Reset(); g_tlas.Reset(); g_instances.Reset(); g_table.Reset(); g_sizeGpu.Reset(); g_sizeRead.Reset();
    g_instCpu = nullptr; g_tableCpu = nullptr;
    g_slotOf.clear();
    g_heap = nullptr;
    g_dev5.Reset();
}
void RtForgetMesh(uint32_t id, ID3D12Resource* buf) {
    g_objects.erase(id);                            // its structure's space comes back with the next level
    g_objects.erase(id + 1);                        // a window that is shut (world.cpp)
    auto it = g_slotOf.find(buf);
    if (it != g_slotOf.end()) { g_freeSlots.push_back(it->second); g_slotOf.erase(it); }
}
void RtTexturesChanged() { ++g_version; }

bool RtBegin(ID3D12GraphicsCommandList* cl, uint32_t frameSlot, const FramePacket& p) {
    g_ready = 0;
    if (!g_setup || g_failed || FAILED(cl->QueryInterface(IID_PPV_ARGS(g_cl.ReleaseAndGetAddressOf())))) return false;
    ++g_frame;
    for (size_t i = 0; i < g_retired.size();)
        if (g_retired[i].first + kSlots < g_frame) { g_retired[i] = std::move(g_retired.back()); g_retired.pop_back(); } else ++i;
    g_slot = frameSlot;
    g_geoCount = g_instCount = g_movedCount = 0;
    g_scratchUsed = g_charUsed = 0;
    g_pending.clear(); g_characters.clear();
    g_movedWritable = false;
    float* k = g_camera;
    for (int i = 0; i < 3; ++i) {
        const float right = p.view[i * 4], up = p.view[i * 4 + 1], at = p.view[i * 4 + 2];
        k[i] = -(p.view[12] * right + p.view[13] * up + p.view[14] * at);
        k[4 + i] = right / p.proj[0];
        k[8 + i] = up / p.proj[5];
        k[12 + i] = at - right * p.proj[8] / p.proj[0] - up * p.proj[9] / p.proj[5];
    }
    k[7] = p.alphaRef ? (float)p.alphaRef : 128.0f;
    return true;
}
bool RtWantsLevel() { return !g_haveLevel || g_level.version != g_version; }
void RtLevel(const RtMesh& m) {
    g_level.mesh = m;
    g_level.version = g_version;
    g_level.vbSlot = SlotOfBuffer(m.vb); g_level.ibSlot = SlotOfBuffer(m.ib);
    g_haveLevel = g_level.vbSlot != UINT32_MAX && g_level.ibSlot != UINT32_MAX;
}
bool RtWantsMesh(uint32_t id) {
    auto it = g_objects.find(id);
    return it == g_objects.end() || it->second.version != g_version;
}
void RtObjectMesh(uint32_t id, const RtMesh& m) {
    Blas& b = g_objects[id];
    b.mesh = m;
    b.version = g_version;
    b.vbSlot = SlotOfBuffer(m.vb); b.ibSlot = SlotOfBuffer(m.ib);
    if (b.opaque.size() != m.parts.size()) b.va = 0;
    else for (size_t i = 0; i < m.parts.size(); ++i) if (b.opaque[i] && !Opaque(m.parts[i])) b.va = 0;   // holes it does not know of: built again
}
void RtObject(uint32_t id, const float world[16], uint32_t mask, const uint32_t (*remap)[2], uint32_t remaps) {
    Pending q;
    q.id = id; q.mask = mask;
    memcpy(q.world, world, sizeof(q.world));
    for (uint32_t i = 0; i < remaps; ++i) q.remap.push_back({remap[i][0], remap[i][1]});
    g_pending.push_back(std::move(q));
}

void RtCharacter(const float world[16], const std::vector<RtDeform>& parts, D3D12_GPU_VIRTUAL_ADDRESS nodes, D3D12_GPU_VIRTUAL_ADDRESS morphs) {
    Character c;
    memcpy(c.world, world, sizeof(c.world));
    c.table = g_geoCount;
    for (const RtDeform& d : parts) {
        const uint32_t ib = SlotOfBuffer(d.ib);
        if (!d.nodeCount || !d.vtxCount || ib == UINT32_MAX || g_movedCount + d.vtxCount > kMaxMoved || g_geoCount + d.parts.size() > kMaxGeometry) continue;
        if (!g_movedWritable) {                     // COMMON decays to and is promoted from by itself between frames; not within one
            Transition(g_moved.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            g_cl->SetComputeRootSignature(g_skinRoot.Get());
            g_cl->SetPipelineState(g_skinPso.Get());
            g_movedWritable = true;
        }
        struct { uint32_t count, skinned, firstNode, nodeCount, node, firstMorph, morphCount, outByte; float fatness; } k =
            {d.vtxCount, d.skinned, d.firstNode, d.nodeCount, d.node, d.firstMorph, d.morphCount, g_movedCount * 32, d.fatness};
        g_cl->SetComputeRoot32BitConstants(0, 9, &k, 0);
        g_cl->SetComputeRootShaderResourceView(1, d.vb);
        g_cl->SetComputeRootShaderResourceView(2, nodes);
        g_cl->SetComputeRootShaderResourceView(3, morphs);
        g_cl->SetComputeRootUnorderedAccessView(4, g_moved->GetGPUVirtualAddress());
        g_cl->Dispatch((d.vtxCount + 63) / 64, 1, 1);
        GeoGpu* t = g_tableCpu + (size_t)g_slot * kMaxGeometry;
        for (const RtPart& p : d.parts) {
            c.geo.push_back(Triangles(g_moved->GetGPUVirtualAddress() + g_movedCount * 32ull, 32, d.vtxCount, d.ib->GetGPUVirtualAddress() + d.ibByte, p));
            t[g_geoCount++] = {g_base, g_base + ib, g_movedCount * 32, (uint32_t)(d.ibByte + p.firstIndex * 4ull), p.tex, 32, p.cutout ? 1u : 0u, 0};
        }
        g_movedCount += d.vtxCount;
    }
    if (!c.geo.empty()) g_characters.push_back(std::move(c));
}

bool RtBuild() {
    if (!g_haveLevel) return false;
    const D3D12_RESOURCE_STATES uav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, common = D3D12_RESOURCE_STATE_COMMON;
    if (g_movedWritable) Transition(g_moved.Get(), uav, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(g_scratch.Get(), common, uav);
    UavBarrier();                                   // the frame before has traced into what is overwritten now
    bool ok = true;
    if (LevelStale()) ok = BuildLevel();
    else if (g_sizeFrame && g_frame - g_sizeFrame > kSlots) PackLevel();
    static const float still[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (ok && g_level.va) {
        const uint32_t t = AddToTable(g_level.mesh, g_level.vbSlot, g_level.ibSlot, nullptr);
        if (t == UINT32_MAX) ok = false; else AddInstance(g_level.va, still, RT_LEVEL, t);
    }
    for (Pending& q : g_pending) {
        auto it = g_objects.find(q.id);
        if (it == g_objects.end()) continue;
        Blas& b = it->second;
        if (b.mesh.parts.empty() || b.vbSlot == UINT32_MAX || b.ibSlot == UINT32_MAX) continue;
        if (!b.va) {
            bool all = true;
            for (const RtPart& p : b.mesh.parts) all &= p.known;
            if (!all && ++b.age < kWait) continue;
            if (!BuildObject(b)) continue;
        }
        uint32_t t;
        if (!q.remap.empty()) t = AddToTable(b.mesh, b.vbSlot, b.ibSlot, &q.remap);
        else {
            if (b.tableFrame != g_frame) { b.table = AddToTable(b.mesh, b.vbSlot, b.ibSlot, nullptr); b.tableFrame = g_frame; }
            t = b.table;
        }
        if (t != UINT32_MAX) AddInstance(b.va, q.world, q.mask, t);
    }
    for (const Character& c : g_characters) {
        auto in = Inputs(c.geo, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD);
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
        g_dev5->GetRaytracingAccelerationStructurePrebuildInfo(&in, &info);
        const uint64_t need = Up(info.ScratchDataSizeInBytes), size = Up(info.ResultDataMaxSizeInBytes);
        if (need > kScratch || g_charUsed + size > kCharacters) { LOG_RT_ONCE("rays: too many characters at once - some are left out"); continue; }
        if (g_scratchUsed + need > kScratch) { UavBarrier(); g_scratchUsed = 0; }
        const auto va = g_charAs->GetGPUVirtualAddress() + g_charUsed;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d = {va, in, 0, g_scratch->GetGPUVirtualAddress() + g_scratchUsed};
        g_cl->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        g_scratchUsed += need; g_charUsed += size;
        AddInstance(va, c.world, RT_CHARACTER, c.table);
    }
    UavBarrier();
    if (ok) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d = {g_tlas->GetGPUVirtualAddress()};
        d.Inputs = {D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE, g_instCount, D3D12_ELEMENTS_LAYOUT_ARRAY};
        d.Inputs.InstanceDescs = g_instances->GetGPUVirtualAddress() + (uint64_t)sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * kMaxInstances * g_slot;
        d.ScratchAccelerationStructureData = g_scratch->GetGPUVirtualAddress();
        g_cl->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
        UavBarrier();
    }
    Transition(g_scratch.Get(), uav, common);
    if (!ok) return Fail("no memory for the level");
    g_ready = g_tlas->GetGPUVirtualAddress();
    static uint64_t frames = 0;
    if (++frames % 3600 == 0) RLog("rays: %u things in the scene, %zu objects known, %u character vertices", g_instCount, g_objects.size(), g_movedCount);
    return true;
}
void RtNone() { g_ready = 0; }
D3D12_GPU_VIRTUAL_ADDRESS RtTlas() { return g_ready; }
D3D12_GPU_VIRTUAL_ADDRESS RtGeometryTable() { return g_table ? g_table->GetGPUVirtualAddress() + (uint64_t)sizeof(GeoGpu) * kMaxGeometry * g_slot : 0; }
ID3D12RootSignature* RtRoot() { return g_root.Get(); }
ID3D12DescriptorHeap* RtHeap() { return g_heap; }
const float* RtCamera() { return g_camera; }
D3D12_CPU_DESCRIPTOR_HANDLE RtPassSrv(uint32_t pass, uint32_t i) {
    auto h = g_heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += (SIZE_T)(g_base + kPassAt + pass * kPassSlots + i) * g_inc;
    return h;
}
D3D12_CPU_DESCRIPTOR_HANDLE RtPassUav(uint32_t pass, uint32_t i) { return RtPassSrv(pass, 16 + i); }
D3D12_GPU_DESCRIPTOR_HANDLE RtPassTable(uint32_t pass) {
    auto h = g_heap->GetGPUDescriptorHandleForHeapStart();
    h.ptr += (UINT64)(g_base + kPassAt + pass * kPassSlots) * g_inc;
    return h;
}

void RtDrawParams(D3D12_ROOT_PARAMETER* p) {
    static const D3D12_DESCRIPTOR_RANGE all[2] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 1, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 2, 0}},
                                        own = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 16, 0, 3, 0};
    for (uint32_t i = 0; i < kRtDrawParams; ++i) p[i] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[1].ParameterType = p[2].ParameterType = p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    for (uint32_t i = 0; i < 4; ++i) { p[i].Descriptor.RegisterSpace = 7; p[i].Descriptor.ShaderRegister = i ? i - 1 : 0; }
    p[4].ParameterType = p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[4].DescriptorTable = {2, all};
    p[5].DescriptorTable = {1, &own};
}
D3D12_STATIC_SAMPLER_DESC RtDrawSampler() {
    D3D12_STATIC_SAMPLER_DESC s = {};
    s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    s.MaxLOD = D3D12_FLOAT32_MAX;
    s.RegisterSpace = 7;
    return s;
}

bool ReadBackRays(uint32_t n, RtHit* out) {
    if (!g_ready || !n) return false;
    const uint64_t bytes = (uint64_t)n * n * sizeof(RtHit);
    ComPtr<ID3D12CommandAllocator> al;
    ComPtr<ID3D12GraphicsCommandList> cl;
    auto hits = Make(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON, true), back = Make(D3D12_HEAP_TYPE_READBACK, bytes, D3D12_RESOURCE_STATE_COPY_DEST, false),
         cb = Make(D3D12_HEAP_TYPE_UPLOAD, 256, D3D12_RESOURCE_STATE_GENERIC_READ, false);
    if (!hits || !back || !cb || FAILED(Device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al))) ||
        FAILED(Device()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al.Get(), g_debugPso.Get(), IID_PPV_ARGS(&cl)))) return false;
    void* p = nullptr;
    cb->Map(0, nullptr, &p);
    memcpy(p, g_camera, sizeof(g_camera));
    memcpy((uint8_t*)p + 12, &n, 4);
    cb->Unmap(0, nullptr);
    cl->SetDescriptorHeaps(1, &g_heap);
    cl->SetComputeRootSignature(g_root.Get());
    cl->SetComputeRootConstantBufferView(0, cb->GetGPUVirtualAddress());
    cl->SetComputeRootShaderResourceView(1, g_ready);
    cl->SetComputeRootShaderResourceView(2, RtGeometryTable());
    cl->SetComputeRootDescriptorTable(3, g_heap->GetGPUDescriptorHandleForHeapStart());
    cl->SetComputeRootUnorderedAccessView(4, hits->GetGPUVirtualAddress());
    cl->Dispatch((n + 7) / 8, (n + 7) / 8, 1);
    D3D12_RESOURCE_BARRIER b = {};
    b.Transition = {hits.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
    cl->ResourceBarrier(1, &b);
    cl->CopyBufferRegion(back.Get(), 0, hits.Get(), 0, bytes);
    if (FAILED(cl->Close())) return false;
    ID3D12CommandList* l[] = {cl.Get()};
    Queue()->ExecuteCommandLists(1, l);
    WaitIdle();
    if (FAILED(back->Map(0, nullptr, &p))) return false;
    memcpy(out, p, bytes);
    back->Unmap(0, nullptr);
    return SUCCEEDED(Device()->GetDeviceRemovedReason());
}
}  // namespace g2r
