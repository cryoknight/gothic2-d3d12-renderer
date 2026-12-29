#include "wind.h"
#include "world.h"
#include "device.h"
#include "log.h"
#include <wrl/client.h>
#include <string.h>
#include <wchar.h>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <vector>
#include <string>
#include <map>
#include <atomic>
#include <chrono>
#include <future>
#include "world_vs.h"
#include "land_hs.h"
#include "land_ds.h"
#include "land_g_hs.h"
#include "land_g_ds.h"
#include "land_g_ps.h"
#include "land.h"
#include "towers.h"
#include "clutter_vs.h"
#include "floor_vs.h"
#include "floor_ps.h"
#include "floor_g_vs.h"
#include "floor_g_ps.h"
#include "flies.h"
#include "floor.h"
#include "fir_vs.h"
#include "fir_g_vs.h"
#include "clutter.h"
#include "hd_pack.h"
#include "hd_textures.h"
#include "shape.h"
#include "hd_draw.h"
#include "openings.h"
#include "tree_match.h"
#include "world_ps.h"
#include "world_g_vs.h"
#include "world_g_ps.h"
#include "clutter_g_vs.h"
#include "vobs_g_ps.h"
#include "models_g_ps.h"
#include "vobs_vs.h"
#include "shape_ds.h"
#include "shape_skin_hs.h"
#include "shape_given_hs.h"
#include "shape_soft_hs.h"
#include "vobs_ps.h"
#include "vobs_r_vs.h"
#include "vobs_r_ps.h"
#include "models_skin_vs.h"
#include "models_rigid_vs.h"
#include "models_bound_vs.h"
#include "models_fur_vs.h"
#include "models_hair_vs.h"
#include "post_vs.h"
#include "post_ps.h"
#include "average_ps.h"
#include "rain.h"
#include "effects.h"
#include "motion.h"
#include "upscale.h"
#include "framegen.h"
#include "lights.h"
#include "water.h"
#include "rt_scene.h"
#include "rt_light.h"
#include "air.h"
#include "models.h"
#include "sky_map_ps.h"
#include "sky_vs.h"
#include "sky_ps.h"

using Microsoft::WRL::ComPtr;

namespace g2r {
namespace {
constexpr UINT kFrames = 3;
constexpr UINT kSrvSlots = 16384;     // slot 0: white; the last six: the depth with the water, an item of the inventory, noise and the sky's map, the picture's copy (water), the frame's depth (effects, water)
constexpr UINT kSkyMapW = 768, kSkyMapH = 256;
constexpr UINT kConstants = 28;      // root constants (DWORDs), see world.hlsl
constexpr size_t kTexBytesPerCall = 64u << 20;
constexpr UINT kMotionAt = 2560;      // MotionConstants in the light slot
constexpr float kRayModels = 10500.0f;   // cm: characters the rays see
constexpr UINT kLightCB = 4096;      // per frame: lut (2048) + ops (16), 256-aligned slots

struct Constants {
    float viewProj[16];
    float viewZ[4];
    float fogColor[4];
    float fogRange[2];
    uint32_t alphaTest, hasLightmap;
};
static_assert(sizeof(Constants) == kConstants * 4, "constants");
struct SkyConstants {   // see sky.hlsl
    float dir0[3], time, dirX[3], cloudTime, dirY[3], rain, sunDir[3], unused, moonDir[3], clouds, fog[3], pad;
};

struct Tex { ComPtr<ID3D12Resource> res; UINT slot; bool cutout, old = false; HdTex* hd = nullptr; UINT w = 0; uint32_t nameId = 0; int face = -1; bool metal = false; int web = -1; };   // cutout: some texel has alpha < 0.5. face: its map in g_hair

ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12Resource> g_trees;       // Phase 1E: the world's WorldTree table (upload heap), entry 0 still
uint32_t g_treeCount = 0;
// Phase 1E grass clutter: gathered when the camera has moved or the settings changed; the ones in view are copied to each frame's slot
ComPtr<ID3D12PipelineState> g_clutterPso, g_firPso, g_firPsoG;
ComPtr<ID3D12Resource> g_clutterBuf, g_clutterCB;
uint8_t *g_clutterCpu = nullptr, *g_clutterCbCpu = nullptr;
std::vector<ClutterInstance> g_clutter;
struct ClutterKey { float cam[3], radius, density; uint32_t protos, seq; } g_clutterKey = {};
uint32_t g_clutterStart[5] = {};
// the next gather, made in the background while the grass gathered before is still drawn
std::future<uint32_t> g_clutterJob;
std::vector<ClutterInstance> g_clutterNext;
uint32_t g_clutterNextStart[5] = {};
ClutterKey g_clutterNextKey = {};
// The forest floor (floor.h), gathered as the grass
struct FloorSet { std::vector<FloorInstance> at; uint32_t start[FLOOR_KINDS + 1]; float cam[3], amount; uint32_t seq; } g_floor = {}, g_floorNext = {};
std::future<void> g_floorJob;
ComPtr<ID3D12PipelineState> g_floorPso, g_floorPsoG;
ComPtr<ID3D12Resource> g_floorBuf, g_floorCB, g_floorMesh;
uint8_t *g_floorCpu = nullptr, *g_floorCbCpu = nullptr;
struct FloorPart { uint32_t firstIndex, indexCount; int32_t baseVertex; float height; } g_floorPart[FLOOR_FLIES] = {};
D3D12_VERTEX_BUFFER_VIEW g_floorVb = {};
D3D12_INDEX_BUFFER_VIEW g_floorIb = {};
D3D12_GPU_VIRTUAL_ADDRESS g_fliesAt = 0;
uint32_t g_fliesSeen = 0;
constexpr float kClutterStep = 300.0f, kClutterSlack = 800.0f;   // cm: gathered again after a step, good for the slack
ComPtr<ID3D12PipelineState> g_pso;
ComPtr<ID3D12PipelineState> g_vobPso;
// Phase 3: the same passes writing the G-buffer (gbuffer.hlsli) for the ray-traced light
ComPtr<ID3D12PipelineState> g_psoG, g_clutterPsoG, g_vobPsoG, g_rigidPsoG, g_skinPsoG;
bool g_gbuffer = false;               // this frame's solid passes write it
ComPtr<ID3D12PipelineState> g_vobDepthPso, g_vobFadePso, g_vobFaintPso, g_vobGlassPso;
ComPtr<ID3D12RootSignature> g_rayRoot;                 // g_root and rt_draw.hlsli's parameters
ComPtr<ID3D12PipelineState> g_vobRayPso[4];            // the same four, lit by rays
struct Mesh;
struct SeeThrough { const Mesh* mesh; uint32_t cb; bool fading, faint; float viewZ; uint32_t detailed; };   // cb: its constants' index in the frame's slot; detailed: kHdDetailed or 0
uint32_t g_vobsDrawn = 0;                // how many of the frame's slots for their constants are taken
std::vector<SeeThrough> g_seeThrough;   // this frame's objects with see-through pixels, drawn after everything solid
// Phase 1E: inventory previews - the shared atlas (Rtv(3)), its private depth (second DSV), their own PSO and constants
ComPtr<ID3D12PipelineState> g_previewPso, g_previewSolidPso;   // both sides (with holes); as the engine, only the near one
ComPtr<ID3D12PipelineState> g_roundPso[2][6];             // Phase 4D: [G-buffer] object, node mesh, head, skin, item in the inventory: with holes, solid
float g_roundShare = 0;
ComPtr<ID3D12Resource> g_preview, g_previewFine, g_previewDsv, g_previewCB;   // Fine: one item, kPreviewFine times as large, and its depth
ComPtr<ID3D12PipelineState> g_averagePso;
constexpr UINT kPreviewFine = 4;      // post.hlsl: kFine
uint8_t* g_previewCpu = nullptr;
// per vob draw: the Instance cbuffer of vobs.hlsl (256-aligned slots, kG2MaxInstances per frame, kFrames frames)
struct VobGpu {
    float world[16];
    uint32_t info[4];             // ambient, light count, alpha reference, 0
    float lights[kG2MaxVobLights][16];   // colour+type, position+range, direction, attenuation
};
constexpr UINT kVobStride = 768;
static_assert(sizeof(VobGpu) <= kVobStride, "vob constants");
ComPtr<ID3D12Resource> g_vobCB;
uint8_t* g_vobCpu = nullptr;
// Phase 1D models: the Instance cbuffer of models.hlsl (VobGpu + model info), node matrices and morph positions,
// per frame slot (upload heaps)
struct ModelGpu {
    VobGpu v;
    uint32_t model[4];            // first node, first morph position, morph positions, node count
    float shape[4];               // fatness, scale
    float camera[4];              // world position, for reflections
    float prevWorld[16];          // Phase 2: a frame ago
    uint32_t prevModel[4];
};
static_assert(sizeof(ModelGpu) <= kVobStride, "model constants");
constexpr uint32_t kModelSlotsPer = 2 + kG2MaxModelExtraMorphs;   // per model: body and node meshes, head, other morphs
constexpr uint32_t kModelSlots = kG2MaxModels * kModelSlotsPer;
ComPtr<ID3D12PipelineState> g_skinPso, g_rigidPso, g_boundPso[2], g_furPso[2], g_hairPso[2];   // [1]: with rays
ComPtr<ID3D12Resource> g_furIb;       // five corners, three triangles a blade: for any fur
ComPtr<ID3D12Resource> g_modelCB, g_nodeBuf, g_morphBuf;
uint8_t *g_modelCpu = nullptr, *g_nodeCpu = nullptr, *g_morphCpu = nullptr;
ComPtr<ID3D12DescriptorHeap> g_srvHeap, g_rtvHeap, g_dsvHeap;
UINT g_srvInc = 0, g_rtvInc = 0;
ComPtr<ID3D12CommandAllocator> g_alloc[kFrames];
uint64_t g_allocFence[kFrames] = {};
UINT g_fi = 0;
ComPtr<ID3D12GraphicsCommandList> g_cl;
bool g_ready = false;
ComPtr<ID3D12Resource> g_lightCB;    // kFrames slots of kLightCB bytes
uint8_t* g_lightCpu = nullptr;
ComPtr<ID3D12Resource> g_pointLights;   // kFrames light grids (lights.h)
uint32_t* g_pointCpu = nullptr;

ComPtr<ID3D12Resource> g_color, g_depthRT, g_dsv;
// Phase 1F: the world and objects render into an HDR scene target; the post pass tonemaps it into g_color.
constexpr DXGI_FORMAT kSceneFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
ComPtr<ID3D12Resource> g_scene, g_sceneZ;   // HDR colour, depth as a colour (without the water, which reads it)
ComPtr<ID3D12Resource> g_waterZ;            // the depth right after the water; PIXEL_SHADER_RESOURCE between frames
bool g_under = false;                       // the camera is under water
float g_underHue[3] = {};
bool g_waterDrawn = false;                  // ... of this frame: else what the game draws under water would show on top of it
ComPtr<ID3D12Resource> g_solidMotion, g_reactive, g_motionRT;   // Phase 2 (motion.h): Rtv 6, 7, 8; the last PIXEL_SHADER_RESOURCE between frames
uint32_t g_rw = 0, g_rh = 0;                // their size: the output's times FramePacket::renderScale
constexpr DXGI_FORMAT kAlbedoFormat = DXGI_FORMAT_R8G8B8A8_UNORM, kNormalFormat = DXGI_FORMAT_R10G10B10A2_UNORM;
ComPtr<ID3D12Resource> g_gAlbedo, g_gNormal, g_gBump;   // Phase 3, 4C: Rtv 9, 10, 11; RENDER_TARGET between frames
ComPtr<ID3D12Resource> g_skyMap;         // Phase 1F: what the water mirrors; PIXEL_SHADER_RESOURCE between frames
ComPtr<ID3D12PipelineState> g_skyMapPso;
ComPtr<ID3D12RootSignature> g_postRoot, g_skyRoot;
ComPtr<ID3D12PipelineState> g_skyPso;
ComPtr<ID3D12PipelineState> g_postPso;
ComPtr<ID3D12DescriptorHeap> g_postHeap;   // shader-visible: [0] scene, [1] glow, [2] depth, [3] scene as drawn, [4] depth with the water; [5] to [9] the same with the upscaled picture first
uint32_t g_w = 0, g_h = 0;
ComPtr<ID3D12Fence> g_shared;

ComPtr<ID3D12Resource> g_vb, g_ib;
D3D12_VERTEX_BUFFER_VIEW g_vbv = {};
D3D12_INDEX_BUFFER_VIEW g_ibv = {};
struct Mesh {                         // a vob visual (Phase 1C): upload-heap buffers, read by the GPU in place
    uint32_t worldSeq;
    uint32_t kind;                    // MeshKind
    ComPtr<ID3D12Resource> buf;       // vertices then indices
    D3D12_VERTEX_BUFFER_VIEW vbv;
    D3D12_INDEX_BUFFER_VIEW ibv;
    D3D12_VERTEX_BUFFER_VIEW bind = {};   // Phase 4F: a detailed version of a moving model: HdBind per vertex
    std::vector<MeshSub> subs;
    float minY = 0, maxY = 0;         // object-space height range (static meshes: the wind's base and top, Phase 1E)
    std::string name;                 // Phase 4B: the pack's file; emptied when that is for another mesh
    uint32_t vtxCount = 0, idxCount = 0;
    uint32_t poseAsked = 0;          // a window: positions of the pack asked for, a bit each
    bool asked = false;
    struct HdGpu* hd = nullptr;
    // Phase 4D: its bent edges, once they are worked out: 72 bytes a triangle (objects) or 4 (what moves its points)
    ComPtr<ID3D12Resource> round;
    float roundMost = 0, roundSize = 0;                  // the farthest a point moves
    double roundSince = 0;
    uint32_t roundJob = 0;
    uint32_t covers[8] = {};                             // a body: the bones it is worn on well above their joint, a bit each: a helmet, a hat, a hood
    std::vector<bool> roundFlat;                         // per sub: it was left as it is, and its neighbours fit that
};
std::unordered_map<uint32_t, Mesh> g_meshes;
// Phase 4B: the pack's models in the graphics card's memory; the rays meet the simple Mesh.
struct HdGpu {
    HdModel info;                     // without the vertices
    std::vector<float> until, whole;      // where its versions change; whole: as the pack says, for HdWhole
    std::vector<Mesh> lods;
    std::vector<std::vector<uint32_t>> game;   // HdLod::game
    uint32_t bits = kHdDetailed;      // 0: all in the game's materials, a stone. Rays start 1 cm out anyway (Leave); farther if it lies deeper inside the simple shape: HdInside
    float reach = 0;                  // from its trunk, for the view test
    uint32_t strands = 0;             // it is hair
    ComPtr<ID3D12Resource> fur;       // bones, blades; or the strands of a head's hair
    std::vector<std::vector<HdHinge>> hinges;       // its doors, per version
    std::vector<std::vector<MeshVertex>> corners;   // of a window (shade.py): it moves from one position's to the next's
    float share = 0;                  // of the detailed model in the picture: 0 off .. 1 on, half a second between
};
std::map<std::string, HdGpu> g_hd;
struct { ComPtr<ID3D12Resource> maps; std::map<uint32_t, int> faces; } g_hair;   // the maps of all face pictures, 64 KB each; by HdTexId
struct { bool has = false; HdModel m; std::vector<HdTexture> tex; double clock = 0; } g_hdNext;   // on its way
constexpr float kHdFadeTime = 0.5f;
// The level's own firs, found on a worker once the pack's models are there. Until then, and for the rays, the level stays as it is.
struct FirInstance { float world[16]; uint32_t tree, color, bits, unused; };   // see world.hlsl
struct LevelFirs {
    std::vector<uint32_t> idx;            // a copy of the level's; both empty when it has no firs, or once they are done
    std::vector<TreeTri> tris;
    std::vector<HdGpu*> models;
    std::future<TreeMatch> job;
    std::atomic<bool> stop{false};
    bool asked = false;
    std::vector<FoundTree> found;
    ComPtr<ID3D12Resource> ib, inst;      // each group's kept triangles first, those replaced behind
    D3D12_INDEX_BUFFER_VIEW ibv = {};
    std::vector<uint32_t> kept;           // indices, per group
    uint8_t* cpu = nullptr;
    float share = 0;
} g_firs;
void FirsStop() {                         // also before the models go
    g_firs.stop = true;
    if (g_firs.job.valid()) g_firs.job.get();
    g_firs.stop = false;
    g_firs.idx.clear(); g_firs.tris.clear(); g_firs.models.clear(); g_firs.found.clear(); g_firs.kept.clear();
    g_firs.ib.Reset(); g_firs.inst.Reset(); g_firs.cpu = nullptr; g_firs.asked = false; g_firs.share = 0;
}
// Phase 1E: the vob Instance cbuffer of vobs.hlsl: VobGpu, then wind (minY, maxY, wind, time)
struct StaticGpu {
    VobGpu v;
    float wind[4];
    float camera[4];              // world position, for reflections
    float prevWorld[16];          // Phase 2: a frame ago
};
static_assert(sizeof(StaticGpu) <= kVobStride, "vob constants");
// Phase 2: what the frame before showed, for the motion of this one
struct PrevModel { float world[16]; uint32_t firstNode, nodeCount, morph, firstMorph, morphCount, extra[kG2MaxModelExtraMorphs][4], extraCount; };   // indices into the whole buffers
struct History {
    bool valid = false;
    FramePacket packet;
    float viewProj[16];
    double time;
    uint32_t slot;                                       // its node and morph slot
    std::unordered_map<uint64_t, std::array<float, 16>> vobs;   // key << 32 | mesh -> world
    std::unordered_map<uint32_t, PrevModel> models;
} g_hist, g_histNext;
float g_jitter[2] = {};
double g_now = 0, g_testClock = -1;                      // the wind's clock, one value a frame
bool g_motion = false;                                   // somebody reads the motion picture
bool g_rays = false;                                     // tests: the rays' scene without the light it is for
ComPtr<ID3D12Resource> g_final, g_between;   // Phase 2, shared: the finished picture and the one halfway to it
bool g_cut = true;                          // the last drawn frame follows no other
float g_betweenBack[16], g_betweenDt = 16.7f;   // the drawn frame's clip space -> the one before's; milliseconds between them
uint32_t g_sinceBetween = 0;                // frames drawn since the last RenderBetween
uint32_t g_betweenMode = 0;
ComPtr<ID3D12Resource> g_upscaled;                       // DLSS's or FSR's picture, output size, HDR; PIXEL_SHADER_RESOURCE between frames
uint32_t g_jitterFrame = 0;

double WindClock() {   // seconds since g2render started, wrapped at kWindPeriod
    if (g_testClock >= 0) return g_testClock;
    static LARGE_INTEGER f = {}, t0 = {};
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); }
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return fmod((double)(t.QuadPart - t0.QuadPart) / (double)f.QuadPart, (double)kWindPeriod);
}
std::vector<WorldMaterial> g_mats;
std::vector<WorldGroup> g_groups;
// Windows: the same groups with openings cut into the walls (openings.h), in the same buffers behind the level's own indices. Empty: no windows.
std::vector<WorldGroup> g_cutGroups, g_rayGroups;        // for the picture, each window opens its own side of the wall; for the rays both
std::vector<Opening> g_openings;
// The natural ground, rounded (land.h). Found on another thread; until it is there the ground stays as it was
struct LandJob { LandCells c; std::vector<std::pair<uint32_t, uint32_t>> at; uint32_t bent = 0, worldSeq = 0; double ms = 0; };
struct Land {
    std::future<LandJob> work;
    ComPtr<ID3D12Resource> up, buf;      // the bent triangles, then the indices
    D3D12_INDEX_BUFFER_VIEW ibv = {};
    std::vector<LandCell> cells;
    std::vector<std::pair<uint32_t, uint32_t>> at;   // per group: its cells, from and to; none: not ground
    float share = 0;
} g_land;
ComPtr<ID3D12PipelineState> g_landPso[2];      // [G-buffer]
float g_landStep = 0;                         // seconds since the frame before
float g_rockShare = 0;                        // of the ledges and grain on rock: comes and goes within a second
bool IsPainted(uint32_t meshId) { return (meshId & ~63u) == (kG2PaintedMesh & ~63u); }
const char* WindowModel(uint32_t kind) {
    switch (kind) {
    case WINDOW_STONE_OUT: return "NW_CITY_WINDOW_STONE_OUT_01";
    case WINDOW_WOOD_OUT: return "NW_CITY_WINDOW_WOOD_OUT_01";
    case WINDOW_IN_1: return "NW_CITY_WINDOW_WOOD_IN_01";
    case WINDOW_IN_2: return "NW_CITY_WINDOW_WOOD_IN_02";
    case WINDOW_PAINTED_RICH: return "NW_CITY_WINDOW_PAINTED_RICH";
    case WINDOW_PAINTED_RICH | WINDOW_ROOM: return "NW_CITY_WINDOW_PAINTED_RICH_ROOM";
    case WINDOW_PAINTED_SHUT: return "NW_CITY_WINDOW_PAINTED_SHUT";
    case WINDOW_PAINTED_SHUT | WINDOW_ROOM: return "NW_CITY_WINDOW_PAINTED_SHUT_ROOM";
    case WINDOW_PAINTED_RICH | WINDOW_INDOORS: return "NW_CITY_WINDOW_PAINTED_RICH_BARE";
    case WINDOW_PAINTED_RICH | WINDOW_ROOM | WINDOW_INDOORS: return "NW_CITY_WINDOW_PAINTED_RICH_ROOM_BARE";
    case WINDOW_PAINTED_SHUT | WINDOW_INDOORS: return "NW_CITY_WINDOW_PAINTED_SHUT_BARE";
    case WINDOW_PAINTED_SHUT | WINDOW_ROOM | WINDOW_INDOORS: return "NW_CITY_WINDOW_PAINTED_SHUT_ROOM_BARE";
    }
    return "";
}
// The level's windows, by their place: one that is in a room gets no shutters, and where a window opens into a room or a street and none hangs
// on that side, one is put there (EndsOf).
struct WindowPlace { float at[3]; uint32_t kind; bool indoors, bare, toRoom; float world[16]; uint32_t light, index, other; };   // index: in the level's table; other: which of the two inner models
std::vector<WindowPlace> g_windowPlaces;
std::vector<VobInstance> g_dressed;                     // this frame's objects with them
bool g_roundTowers = false;                             // the level has some: then the cut level is another one even without windows
bool g_cutNow = false;                                  // what the rays and the picture have at present
uint32_t g_ownIndices = 0;                              // the level's as it was sent
constexpr float kGlass = 1.07f;                          // over 1: a pane with lead lines (vobs.hlsl), the rest is how milky it is
size_t PaneOf(const std::string& mesh) { return mesh.compare(0, 15, "NW_CITY_WINDOW_") ? ~(size_t)0 : 1; }   // the part that is glass: the second of all four window models
// The broth in a cauldron is the last part of its model: over 2, how much of it hides what is under it (vobs.hlsl)
constexpr float kBroth = 2.36f, kWater = 2.3f;   // green soup over the camp fires, plain water in the pots that stand
bool HasBroth(const std::string& mesh, size_t subs) { return (subs == 3 && !mesh.compare(0, 15, "OC_FIREPLACE_V5")) || (subs == 2 && mesh == "PART_10C6F174"); }   // that one is CAULDRON_OC
const std::vector<WorldGroup>& CutGroups() { return g_cutGroups.empty() ? g_groups : g_cutGroups; }
const std::vector<WorldGroup>& RaysNow() { return g_cutNow && !g_rayGroups.empty() ? g_rayGroups : g_groups; }
bool WallsOpen() { return g_cutNow && !g_openings.empty(); }
const std::vector<WorldGroup>& LevelNow() { return g_cutNow ? CutGroups() : g_groups; }
// The windows of a level's blob as openings, with the walls behind them measured
std::vector<Opening> OpeningsOf(const uint8_t* region, size_t cap, const WorldHeader& h, std::vector<WindowPlace>* found) {
    found->clear();
    std::vector<Opening> r;
    std::vector<uint32_t> kinds;
    const uint64_t at = G2WindowsOffset(h);
    WorldWindowTable t;
    if (at > cap || cap - at < sizeof(t)) return r;
    memcpy(&t, region + at, sizeof(t));
    if (t.magic != G2WINDOWS_MAGIC || t.count > kG2MaxWindows || (cap - at - sizeof(t)) / sizeof(WorldWindow) < t.count) return r;
    bool inner = false, outer = false;                   // whether the level has the model itself, and the pack its detailed one
    for (uint32_t i = 0; i < t.count; ++i) {
        WorldWindow w;
        memcpy(&w, region + at + sizeof(t) + i * sizeof(w), sizeof(w));
        inner = inner || ((w.kind == WINDOW_IN_1 || w.kind == WINDOW_IN_2) && HdHas(WindowModel(w.kind)));
        outer = outer || ((w.kind == WINDOW_STONE_OUT || w.kind == WINDOW_WOOD_OUT) && HdHas(WindowModel(w.kind)));
        bool ok = true;
        for (float f : w.world) ok = ok && fabsf(f) < 1e7f;
        if (!ok || !HdHas(WindowModel(w.kind))) continue;   // without its model in the pack the wall stays closed
        Opening o = {};
        memcpy(o.x, w.world, 12); memcpy(o.y, w.world + 3, 12); memcpy(o.z, w.world + 6, 12);
        const bool painted = (w.kind & 15) >= WINDOW_PAINTED_RICH;
        float size[2] = {1, 1};
        if (painted) for (int a = 0; a < 2; ++a) {
            float* d = a ? o.y : o.x;
            size[a] = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(size[a] > 1e-3f)) { ok = false; break; }
            for (int k = 0; k < 3; ++k) d[k] /= size[a];
        }
        if (!ok) continue;
        const float up = w.kind == WINDOW_IN_1 || w.kind == WINDOW_IN_2 ? 1.5f : 0;   // the middle of its panes
        for (int k = 0; k < 3; ++k) o.at[k] = w.world[9 + k] + up * o.y[k];
        o.halfW = painted ? G2PaintedHalf(w.kind, 0) * size[0] : 50; o.halfH = painted ? G2PaintedHalf(w.kind, 1) * size[1] : 50;
        r.push_back(o);
        kinds.push_back(painted ? w.kind : 0);
        WindowPlace f = {};
        memcpy(f.at, w.world + 9, 12); f.kind = w.kind; f.index = i; f.other = (uint32_t)fabsf(f.at[0] + f.at[2]) & 1;
        found->push_back(f);
    }
    if (!r.empty()) MeasureOpenings((const WorldVertex*)(region + h.vtxOffset), (const uint32_t*)(region + h.idxOffset), h.idxCount, r.data(), (uint32_t)r.size());
    if (r.empty()) return r;
    const std::vector<OpeningEnds> ends = EndsOf((const WorldVertex*)(region + h.vtxOffset), (const uint32_t*)(region + h.idxOffset), h.idxCount, r.data(), (uint32_t)r.size());
    for (size_t i = 0; i < r.size(); ++i) {
        WindowPlace& f = (*found)[i];
        const Opening& o = r[i];
        f.indoors = ends[i].roomHere; f.toRoom = ends[i].roomThere;
        f.bare = ends[i].bare && !(kinds[i] & WINDOW_ROOM) && (f.toRoom ? inner : outer);
        f.light = ends[i].light;
        const float a = o.halfW / 50, b = o.halfH / 50, up = f.toRoom ? 1.5f * b : 0;   // the pane of the game's window models is 1 m x 1 m
        for (int k = 0; k < 3; ++k) {
            f.world[k] = -o.x[k] * a; f.world[4 + k] = o.y[k] * b; f.world[8 + k] = -o.z[k];
            f.world[12 + k] = o.at[k] + o.z[k] * (ends[i].end + 3) - o.y[k] * up;
        }
        f.world[15] = 1;
    }
    for (size_t i = 0; i < r.size(); ++i) if (kinds[i]) {   // its wall is where it is painted; one with a room of its own opens nothing else
        r[i].front = 0;
        if (kinds[i] & WINDOW_ROOM || r[i].depth < 0) r[i].depth = 0;
    }
    for (size_t i = 0; i < found->size(); ++i) if ((*found)[i].bare) {   // the one on the other side opens its half of the wall
        Opening o = r[i];
        for (int k = 0; k < 3; ++k) { o.at[k] += o.z[k] * (ends[i].end + 3); o.x[k] = -o.x[k]; o.z[k] = -o.z[k]; }
        o.front = 3; o.depth = ends[i].end + 3 - r[i].front;
        r.push_back(o);
    }
    return r;
}
std::vector<std::vector<std::array<float, 3>>> g_groupAt;   // Phase 4C: per group the middles of the 10 m cubes it is in
std::vector<float> g_groupAway;                               // from the camera, a few brought up to date each frame
uint32_t g_frameNo = 0;
uint32_t g_worldSeq = 0;

std::unordered_map<uint32_t, Tex> g_tex;
UINT g_nextSlot = 1;
std::vector<UINT> g_freeSlots;       // slots of textures a new world no longer uses
ComPtr<ID3D12Resource> g_white;

D3D12_CPU_DESCRIPTOR_HANDLE SrvCpu(UINT i) { auto h = g_srvHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * g_srvInc; return h; }
D3D12_GPU_DESCRIPTOR_HANDLE SrvGpu(UINT i) { auto h = g_srvHeap->GetGPUDescriptorHandleForHeapStart(); h.ptr += (UINT64)i * g_srvInc; return h; }
D3D12_CPU_DESCRIPTOR_HANDLE Rtv(UINT i) { auto h = g_rtvHeap->GetCPUDescriptorHandleForHeapStart(); h.ptr += (SIZE_T)i * g_rtvInc; return h; }

void Barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER br = {};
    br.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition.pResource = r; br.Transition.StateBefore = a; br.Transition.StateAfter = b;
    br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    g_cl->ResourceBarrier(1, &br);
}

ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, uint64_t size, D3D12_RESOURCE_STATES state);
ComPtr<ID3D12QueryHeap> g_tsHeap;
ComPtr<ID3D12Resource> g_tsRead;
bool g_tsPending[kFrames] = {};
GpuStats g_gpu = {};
double g_lastGpuMs = 0;
constexpr uint32_t kStamps = kGpuSteps + 1;
uint32_t g_stamps = 0;                  // written in this frame
void ReadGpuTime(uint32_t fi) {   // the slot's fence is complete: its two timestamps are in the readback buffer
    if (!g_tsPending[fi]) return;
    g_tsPending[fi] = false;
    uint64_t* t = nullptr;
    const D3D12_RANGE r = {fi * kStamps * 8, (fi + 1) * kStamps * 8};
    if (FAILED(g_tsRead->Map(0, &r, (void**)&t))) return;
    uint64_t at[kStamps];
    memcpy(at, t + fi * kStamps, sizeof(at));
    const uint64_t a = at[0], b = at[kStamps - 1];
    const D3D12_RANGE none = {0, 0};
    g_tsRead->Unmap(0, &none);
    UINT64 freq = 0;
    if (b < a || FAILED(Queue()->GetTimestampFrequency(&freq)) || !freq) return;
    g_lastGpuMs = (double)(b - a) * 1000.0 / (double)freq;
    ++g_gpu.frames;
    g_gpu.sumMs += g_lastGpuMs;
    for (uint32_t i = 0; i < kGpuSteps; ++i) if (at[i + 1] > at[i]) g_gpu.stepMs[i] += (double)(at[i + 1] - at[i]) * 1000.0 / (double)freq;
    if (g_lastGpuMs > g_gpu.maxMs) g_gpu.maxMs = g_lastGpuMs;
}
void GpuTimerBegin(ID3D12GraphicsCommandList* cl) {
    if (!g_tsHeap) {
        D3D12_QUERY_HEAP_DESC qd = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kStamps * kFrames};
        if (FAILED(Device()->CreateQueryHeap(&qd, IID_PPV_ARGS(&g_tsHeap)))) return;
        g_tsRead = Buffer(D3D12_HEAP_TYPE_READBACK, 8 * kStamps * kFrames, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!g_tsRead) { g_tsHeap.Reset(); return; }
    }
    cl->EndQuery(g_tsHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, g_fi * kStamps);
    g_stamps = 1;
}
void Stamp(ID3D12GraphicsCommandList* cl, uint32_t until) {
    if (!g_tsHeap) return;
    for (; g_stamps < until; ++g_stamps) cl->EndQuery(g_tsHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, g_fi * kStamps + g_stamps);
}
void GpuTimerEnd(ID3D12GraphicsCommandList* cl) {
    if (!g_tsHeap) return;
    Stamp(cl, kStamps);
    cl->ResolveQueryData(g_tsHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, g_fi * kStamps, kStamps, g_tsRead.Get(), (UINT64)g_fi * kStamps * 8);
    g_tsPending[g_fi] = true;
}

ID3D12GraphicsCommandList* Begin() {
    g_fi = (g_fi + 1) % kFrames;
    WaitFor(g_allocFence[g_fi]);
    if (g_tsRead) ReadGpuTime(g_fi);
    g_alloc[g_fi]->Reset();
    g_cl->Reset(g_alloc[g_fi].Get(), nullptr);
    return g_cl.Get();
}
void Submit() {
    g_cl->Close();
    ID3D12CommandList* l[] = {g_cl.Get()};
    Queue()->ExecuteCommandLists(1, l);
    g_allocFence[g_fi] = Signal();
}

ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, uint64_t size, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp = {type};
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size ? size : 1; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> r;
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)))) return nullptr;
    return r;
}

bool Setup() {
    if (g_ready) return true;
    ID3D12Device* dev = Device();
    if (!dev) return false;
    D3D12_DESCRIPTOR_RANGE ranges[2] = {}, first[2] = {};
    for (UINT i = 0; i < 2; ++i) {
        ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; ranges[i].NumDescriptors = 1; ranges[i].BaseShaderRegister = i;
    }
    first[0] = first[1] = ranges[0];                 // t0 the texture, t5 the relief in the slot after it (detail.hlsli)
    first[1].BaseShaderRegister = 5; first[1].OffsetInDescriptorsFromTableStart = 1;
    D3D12_ROOT_PARAMETER params[10 + kRtDrawParams] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.Num32BitValues = kConstants;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (UINT i = 0; i < 2; ++i) {
        params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1 + i].DescriptorTable.NumDescriptorRanges = 1;
        params[1 + i].DescriptorTable.pDescriptorRanges = &ranges[i];
        params[1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    params[1].DescriptorTable = {2, first};
    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[3].Descriptor.ShaderRegister = 1;
    params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (UINT i = 0; i < 2; ++i) {   // Phase 1D: t2 node matrices, t3 morph positions (models.hlsl)
        params[4 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[4 + i].Descriptor.ShaderRegister = 2 + i;
        params[4 + i].ShaderVisibility = i ? D3D12_SHADER_VISIBILITY_VERTEX : D3D12_SHADER_VISIBILITY_ALL;   // shape.hlsl: a rim follows its bone
    }
    params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;   // b2: grass clutter (world.hlsl VSClutter), a face's map (models.hlsl VSHair)
    params[6].Descriptor.ShaderRegister = 2;
    params[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;   // t4: the point lights (lights.hlsli)
    params[7].Descriptor.ShaderRegister = 4;
    params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;   // b3: Phase 2, motion.hlsli
    params[8].Descriptor.ShaderRegister = 3;
    params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;   // t8: Phase 4D, shape.hlsl
    params[9].Descriptor.ShaderRegister = 8;
    params[9].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;   // and models.hlsl: fur
    D3D12_STATIC_SAMPLER_DESC samp[3] = {};
    samp[2] = RtDrawSampler();
    samp[0].Filter = D3D12_FILTER_ANISOTROPIC; samp[0].MaxAnisotropy = 8;
    samp[0].AddressU = samp[0].AddressV = samp[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    samp[0].MaxLOD = D3D12_FLOAT32_MAX; samp[0].ShaderRegister = 0; samp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    samp[1] = samp[0];
    samp[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samp[1].AddressU = samp[1].AddressV = samp[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samp[1].ShaderRegister = 1;
    D3D12_ROOT_SIGNATURE_DESC rs = {10, params, 2, samp, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_root)))) {
        RLog("root signature failed");
        return false;
    }
    if (RtAvailable()) {
        RtDrawParams(params + 9);
        const D3D12_ROOT_SIGNATURE_DESC ray = {9 + kRtDrawParams, params, 3, samp, rs.Flags};
        blob.Reset();
        if (FAILED(D3D12SerializeRootSignature(&ray, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
            FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_rayRoot)))) RtRefuse("no root signature for see-through things");
    }
    D3D12_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TREE", 0, DXGI_FORMAT_R32_UINT, 0, 44, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {};
    pd.pRootSignature = g_root.Get();
    pd.VS = {g_worldVS, sizeof(g_worldVS)};
    pd.PS = {g_worldPS, sizeof(g_worldPS)};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.BlendState.RenderTarget[1].RenderTargetWriteMask = pd.BlendState.RenderTarget[2].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.BlendState.IndependentBlendEnable = FALSE;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;   // as the engine: D3DCULL_CW
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.DepthStencilState.DepthEnable = TRUE;
    pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pd.InputLayout = {il, (UINT)(sizeof(il) / sizeof(il[0]))};
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 3;
    pd.RTVFormats[0] = kSceneFormat;
    pd.RTVFormats[1] = DXGI_FORMAT_R32_FLOAT;
    pd.RTVFormats[2] = kMotionFormat;
    pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pd.SampleDesc.Count = 1;
    auto gvariant = [&](const D3D12_SHADER_BYTECODE& vs, const D3D12_SHADER_BYTECODE& ps, ComPtr<ID3D12PipelineState>* out) {   // without them there is no ray-traced light
        D3D12_GRAPHICS_PIPELINE_STATE_DESC g = pd;
        g.VS = vs; g.PS = ps;
        g.NumRenderTargets = 6;
        g.RTVFormats[3] = kAlbedoFormat; g.RTVFormats[4] = g.RTVFormats[5] = kNormalFormat;
        g.BlendState.RenderTarget[3].RenderTargetWriteMask = g.BlendState.RenderTarget[4].RenderTargetWriteMask = g.BlendState.RenderTarget[5].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(dev->CreateGraphicsPipelineState(&g, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())))) RLog("G-buffer PSO failed");
    };
    auto round = [&](int what, bool given, const D3D12_SHADER_BYTECODE& gps) {   // as pd, its triangles bent; without them things stay as they are
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC was = pd;
        pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
        if (what == 3) pd.HS = {g_shapeSkinHS, sizeof(g_shapeSkinHS)};
        else if (given) pd.HS = {g_shapeGivenHS, sizeof(g_shapeGivenHS)}; else pd.HS = {g_shapeSoftHS, sizeof(g_shapeSoftHS)};
        pd.DS = {g_shapeDS, sizeof(g_shapeDS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_roundPso[0][what])))) RLog("rounded shapes: PSO %d failed", what);
        gvariant(pd.VS, gps, &g_roundPso[1][what]);
        pd = was;
    };
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_pso)))) { RLog("world PSO failed"); return false; }
    gvariant({g_worldGVS, sizeof(g_worldGVS)}, {g_worldGPS, sizeof(g_worldGPS)}, &g_psoG);
    {   // the ground, its triangles bent
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC was = pd;
        pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
        pd.HS = {g_landHS, sizeof(g_landHS)}; pd.DS = {g_landDS, sizeof(g_landDS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_landPso[0])))) RLog("landscape: PSO failed");
        pd.HS = {g_landGHS, sizeof(g_landGHS)}; pd.DS = {g_landGDS, sizeof(g_landGDS)};
        gvariant({g_worldGVS, sizeof(g_worldGVS)}, {g_landGPS, sizeof(g_landGPS)}, &g_landPso[1]);
        pd = was;
    }
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    D3D12_INPUT_ELEMENT_DESC vil[] = {   // MeshVertex
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    pd.InputLayout = {vil, (UINT)(sizeof(vil) / sizeof(vil[0]))};
    pd.VS = {g_clutterVS, sizeof(g_clutterVS)};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_clutterPso)))) { RLog("clutter PSO failed"); return false; }
    gvariant({g_clutterGVS, sizeof(g_clutterGVS)}, {g_worldGPS, sizeof(g_worldGPS)}, &g_clutterPsoG);
    {
        const D3D12_SHADER_BYTECODE ps = pd.PS;
        pd.VS = {g_floorVS, sizeof(g_floorVS)}; pd.PS = {g_floorPS, sizeof(g_floorPS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_floorPso)))) RLog("forest floor PSO failed");   // the rest works without it
        gvariant({g_floorGVS, sizeof(g_floorGVS)}, {g_floorGPS, sizeof(g_floorGPS)}, &g_floorPsoG);
        pd.PS = ps;
    }
    pd.VS = {g_firVS, sizeof(g_firVS)};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_firPso)))) { RLog("fir PSO failed"); return false; }
    gvariant({g_firGVS, sizeof(g_firGVS)}, {g_worldGPS, sizeof(g_worldGPS)}, &g_firPsoG);
    pd.VS = {g_vobVS, sizeof(g_vobVS)};
    pd.PS = {g_vobPS, sizeof(g_vobPS)};
    pd.InputLayout = {vil, (UINT)(sizeof(vil) / sizeof(vil[0]))};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_vobPso)))) { RLog("vob PSO failed"); return false; }
    gvariant(pd.VS, {g_vobGPS, sizeof(g_vobGPS)}, &g_vobPsoG);
    round(0, true, {g_vobGPS, sizeof(g_vobGPS)});
    {   // Phase 1E: fading objects (their depth first, then their nearest surface blended) and see-through parts
        D3D12_GRAPHICS_PIPELINE_STATE_DESC q = pd;
        q.BlendState.IndependentBlendEnable = TRUE;
        for (int i = 0; i < 3; ++i) q.BlendState.RenderTarget[i].RenderTargetWriteMask = 0;
        auto lit = [&](int i) {   // without them there is no ray-traced light
            if (!g_rayRoot) return;
            D3D12_GRAPHICS_PIPELINE_STATE_DESC g = q;
            g.pRootSignature = g_rayRoot.Get();
            g.VS = {g_vobRVS, sizeof(g_vobRVS)}; g.PS = {g_vobRPS, sizeof(g_vobRPS)};
            if (FAILED(dev->CreateGraphicsPipelineState(&g, IID_PPV_ARGS(&g_vobRayPso[i])))) RtRefuse("shaders for see-through things refused");
        };
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_vobDepthPso)))) { RLog("vob depth PSO failed"); return false; }
        lit(0);
        auto& rt = q.BlendState.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA; rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE; rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        q.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;   // as the engine: D3DCULL_CW
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_vobGlassPso)))) { RLog("vob glass PSO failed"); return false; }
        lit(3);
        q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
        q.BlendState.RenderTarget[1].RenderTargetWriteMask = q.BlendState.RenderTarget[2].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_vobFadePso)))) { RLog("vob fade PSO failed"); return false; }
        lit(1);
        q.BlendState.RenderTarget[1].RenderTargetWriteMask = q.BlendState.RenderTarget[2].RenderTargetWriteMask = 0;   // mostly gone: what the game draws behind it stays visible
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_vobFaintPso)))) { RLog("vob faint PSO failed"); return false; }
        lit(2);
    }
    {   // previews: the vob shaders into the 8-bit atlas only (its SV_Target1 depth output is unbound and dropped)
        D3D12_GRAPHICS_PIPELINE_STATE_DESC q = pd;
        q.NumRenderTargets = 1;
        q.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        q.RTVFormats[1] = q.RTVFormats[2] = DXGI_FORMAT_UNKNOWN;
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_previewPso)))) { RLog("preview PSO failed"); return false; }
        q.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;   // as the engine: D3DCULL_CW; the two sides of a letter lie in one plane
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_previewSolidPso)))) { RLog("solid preview PSO failed"); return false; }
        q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
        q.HS = {g_shapeGivenHS, sizeof(g_shapeGivenHS)};
        q.DS = {g_shapeDS, sizeof(g_shapeDS)};
        for (int solid = 1; solid >= 0; --solid) {
            if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_roundPso[0][4 + solid])))) RLog("rounded shapes: preview PSO %d failed", solid);
            g_roundPso[1][4 + solid] = g_roundPso[0][4 + solid];
            q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        }
    }
    pd.VS = {g_rigidVS, sizeof(g_rigidVS)};   // rigid node meshes and heads: MeshVertex, vobs' pixel shader
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_rigidPso)))) { RLog("rigid model PSO failed"); return false; }
    gvariant(pd.VS, {g_modelGPS, sizeof(g_modelGPS)}, &g_rigidPsoG);
    {   // the detailed version of a moving model: a second stream says which of the game's points it follows
        const D3D12_INPUT_LAYOUT_DESC was = pd.InputLayout;
        D3D12_INPUT_ELEMENT_DESC bil[] = {vil[0], vil[1], vil[2],
            {"BINDA", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}, {"BINDB", 0, DXGI_FORMAT_R16G16B16A16_UINT, 1, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"SHAREA", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 1, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}, {"SHAREB", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 1, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"REST", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
        static_assert(sizeof(HdBind) == 48, "the layout above");
        pd.InputLayout = {bil, (UINT)(sizeof(bil) / sizeof(bil[0]))};
        pd.VS = {g_boundVS, sizeof(g_boundVS)};
        if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_boundPso[0])))) { RLog("bound model PSO failed"); return false; }
        gvariant(pd.VS, {g_modelGPS, sizeof(g_modelGPS)}, &g_boundPso[1]);
        pd.InputLayout = was;
        pd.VS = {g_rigidVS, sizeof(g_rigidVS)};
    }
    round(1, true, {g_modelGPS, sizeof(g_modelGPS)});
    round(2, false, {g_modelGPS, sizeof(g_modelGPS)});
    D3D12_INPUT_ELEMENT_DESC sil[] = {   // SkinVertex
        {"LOCAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LOCAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LOCAL", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LOCAL", 3, DXGI_FORMAT_R32G32B32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LNRM", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LNRM", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 60, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LNRM", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, 72, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"LNRM", 3, DXGI_FORMAT_R32G32B32_FLOAT, 0, 84, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"WEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BONES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 112, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 116, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    pd.VS = {g_skinVS, sizeof(g_skinVS)};
    pd.InputLayout = {sil, (UINT)(sizeof(sil) / sizeof(sil[0]))};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_skinPso)))) { RLog("skin PSO failed"); return false; }
    gvariant(pd.VS, {g_modelGPS, sizeof(g_modelGPS)}, &g_skinPsoG);
    round(3, false, {g_modelGPS, sizeof(g_modelGPS)});
    pd.VS = {g_furVS, sizeof(g_furVS)};
    pd.InputLayout = {};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_furPso[0])))) RLog("fur PSO failed");
    gvariant(pd.VS, {g_modelGPS, sizeof(g_modelGPS)}, &g_furPso[1]);
    pd.VS = {g_hairVS, sizeof(g_hairVS)};
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_hairPso[0])))) RLog("hair PSO failed");
    gvariant(pd.VS, {g_modelGPS, sizeof(g_modelGPS)}, &g_hairPso[1]);

    {   // the sky: root constants only (SkyConstants), behind everything solid
        D3D12_ROOT_PARAMETER sp = {};
        sp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        sp.Constants.Num32BitValues = sizeof(SkyConstants) / 4;
        D3D12_ROOT_SIGNATURE_DESC srs = {1, &sp, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> sb, se;
        if (FAILED(D3D12SerializeRootSignature(&srs, D3D_ROOT_SIGNATURE_VERSION_1, &sb, &se)) ||
            FAILED(dev->CreateRootSignature(0, sb->GetBufferPointer(), sb->GetBufferSize(), IID_PPV_ARGS(&g_skyRoot)))) {
            RLog("sky root signature failed");
            return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
        q.pRootSignature = g_skyRoot.Get();
        q.VS = {g_skyVS, sizeof(g_skyVS)};
        q.PS = {g_skyPS, sizeof(g_skyPS)};
        q.BlendState.IndependentBlendEnable = TRUE;
        q.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;   // the depth target keeps its 1
        q.SampleMask = UINT_MAX;
        q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        q.DepthStencilState.DepthEnable = TRUE;
        q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        q.NumRenderTargets = 3;
        q.RTVFormats[0] = kSceneFormat;
        q.RTVFormats[1] = DXGI_FORMAT_R32_FLOAT;
        q.RTVFormats[2] = kMotionFormat;
        q.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        q.SampleDesc.Count = 1;
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_skyPso)))) { RLog("sky PSO failed"); return false; }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC m = q;   // Phase 1F: the same sky onto a small map, for the water
        m.PS = {g_skyMapPS, sizeof(g_skyMapPS)};
        m.DepthStencilState = {};
        m.DSVFormat = DXGI_FORMAT_UNKNOWN;
        m.NumRenderTargets = 1;
        m.RTVFormats[1] = m.RTVFormats[2] = DXGI_FORMAT_UNKNOWN;
        if (FAILED(dev->CreateGraphicsPipelineState(&m, IID_PPV_ARGS(&g_skyMapPso)))) { RLog("sky map PSO failed"); return false; }
    }
    if (!MotionSetup()) { RLog("motion setup failed"); return false; }
    if (!FliesSetup(kSceneFormat)) RLog("no fireflies: setup failed");
    if (!RainSetup(kSceneFormat)) RLog("rain setup failed - no rain");   // the rest works without it
    if (!EffectsSetup(kSceneFormat)) RLog("effects setup failed - no particles");
    {   // post pass: root constants, t0 = scene, t1 = glow, t2 = depth, t4 = with the water; colour and depth at the output size
        D3D12_DESCRIPTOR_RANGE r = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0};
        D3D12_ROOT_PARAMETER pp[2] = {};
        pp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        pp[0].Constants.Num32BitValues = 6;
        pp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        pp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        pp[1].DescriptorTable = {1, &r};
        pp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        r.NumDescriptors = 5;   // the scene, the glow, the depth, the scene as drawn, the depth with the water
        D3D12_STATIC_SAMPLER_DESC gs = {};
        gs.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        gs.AddressU = gs.AddressV = gs.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        gs.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC prs = {2, pp, 1, &gs, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> pb, pe;
        if (FAILED(D3D12SerializeRootSignature(&prs, D3D_ROOT_SIGNATURE_VERSION_1, &pb, &pe)) ||
            FAILED(dev->CreateRootSignature(0, pb->GetBufferPointer(), pb->GetBufferSize(), IID_PPV_ARGS(&g_postRoot)))) {
            RLog("post root signature failed");
            return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
        q.pRootSignature = g_postRoot.Get();
        q.VS = {g_postVS, sizeof(g_postVS)};
        q.PS = {g_postPS, sizeof(g_postPS)};
        q.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        q.SampleMask = UINT_MAX;
        q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        q.BlendState.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        q.BlendState.IndependentBlendEnable = TRUE;
        q.NumRenderTargets = 2;
        q.RTVFormats[1] = DXGI_FORMAT_R32_FLOAT;
        q.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        q.SampleDesc.Count = 1;
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_postPso)))) { RLog("post PSO failed"); return false; }
        q.PS = {g_averagePS, sizeof(g_averagePS)};
        q.NumRenderTargets = 1;
        q.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
        if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_averagePso)))) { RLog("average PSO failed"); return false; }
        D3D12_DESCRIPTOR_HEAP_DESC ph = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 10, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if (FAILED(dev->CreateDescriptorHeap(&ph, IID_PPV_ARGS(&g_postHeap)))) { RLog("post heap failed"); return false; }
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSrvSlots + kRtSlots, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    D3D12_DESCRIPTOR_HEAP_DESC rh = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 13};
    D3D12_DESCRIPTOR_HEAP_DESC dh = {D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2};
    if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_srvHeap))) || FAILED(dev->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&g_rtvHeap))) ||
        FAILED(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&g_dsvHeap)))) { RLog("descriptor heaps failed"); return false; }
    g_srvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g_rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < kFrames; ++i)
        if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_alloc[i])))) return false;
    if (FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_alloc[0].Get(), nullptr, IID_PPV_ARGS(&g_cl)))) return false;
    g_cl->Close();
    {
        const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kSkyMapW, kSkyMapH, 1, 1, kSceneFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g_skyMap)))) return false;
        dev->CreateRenderTargetView(g_skyMap.Get(), nullptr, Rtv(4));
        dev->CreateShaderResourceView(g_skyMap.Get(), nullptr, SrvCpu(kSrvSlots - 3));
    }
    if (!WaterSetup(kSceneFormat, SrvCpu(kSrvSlots - 4))) { RLog("water setup failed"); return false; }
    g_lightCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)kLightCB * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_lightCB || FAILED(g_lightCB->Map(0, nullptr, (void**)&g_lightCpu))) { RLog("light constant buffer failed"); return false; }
    g_pointLights = Buffer(D3D12_HEAP_TYPE_UPLOAD, 4ull * kLightWords * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_pointLights || FAILED(g_pointLights->Map(0, nullptr, (void**)&g_pointCpu))) { RLog("point light buffer failed"); return false; }
    {
        std::vector<MeshVertex> fv; std::vector<uint16_t> fi;
        for (uint32_t k = 0; k < FLOOR_FLIES; ++k) {
            const FloorMesh m = FloorMeshOf(k);
            g_floorPart[k] = {(uint32_t)fi.size(), (uint32_t)m.i.size(), (int32_t)fv.size(), m.height};
            fv.insert(fv.end(), m.v.begin(), m.v.end()); fi.insert(fi.end(), m.i.begin(), m.i.end());
        }
        const size_t vb = fv.size() * sizeof(MeshVertex), ib = fi.size() * 2;
        uint8_t* to = nullptr;
        g_floorMesh = Buffer(D3D12_HEAP_TYPE_UPLOAD, vb + ib, D3D12_RESOURCE_STATE_GENERIC_READ);   // 100 KB: read where it is
        g_floorBuf = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)sizeof(FloorInstance) * kFloorMax * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
        g_floorCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, 256ull * FLOOR_KINDS * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (!g_floorMesh || !g_floorBuf || !g_floorCB || FAILED(g_floorMesh->Map(0, nullptr, (void**)&to)) || FAILED(g_floorBuf->Map(0, nullptr, (void**)&g_floorCpu)) ||
            FAILED(g_floorCB->Map(0, nullptr, (void**)&g_floorCbCpu))) { RLog("forest floor buffers failed"); return false; }
        memcpy(to, fv.data(), vb); memcpy(to + vb, fi.data(), ib);
        g_floorMesh->Unmap(0, nullptr);
        g_floorVb = {g_floorMesh->GetGPUVirtualAddress(), (UINT)vb, sizeof(MeshVertex)};
        g_floorIb = {g_floorMesh->GetGPUVirtualAddress() + vb, (UINT)ib, DXGI_FORMAT_R16_UINT};
    }
    g_clutterBuf = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)sizeof(ClutterInstance) * kClutterMax * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    g_clutterCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, 256ull * 4 * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_clutterBuf || !g_clutterCB || FAILED(g_clutterBuf->Map(0, nullptr, (void**)&g_clutterCpu)) ||
        FAILED(g_clutterCB->Map(0, nullptr, (void**)&g_clutterCbCpu))) { RLog("clutter buffers failed"); return false; }
    g_vobCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)kVobStride * kG2MaxInstances * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_vobCB || FAILED(g_vobCB->Map(0, nullptr, (void**)&g_vobCpu))) { RLog("vob constant buffer failed"); return false; }
    g_previewCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)kVobStride * kG2MaxPreviews * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_previewCB || FAILED(g_previewCB->Map(0, nullptr, (void**)&g_previewCpu))) { RLog("preview constant buffer failed"); return false; }
    g_modelCB = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)kVobStride * kModelSlots * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    g_nodeBuf = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)48 * kG2MaxNodes * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    g_morphBuf = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)12 * kG2MaxMorphVerts * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!g_modelCB || !g_nodeBuf || !g_morphBuf || FAILED(g_modelCB->Map(0, nullptr, (void**)&g_modelCpu)) ||
        FAILED(g_nodeBuf->Map(0, nullptr, (void**)&g_nodeCpu)) || FAILED(g_morphBuf->Map(0, nullptr, (void**)&g_morphCpu))) {
        RLog("model buffers failed");
        return false;
    }

    // slot 0: a white 1x1 texture (untextured materials, missing textures)
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = {};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = 1; td.Height = 1; td.DepthOrArraySize = 1; td.MipLevels = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_white)))) return false;
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, 256, D3D12_RESOURCE_STATE_GENERIC_READ);
    uint32_t* p = nullptr;
    up->Map(0, nullptr, (void**)&p);
    *p = 0xFFFFFFFF;
    up->Unmap(0, nullptr);
    Begin();
    D3D12_TEXTURE_COPY_LOCATION src = {up.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, dst = {g_white.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, 1, 1, 1, 256};
    g_cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Barrier(g_white.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    Submit();
    WaitIdle();
    dev->CreateShaderResourceView(g_white.Get(), nullptr, SrvCpu(0));
    g_ready = true;
    return true;
}

ComPtr<ID3D12Resource> OpenByName(const wchar_t* name) {
    HANDLE h = nullptr;
    if (FAILED(Device()->OpenSharedHandleByName(name, GENERIC_ALL, &h))) return nullptr;
    ComPtr<ID3D12Resource> r;
    HRESULT hr = Device()->OpenSharedHandle(h, IID_PPV_ARGS(&r));
    CloseHandle(h);
    return SUCCEEDED(hr) ? r : nullptr;
}

// Session DM-3: textured polygons drawn white (blue at night). A texture drawn white for 2000 draws is logged once.
std::unordered_map<uint32_t, uint32_t> g_missing;
void NoteMissing(uint32_t id, const char* what) {
    uint32_t& n = g_missing[id];
    if (++n == 2000) RLog("texture %08X: drawn white (%s) - never received", id, what);
}
UINT SlotOf(uint32_t id) {
    if (!id) return 0;
    auto it = g_tex.find(id);
    return it == g_tex.end() ? 0 : it->second.slot;
}

// What is drawn of a texture: the pack's enlarged one with its bits for the shader, or the game's own.
HdTexDraw DrawTex(uint32_t id, float away) {
    auto it = id ? g_tex.find(id) : g_tex.end();
    if (it == g_tex.end()) return {0, 0};
    const HdTexDraw d = HdTexUse(it->second.hd, it->second.w, away);
    return d.slot ? d : HdTexDraw{it->second.slot, 0};
}

DXGI_FORMAT DxgiOf(uint32_t fmt, UINT* blockBytes) {
    switch (fmt) {
        case G2TEX_BC1: *blockBytes = 8; return DXGI_FORMAT_BC1_UNORM;
        case G2TEX_BC2: *blockBytes = 16; return DXGI_FORMAT_BC2_UNORM;
        case G2TEX_BC3: *blockBytes = 16; return DXGI_FORMAT_BC3_UNORM;
        case G2TEX_BGRA8: *blockBytes = 0; return DXGI_FORMAT_B8G8R8A8_UNORM;
        default: return DXGI_FORMAT_UNKNOWN;
    }
}

// True if any texel of the top level has alpha below 0.5. The engine alpha-tests such textures; the material's
// "has alpha" flag is not reliable for that (tree cards whose flag is clear drew their transparent texels black).
bool HasCutout(const TexRecord& r, const uint8_t* t) {
    const uint32_t bw = (r.w + 3) / 4, bh = (r.h + 3) / 4;
    switch (r.fmt) {
        case G2TEX_BGRA8:
            for (size_t i = 0; i < (size_t)r.w * r.h; ++i) if (t[i * 4 + 3] < 128) return true;
            return false;
        case G2TEX_BC1:   // 3-colour blocks (c0 <= c1): index 3 is transparent
            for (size_t b = 0; b < (size_t)bw * bh; ++b, t += 8) {
                const uint16_t c0 = (uint16_t)(t[0] | t[1] << 8), c1 = (uint16_t)(t[2] | t[3] << 8);
                if (c0 > c1) continue;
                const uint32_t idx = (uint32_t)t[4] | (uint32_t)t[5] << 8 | (uint32_t)t[6] << 16 | (uint32_t)t[7] << 24;
                for (int k = 0; k < 16; ++k) if (((idx >> (2 * k)) & 3) == 3) return true;
            }
            return false;
        case G2TEX_BC2:   // explicit 4-bit alpha
            for (size_t b = 0; b < (size_t)bw * bh; ++b, t += 16)
                for (int k = 0; k < 8; ++k) if ((t[k] & 0x0F) < 8 || (t[k] >> 4) < 8) return true;
            return false;
        case G2TEX_BC3:   // interpolated alpha
            for (size_t b = 0; b < (size_t)bw * bh; ++b, t += 16) {
                int pal[8] = {t[0], t[1]};
                if (t[0] > t[1]) for (int k = 1; k < 7; ++k) pal[k + 1] = ((7 - k) * t[0] + k * t[1]) / 7;
                else { for (int k = 1; k < 5; ++k) pal[k + 1] = ((5 - k) * t[0] + k * t[1]) / 5; pal[6] = 0; pal[7] = 255; }
                uint64_t idx = 0;
                for (int k = 0; k < 6; ++k) idx |= (uint64_t)t[2 + k] << (8 * k);
                for (int k = 0; k < 16; ++k) if (pal[(idx >> (3 * k)) & 7] < 128) return true;
            }
            return false;
    }
    return false;
}

bool TexCutout(uint32_t id) {
    auto it = g_tex.find(id);
    return it != g_tex.end() && it->second.cutout;
}

// Creates the texture of one record, recording its upload into g_cl. The upload buffer goes to `keep`.
int FaceOf(uint32_t nameId) {
    auto f = g_hair.faces.find(nameId);
    return f == g_hair.faces.end() ? -1 : f->second;
}
// Pictures that show plate or blades: g2render looks for the metal in them (vobs.hlsl). Not the ones with pale cloth beside it.
bool PolishedMetal(const char* name) {
    static const char* const k[] = {"ITMELEEBLADES", "ITMELEEORCWEAPONS", "ITFLAMEDBLADE", "PAL-HELM", "PAL-KETHELM", "PALADIN", "KETPALADIN", "ARMOR_SLD_H", "ARMOR_SLD_M",
                                    "DRGH_V1", "DRGH_V2", "HELMDRGH_V1", "DRAGENHUNTER_LOW", "ARMOR_THORUS", "ARMOR_CHAOS",
                                    "HD_IRON"};   // the pack's: shackles (tools/hd/shackle.py)
    for (const char* n : k) if (!strcmp(n, name)) return true;
    return false;
}
bool AddTexture(const TexRecord& r, const uint8_t* payload, std::vector<ComPtr<ID3D12Resource>>& keep) {
    UINT bb = 0;
    const DXGI_FORMAT f = DxgiOf(r.fmt, &bb);
    if (f == DXGI_FORMAT_UNKNOWN || !r.w || !r.h || !r.levels || r.levels > 16 || r.w > 16384 || r.h > 16384) return false;
    if (bb && ((r.w & 3) || (r.h & 3))) { RLog("texture %08X: %ux%u block-compressed, not a multiple of 4 - skipped", r.id, r.w, r.h); return false; }
    uint64_t expect = 0;
    for (uint32_t l = 0; l < r.levels; ++l) {
        const uint32_t lw = r.w >> l ? r.w >> l : 1, lh = r.h >> l ? r.h >> l : 1;
        expect += bb ? (uint64_t)((lw + 3) / 4) * bb * ((lh + 3) / 4) : (uint64_t)lw * lh * 4;
    }
    if (expect != r.bytes) { RLog("texture %08X: %u bytes, expected %llu - skipped", r.id, r.bytes, (unsigned long long)expect); return false; }
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = r.w; d.Height = r.h; d.DepthOrArraySize = 1; d.MipLevels = (UINT16)r.levels;
    d.Format = f; d.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> res;
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&res)))) return false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp[16];
    UINT rows[16];
    UINT64 rowBytes[16], total = 0;
    Device()->GetCopyableFootprints(&d, 0, r.levels, 0, fp, rows, rowBytes, &total);
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!up) return false;
    uint8_t* dst = nullptr;
    up->Map(0, nullptr, (void**)&dst);
    const uint8_t* src = payload;
    for (uint32_t l = 0; l < r.levels; ++l) {
        for (UINT y = 0; y < rows[l]; ++y) memcpy(dst + fp[l].Offset + (size_t)y * fp[l].Footprint.RowPitch, src + (size_t)y * rowBytes[l], (size_t)rowBytes[l]);
        src += (size_t)rows[l] * rowBytes[l];
    }
    up->Unmap(0, nullptr);
    for (uint32_t l = 0; l < r.levels; ++l) {
        D3D12_TEXTURE_COPY_LOCATION s = {up.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, t = {res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        s.PlacedFootprint = fp[l];
        t.SubresourceIndex = l;
        g_cl->CopyTextureRegion(&t, 0, 0, 0, &s, nullptr);
    }
    Barrier(res.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);   // the rays read them from other shaders
    keep.push_back(up);
    auto it = g_tex.find(r.id);
    UINT slot;
    if (it != g_tex.end()) slot = it->second.slot;
    else {
        if (!g_freeSlots.empty()) { slot = g_freeSlots.back(); g_freeSlots.pop_back(); }
        else if (g_nextSlot >= kSrvSlots - 6) { RLog("texture slots exhausted"); return false; }
        else slot = g_nextSlot++;
    }
    keep.push_back(it != g_tex.end() ? it->second.res : nullptr);   // the old texture lives until the GPU is idle
    Device()->CreateShaderResourceView(res.Get(), nullptr, SrvCpu(slot));
    const bool cutout = HasCutout(r, payload);
    if (it == g_tex.end() || it->second.cutout != cutout) RtTexturesChanged();
    char name[65] = {};
    memcpy(name, r.name, 64);
    for (char& c : name) if (c >= 'a' && c <= 'z') c -= 32;
    const uint32_t nameId = HdTexId(name);
    g_tex[r.id] = {res, slot, cutout, false, (r.id & 3) == 2 ? nullptr : HdTexFor(name), r.w, nameId, FaceOf(nameId), PolishedMetal(name), WebOf(r, payload)};
    return true;
}
}  // namespace

static bool g_refuseRays = false;
void RefuseRayTargets(bool on) { g_refuseRays = on; }
bool RaysReady() { return RtAvailable() && (!g_rw || g_gAlbedo); }
// Everything the scene is drawn into, at the render size; the shared targets keep the output size.
static bool SizeTargets(uint32_t w, uint32_t h) {
    if (g_scene && w == g_rw && h == g_rh) return true;
    WaitIdle();
    g_dsv.Reset(); g_scene.Reset(); g_sceneZ.Reset(); g_waterZ.Reset(); g_solidMotion.Reset(); g_reactive.Reset(); g_motionRT.Reset(); g_gAlbedo.Reset(); g_gNormal.Reset(); g_gBump.Reset();
    g_rw = g_rh = 0;
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    auto create = [&](DXGI_FORMAT format, bool depth, float clear, ComPtr<ID3D12Resource>* out, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_RENDER_TARGET) {
        d.Format = format; d.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv = {format};
        if (depth) { d.Format = DXGI_FORMAT_R32_TYPELESS; cv.DepthStencil.Depth = clear; }
        else for (float& c : cv.Color) c = clear;
        return SUCCEEDED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : state,
                                                           &cv, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
    };
    if (!create(DXGI_FORMAT_D32_FLOAT, true, 1, &g_dsv) || !create(DXGI_FORMAT_R32_FLOAT, false, 1, &g_sceneZ) || !create(kSceneFormat, false, 0, &g_scene) ||
        !create(kMotionFormat, false, kNoMotion, &g_solidMotion) || !create(kReactiveFormat, false, 0, &g_reactive) || !create(kMotionFormat, false, 0, &g_motionRT, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) ||
        !create(DXGI_FORMAT_R32_FLOAT, false, 1, &g_waterZ, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)) {
        RLog("scene targets %ux%u failed", w, h);
        g_dsv.Reset(); g_scene.Reset(); g_sceneZ.Reset(); g_waterZ.Reset(); g_solidMotion.Reset(); g_reactive.Reset(); g_motionRT.Reset();
        return false;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE post = g_postHeap->GetCPUDescriptorHandleForHeapStart(), glowView = post, depthView = post;
    glowView.ptr += g_srvInc; depthView.ptr += 2 * g_srvInc;
    Device()->CreateRenderTargetView(g_sceneZ.Get(), nullptr, Rtv(1));
    Device()->CreateRenderTargetView(g_scene.Get(), nullptr, Rtv(2));
    Device()->CreateRenderTargetView(g_solidMotion.Get(), nullptr, Rtv(6));
    Device()->CreateRenderTargetView(g_reactive.Get(), nullptr, Rtv(7));
    Device()->CreateRenderTargetView(g_motionRT.Get(), nullptr, Rtv(8));
    if (!g_refuseRays && g_psoG && g_clutterPsoG && g_vobPsoG && g_rigidPsoG && g_skinPsoG && RtSetup(g_srvHeap.Get(), kSrvSlots) && create(kAlbedoFormat, false, 0, &g_gAlbedo) && create(kNormalFormat, false, 0, &g_gNormal) && create(kNormalFormat, false, 0, &g_gBump)) {
        Device()->CreateRenderTargetView(g_gAlbedo.Get(), nullptr, Rtv(9));
        Device()->CreateRenderTargetView(g_gNormal.Get(), nullptr, Rtv(10));
        Device()->CreateRenderTargetView(g_gBump.Get(), nullptr, Rtv(11));
        if (!RtLightTargets(w, h, g_sceneZ.Get(), g_gNormal.Get(), g_gAlbedo.Get(), g_solidMotion.Get(), g_gBump.Get(), g_waterZ.Get())) g_gAlbedo.Reset();
    } else g_gAlbedo.Reset();
    const D3D12_DEPTH_STENCIL_VIEW_DESC zv = {DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D};
    Device()->CreateDepthStencilView(g_dsv.Get(), &zv, g_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    MotionTargets(g_solidMotion.Get(), g_sceneZ.Get(), g_dsv.Get());
    Device()->CreateShaderResourceView(g_scene.Get(), nullptr, post);
    Device()->CreateShaderResourceView(g_sceneZ.Get(), nullptr, depthView);
    depthView.ptr += g_srvInc;
    Device()->CreateShaderResourceView(g_scene.Get(), nullptr, depthView);
    depthView.ptr += g_srvInc;
    Device()->CreateShaderResourceView(g_waterZ.Get(), nullptr, depthView);
    depthView.ptr += 3 * g_srvInc;   // the same behind the upscaled picture ([5])
    Device()->CreateShaderResourceView(g_sceneZ.Get(), nullptr, depthView);
    depthView.ptr += g_srvInc;
    Device()->CreateShaderResourceView(g_scene.Get(), nullptr, depthView);
    depthView.ptr += g_srvInc;
    Device()->CreateShaderResourceView(g_waterZ.Get(), nullptr, depthView);
    Device()->CreateShaderResourceView(g_sceneZ.Get(), nullptr, SrvCpu(kSrvSlots - 1));
    Device()->CreateShaderResourceView(g_waterZ.Get(), nullptr, SrvCpu(kSrvSlots - 6));
    D3D12_SHADER_RESOURCE_VIEW_DESC nv = {kSceneFormat, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    nv.Texture2D.MipLevels = 1;
    Device()->CreateShaderResourceView(nullptr, &nv, glowView);
    D3D12_CPU_DESCRIPTOR_HANDLE glowView2 = glowView;
    glowView2.ptr += 5 * g_srvInc;
    Device()->CreateShaderResourceView(nullptr, &nv, glowView2);
    if (!EffectsTargets(w, h, glowView, glowView2)) RLog("glow target failed - no particles");
    if (!WaterTargets(w, h, SrvCpu(kSrvSlots - 2))) RLog("water target failed - no water");
    g_rw = w; g_rh = h;
    RLog("scene drawn at %ux%u", w, h);
    return true;
}
static uint32_t Scaled(uint32_t size, float scale) {   // a third at least; 0, more than 1 or not a number: the full size
    if (!(scale > 0 && scale < 1)) return size;
    const uint32_t v = (uint32_t)lroundf(size * (scale < 1 / 3.0f ? 1 / 3.0f : scale));
    return v ? v : 1;
}

bool OpenTargets(uint32_t pid, uint32_t gen, uint32_t w, uint32_t h) {
    if (!Setup()) return false;
    WaitIdle();
    g_final.Reset(); g_between.Reset(); g_cut = true;
    g_color.Reset(); g_depthRT.Reset(); g_dsv.Reset(); g_scene.Reset(); g_sceneZ.Reset(); g_waterZ.Reset(); g_solidMotion.Reset(); g_reactive.Reset(); g_motionRT.Reset(); g_preview.Reset(); g_previewFine.Reset(); g_previewDsv.Reset();
    g_w = g_h = 0;
    wchar_t n[96];
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_color", (unsigned long)pid, gen);
    g_color = OpenByName(n);
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_depth", (unsigned long)pid, gen);
    g_depthRT = OpenByName(n);
    if (!g_color || !g_depthRT) { RLog("cannot open targets of generation %u", gen); g_color.Reset(); g_depthRT.Reset(); return false; }
    D3D12_RESOURCE_DESC cd = g_color->GetDesc(), dd = g_depthRT->GetDesc();
    if (cd.Width != w || cd.Height != h || dd.Width != w || dd.Height != h) {
        RLog("targets of generation %u are %llux%u, expected %ux%u", gen, (unsigned long long)cd.Width, cd.Height, w, h);
        g_color.Reset(); g_depthRT.Reset();
        return false;
    }
    if (!SizeTargets(w, h)) { g_color.Reset(); g_depthRT.Reset(); return false; }
    Device()->CreateRenderTargetView(g_color.Get(), nullptr, Rtv(0));
    Device()->CreateRenderTargetView(g_depthRT.Get(), nullptr, Rtv(5));
    g_w = w; g_h = h;
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_final", (unsigned long)pid, gen);   // optional: without them no frame generation
    g_final = OpenByName(n);
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_between", (unsigned long)pid, gen);
    g_between = OpenByName(n);
    auto fits = [&](const ComPtr<ID3D12Resource>& r) { return r && r->GetDesc().Width == w && r->GetDesc().Height == h; };
    if (!fits(g_final) || !fits(g_between)) { g_final.Reset(); g_between.Reset(); }
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_preview", (unsigned long)pid, gen);   // optional: without it no previews
    g_preview = OpenByName(n);
    if (g_preview) {
        const D3D12_RESOURCE_DESC pd = g_preview->GetDesc();
        const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        D3D12_CLEAR_VALUE cv = {DXGI_FORMAT_D32_FLOAT};
        cv.DepthStencil.Depth = 1.0f;
        D3D12_RESOURCE_DESC d = {};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1;
        d.Width = d.Height = kG2PreviewCell * kPreviewFine;
        D3D12_RESOURCE_DESC fd = d;
        fd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; fd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const D3D12_CLEAR_VALUE none = {DXGI_FORMAT_R8G8B8A8_UNORM};
        d.Format = DXGI_FORMAT_D32_FLOAT; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (pd.Width != kG2PreviewAtlas || pd.Height != kG2PreviewAtlas || pd.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
            FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &fd, D3D12_RESOURCE_STATE_RENDER_TARGET, &none, IID_PPV_ARGS(&g_previewFine))) ||
            FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv, IID_PPV_ARGS(&g_previewDsv)))) {
            RLog("preview atlas of generation %u unusable", gen);
            g_preview.Reset();
        } else {
            Device()->CreateRenderTargetView(g_preview.Get(), nullptr, Rtv(3));
            Device()->CreateRenderTargetView(g_previewFine.Get(), nullptr, Rtv(12));
            Device()->CreateShaderResourceView(g_previewFine.Get(), nullptr, SrvCpu(kSrvSlots - 5));
            auto dsv = g_dsvHeap->GetCPUDescriptorHandleForHeapStart();
            dsv.ptr += Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            Device()->CreateDepthStencilView(g_previewDsv.Get(), nullptr, dsv);
        }
    }
    RLog("targets: generation %u, %ux%u%s", gen, w, h, g_preview ? ", preview atlas" : "");
    return true;
}

bool OpenFence(uint32_t pid) {
    if (!Device()) return false;
    wchar_t n[64];
    swprintf(n, 64, L"Local\\g2r_%lu_fence", (unsigned long)pid);
    HANDLE h = nullptr;
    if (FAILED(Device()->OpenSharedHandleByName(n, GENERIC_ALL, &h))) { RLog("cannot open the shared fence"); return false; }
    HRESULT hr = Device()->OpenSharedHandle(h, IID_PPV_ARGS(&g_shared));
    CloseHandle(h);
    return SUCCEEDED(hr);
}
bool HasFence() { return g_shared != nullptr; }
uint64_t g_lastSignal = 0;
uint64_t LastSignal() { return g_lastSignal; }
uint64_t SharedFenceCompleted() { return g_shared ? g_shared->GetCompletedValue() : 0; }
uint32_t TargetWidth() { return g_w; }
uint32_t RenderWidth() { return g_rw; }
uint32_t RenderHeight() { return g_rh; }
uint32_t TargetHeight() { return g_h; }
uint32_t LoadedWorldSeq() { return g_worldSeq; }
bool HasTexture(uint32_t id) { return g_tex.count(id) != 0; }
uint32_t TextureSlotsInUse() { return (uint32_t)g_tex.size(); }

constexpr float kCube = 1000;
// own, away: vertices from number `own` on are `away` places farther in the level's vertex buffer than in v
void LandNewLevel(const WorldVertex* v, uint32_t nv, const uint32_t* ix, uint32_t ni, const std::vector<WorldGroup>& groups, uint32_t own = ~0u, uint32_t away = 0) {   // with the graphics card idle
    if (g_land.work.valid()) g_land.work.wait();
    g_land = {};
    std::vector<bool> land(ni / 3, false);
    bool any = false;
    for (const WorldGroup& g : groups) {
        const WorldMaterial& m = g_mats[g.matIndex];
        if (m.land != 1 || m.alphaMode != WORLD_OPAQUE || g.firstIndex % 3) continue;
        for (uint32_t t = g.firstIndex / 3; t < (g.firstIndex + g.indexCount) / 3 && t < land.size(); ++t) land[t] = any = true;
    }
    if (!any) return;
    g_land.work = std::async(std::launch::async, [v = std::vector<WorldVertex>(v, v + nv), ix = std::vector<uint32_t>(ix, ix + ni), land = std::move(land), groups, own, away, seq = g_worldSeq] {
        LandJob j;
        const auto t0 = std::chrono::steady_clock::now();
        const std::vector<LandTri> all = LandShape(v.data(), (uint32_t)v.size(), ix.data(), (uint32_t)ix.size(), land, &j.bent);
        j.worldSeq = seq;
        j.at.assign(groups.size(), {0, 0});
        for (size_t g = 0; g < groups.size() && !all.empty(); ++g) {
            const uint32_t a = groups[g].firstIndex / 3, b = a + groups[g].indexCount / 3;
            if (b > all.size() || a >= b || groups[g].firstIndex % 3 || !land[a]) continue;
            j.at[g].first = (uint32_t)j.c.cells.size();
            LandSplit(v.data(), ix.data(), groups[g].firstIndex, groups[g].indexCount, all, 3000, &j.c);
            j.at[g].second = (uint32_t)j.c.cells.size();
        }
        for (uint32_t& i : j.c.idx) if (i >= own) i += away;
        j.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return j;
    });
}
void LandFrame(ID3D12GraphicsCommandList* cl, bool on, float dt) {
    if (g_land.work.valid() && g_land.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        LandJob j = g_land.work.get();
        const uint64_t triBytes = j.c.tris.size() * sizeof(LandTri), bytes = triBytes + j.c.idx.size() * 4;
        uint8_t* p = nullptr;
        if (triBytes && j.worldSeq == g_worldSeq) {
            g_land.up = Buffer(D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_STATE_GENERIC_READ);
            g_land.buf = Buffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COPY_DEST);
            if (g_land.up && g_land.buf && SUCCEEDED(g_land.up->Map(0, nullptr, (void**)&p))) {
                memcpy(p, j.c.tris.data(), (size_t)triBytes);
                memcpy(p + triBytes, j.c.idx.data(), j.c.idx.size() * 4);
                g_land.up->Unmap(0, nullptr);
                cl->CopyBufferRegion(g_land.buf.Get(), 0, g_land.up.Get(), 0, bytes);
                Barrier(g_land.buf.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_INDEX_BUFFER);
                g_land.ibv = {g_land.buf->GetGPUVirtualAddress() + triBytes, (UINT)(j.c.idx.size() * 4), DXGI_FORMAT_R32_UINT};
                g_land.at = std::move(j.at);
                g_land.cells = std::move(j.c.cells);
                RLog("landscape: %zu triangles of ground in %zu cells, %zu of them bent, %u edges rounded, found in %.0f ms (%llu MB)", j.c.idx.size() / 3, g_land.cells.size(), j.c.tris.size(), j.bent, j.ms, (unsigned long long)(bytes >> 20));
            } else g_land.buf.Reset();
        }
    }
    g_land.share = on && g_land.buf ? (std::min)(1.0f, g_land.share + dt) : (std::max)(0.0f, g_land.share - dt);
}
void GroupsNewLevel(const WorldVertex* v, const uint32_t* ix) {
    g_groupAt.assign(g_groups.size(), {});
    g_groupAway.assign(g_groups.size(), -1);
    std::unordered_set<uint64_t> cubes;
    std::vector<std::array<float, 9>> open;              // large triangles are halved until they fit a cube
    for (size_t g = 0; g < g_groups.size(); ++g) {
        cubes.clear();
        for (uint32_t i = g_groups[g].firstIndex, end = i + g_groups[g].indexCount; i + 2 < end; i += 3) {
            std::array<float, 9> t;
            for (int k = 0; k < 3; ++k) memcpy(&t[k * 3], v[ix[i + k]].pos, 12);
            open.push_back(t);
            for (int tries = 0; !open.empty() && tries < 4096; ++tries) {
                t = open.back(); open.pop_back();
                int e = 0; float most = 0;
                for (int k = 0; k < 3; ++k) {
                    const float *a = &t[k * 3], *b = &t[(k + 1) % 3 * 3], d = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
                    if (d > most) { most = d; e = k; }
                }
                if (most > kCube * kCube) {
                    std::array<float, 9> u = t;
                    for (int c = 0; c < 3; ++c) t[(e + 1) % 3 * 3 + c] = u[e * 3 + c] = (u[e * 3 + c] + u[(e + 1) % 3 * 3 + c]) / 2;
                    open.push_back(t); open.push_back(u);
                    continue;
                }
                uint64_t key = 0; std::array<float, 3> at;
                for (int c = 0; c < 3; ++c) {
                    const float n = floorf((t[c] + t[3 + c] + t[6 + c]) / 3 / kCube);
                    key = key << 21 | ((uint64_t)(int64_t)n & 0x1FFFFF);
                    at[c] = (n + 0.5f) * kCube;
                }
                if (cubes.insert(key).second) g_groupAt[g].push_back(at);
            }
            open.clear();
        }
    }
}
// How near a group of the level comes to the camera.
float GroupAway(size_t g, const float cam[3]) {
    float& away = g_groupAway[g];
    if (away >= 0 && (g + g_frameNo) % 16) return away;
    float most = 1e18f;
    for (const auto& a : g_groupAt[g]) most = (std::min)(most, (a[0] - cam[0]) * (a[0] - cam[0]) + (a[1] - cam[1]) * (a[1] - cam[1]) + (a[2] - cam[2]) * (a[2] - cam[2]));
    return away = (std::max)(0.0f, sqrtf(most) - kCube * 0.87f);
}
// The triangles of a new level's trees. The graphics card is idle, g_groups and g_mats are the new ones.
void FirsNewLevel(const WorldVertex* v, uint32_t vtxCount, const uint32_t* idx, uint32_t idxCount) {
    FirsStop();
    if (!HdFiles() && g_hd.empty()) return;                  // no pack
    if (!std::any_of(g_mats.begin(), g_mats.end(), [](const WorldMaterial& m) { return m.treePart == WORLD_NEEDLES || m.treePart == WORLD_CROWN || m.treePart == WORLD_CROWN_SUNNY; })) return;
    for (const WorldGroup& g : CutGroups()) {
        const uint32_t part = g_mats[g.matIndex].treePart;
        if (part == WORLD_NO_TREE) continue;
        for (uint32_t i = g.firstIndex; i + 3 <= g.firstIndex + g.indexCount; i += 3) {
            TreeTri t = {};
            uint32_t c[3] = {};
            bool ok = true;
            for (int k = 0; k < 3; ++k) {
                if (idx[i + k] >= vtxCount) { ok = false; break; }
                const WorldVertex& w = v[idx[i + k]];
                memcpy(t.pos[k], w.pos, 12); memcpy(t.uv[k], w.uv, 8);
                t.tree = w.tree;
                for (int s = 0; s < 3; ++s) c[s] += w.color >> (8 * s) & 255;
            }
            if (!ok || !t.tree) continue;   // stumps, logs; everything when the game sways its trees itself
            t.first = i; t.part = part;
            t.color = 0xFF000000u | c[2] / 3 << 16 | c[1] / 3 << 8 | c[0] / 3;
            g_firs.tris.push_back(t);
        }
    }
    if (!g_firs.tris.empty()) g_firs.idx.assign(idx, idx + idxCount);
}

// What stands for the painted windows (tools/hd/paint.py, Mesh): the pane as it is on the wall, and the small room; the pack has the rest.
void PaintedMeshes(const uint8_t* region, size_t cap, const WorldHeader& h) {
    const uint64_t where = G2WindowsOffset(h);
    WorldWindowTable t;
    if (where > cap || cap - where < sizeof(t)) return;
    memcpy(&t, region + where, sizeof(t));
    if (t.magic != G2WINDOWS_MAGIC) return;
    for (uint32_t kind : {(uint32_t)WINDOW_PAINTED_RICH, (uint32_t)WINDOW_PAINTED_SHUT}) for (uint32_t room : {0u, (uint32_t)WINDOW_ROOM, (uint32_t)WINDOW_INDOORS, (uint32_t)(WINDOW_ROOM | WINDOW_INDOORS)}) {
        const uint32_t tex = t.picture[kind - WINDOW_PAINTED_RICH];
        if (!tex) continue;
        std::vector<MeshVertex> v;
        auto quad = [&](std::array<std::array<float, 3>, 4> p, std::array<float, 3> n, std::array<float, 4> uv) {   // uv: left, top, right, bottom in 512ths; p: from below left, around
            for (int k : {0, 1, 2, 0, 2, 3}) {
                MeshVertex x = {};
                memcpy(x.pos, p[k].data(), 12); memcpy(x.nrm, n.data(), 12);
                x.uv[0] = uv[k == 1 || k == 2 ? 2 : 0] / 512; x.uv[1] = uv[k >= 2 ? 1 : 3] / 512;
                v.push_back(x);
            }
        };
        const float a = G2PaintedHalf(kind, 0), b = G2PaintedHalf(kind, 1), w = a + 8, y = b + 8, z = 7, e = 87;
        const bool rich = kind == WINDOW_PAINTED_RICH;
        const std::array<float, 4> plaster = rich ? std::array<float, 4>{28, 100, 78, 300} : std::array<float, 4>{424, 100, 484, 300}, beam = {6, 40, 22, 480};
        if (room & WINDOW_ROOM) {
            quad({{{-w, -y, e}, {w, -y, e}, {w, y, e}, {-w, y, e}}}, {0, 0, -1}, plaster);
            quad({{{-w, -y, z}, {-w, -y, e}, {-w, y, e}, {-w, y, z}}}, {1, 0, 0}, plaster);
            quad({{{w, -y, z}, {w, -y, e}, {w, y, e}, {w, y, z}}}, {-1, 0, 0}, plaster);
            quad({{{-w, y, z}, {w, y, z}, {w, y, e}, {-w, y, e}}}, {0, -1, 0}, beam);
            quad({{{-w, -y, z}, {w, -y, z}, {w, -y, e}, {-w, -y, e}}}, {0, 1, 0}, beam);
            for (const std::array<float, 4>& r : {std::array<float, 4>{-w, -y, -a, y}, std::array<float, 4>{a, -y, w, y}, std::array<float, 4>{-a, b, a, y}, std::array<float, 4>{-a, -y, a, -b}})
                quad({{{r[0], r[1], z}, {r[2], r[1], z}, {r[2], r[3], z}, {r[0], r[3], z}}}, {0, 0, 1}, plaster);
        } else quad({{{a, -b, 6}, {a + 0.5f, -b, 6}, {a + 0.5f, b, 6}, {a, b, 6}}}, {0, 0, -1}, plaster);
        const uint32_t walls = (uint32_t)v.size();
        quad({{{-a, -b, -0.2f}, {a, -b, -0.2f}, {a, b, -0.2f}, {-a, b, -0.2f}}}, {0, 0, -1}, rich ? std::array<float, 4>{185, 112, 320, 305} : std::array<float, 4>{120, 94, 383, 322});
        const uint32_t n = (uint32_t)v.size();
        Mesh m = {};
        m.worldSeq = h.worldSeq; m.kind = MESH_STATIC;
        m.name = WindowModel(kind | room);
        m.vtxCount = m.idxCount = n;
        m.minY = -y; m.maxY = y;
        const uint64_t vb = n * sizeof(MeshVertex);
        m.buf = Buffer(D3D12_HEAP_TYPE_UPLOAD, vb + n * 4, D3D12_RESOURCE_STATE_GENERIC_READ);
        uint8_t* to = nullptr;
        if (!m.buf || FAILED(m.buf->Map(0, nullptr, (void**)&to))) continue;
        memcpy(to, v.data(), (size_t)vb);
        for (uint32_t i = 0; i < n; ++i) memcpy(to + vb + i * 4, &i, 4);
        m.buf->Unmap(0, nullptr);
        m.vbv = {m.buf->GetGPUVirtualAddress(), (UINT)vb, sizeof(MeshVertex)};
        m.ibv = {m.buf->GetGPUVirtualAddress() + vb, n * 4, DXGI_FORMAT_R32_UINT};
        m.subs = {{tex, WORLD_OPAQUE, 0, walls, 1.0f, 0.0f}, {tex, WORLD_OPAQUE, walls, n - walls, 1.0f, 0.0f}};
        g_meshes[kG2PaintedMesh + 2 * (kind | room)] = std::move(m);
    }
}
bool LoadWorld(const uint8_t* region, size_t cap) {
    if (!Setup() || cap < sizeof(WorldHeader)) return false;
    WorldHeader h;
    memcpy(&h, region, sizeof(h));
    if (h.magic != G2WORLD_MAGIC || h.worldSeq == 0) return false;
    if (h.worldSeq == g_worldSeq) return true;
    auto fits = [&](uint64_t off, uint64_t count, uint64_t size) { return off <= cap && count <= (cap - off) / size; };
    if (!fits(h.vtxOffset, h.vtxCount, sizeof(WorldVertex)) || !fits(h.idxOffset, h.idxCount, 4) ||
        !fits(h.matOffset, h.matCount, sizeof(WorldMaterial)) || !fits(h.groupOffset, h.groupCount, sizeof(WorldGroup)) ||
        !fits(h.treeOffset, h.treeCount, sizeof(WorldTree))) {
        RLog("world %u: offsets outside the region - not loaded", h.worldSeq);
        return false;
    }
    std::vector<WorldMaterial> mats(h.matCount);
    std::vector<WorldGroup> groups(h.groupCount);
    memcpy(mats.data(), region + h.matOffset, mats.size() * sizeof(WorldMaterial));
    memcpy(groups.data(), region + h.groupOffset, groups.size() * sizeof(WorldGroup));
    for (auto& g : groups)
        if (g.matIndex >= h.matCount || g.firstIndex > h.idxCount || g.indexCount > h.idxCount - g.firstIndex) {
            RLog("world %u: bad group - not loaded", h.worldSeq);
            return false;
        }
    const double t0 = (double)GetTickCount64();
    std::vector<WindowPlace> places;
    std::vector<Opening> openings = OpeningsOf(region, cap, h, &places);
    CutLevel cut, rays;
    if (!openings.empty()) {
        PairOpenings(openings.data(), (uint32_t)openings.size());
        std::vector<uint8_t> ground(groups.size(), 0);
        for (size_t g = 0; g < groups.size(); ++g) ground[g] = groups[g].matIndex < h.matCount && ((const WorldMaterial*)(region + h.matOffset))[groups[g].matIndex].land == 1 ? 1 : 0;
        CutOpenings((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, (const uint32_t*)(region + h.idxOffset), h.idxCount, groups.data(), h.groupCount, openings.data(), (uint32_t)openings.size(), &cut, true, ground.data());
        CutOpenings((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, (const uint32_t*)(region + h.idxOffset), h.idxCount, groups.data(), h.groupCount, openings.data(), (uint32_t)openings.size(), &rays, false, ground.data());
        RLog("world %u: %zu windows, %u wall triangles cut, %u openings lined, %.0f ms", h.worldSeq, openings.size(), cut.cut, cut.lined, (double)GetTickCount64() - t0);
        if (cut.spared || rays.spared) RLog("windows: %u and %u triangles of ground behind them were left whole", cut.spared, rays.spared);
        uint32_t in = 0, inner = 0, outer = 0;
        for (const WindowPlace& f : places) { in += f.indoors; inner += f.bare && f.toRoom; outer += f.bare && !f.toRoom; }
        RLog("world %u: %u windows are in rooms; %u get another one on the room's side, %u on the street's", h.worldSeq, in, inner, outer);
    }
    std::vector<Tower> towers = TowersIn((const WorldVertex*)(region + h.vtxOffset), h.vtxCount);
    const std::vector<Well> wells = towers.empty() ? std::vector<Well>() : WellsIn((const WorldVertex*)(region + h.vtxOffset), h.vtxCount);
    std::vector<uint8_t> leave(groups.size());
    if (!towers.empty()) {
        const double t1 = (double)GetTickCount64();
        for (size_t g = 0; g < groups.size(); ++g) leave[g] = mats[groups[g].matIndex].treePart != WORLD_NO_TREE || mats[groups[g].matIndex].fall ? 1 : groups[g].lmTexId ? 2 : 0;   // light pictures are in rooms alone
        const uint32_t* all = (const uint32_t*)(region + h.idxOffset);
        KeepForRooms((const WorldVertex*)(region + h.vtxOffset), std::vector<uint32_t>(all, all + h.idxCount), groups, leave, &towers, wells);   // of the level as it was, for all copies
        uint32_t added = 0;
        for (CutLevel* c : {&cut, &rays}) {
            if (c->groups.empty()) { c->groups = groups; c->idx.assign((const uint32_t*)(region + h.idxOffset), (const uint32_t*)(region + h.idxOffset) + h.idxCount); }
            added = RoundTowers((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, towers, leave, &c->vtx, &c->idx, &c->groups, wells);
        }
        RLog("world %u: %zu towers and %zu staircases rounded, %u triangles more, %.0f ms", h.worldSeq, towers.size(), wells.size(), added, (double)GetTickCount64() - t1);
    }
    std::vector<WorldGroup> landGroups;                  // the ground at a tower's foot goes along with it
    CutLevel plain;                                      // the level as it was, its walls whole, but for the towers
    if (!towers.empty()) {
        plain.idx.assign((const uint32_t*)(region + h.idxOffset), (const uint32_t*)(region + h.idxOffset) + h.idxCount);
        landGroups = groups;
        RoundTowers((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, towers, leave, &plain.vtx, &plain.idx, &landGroups, wells);
        plain.vtx.insert(plain.vtx.begin(), (const WorldVertex*)(region + h.vtxOffset), (const WorldVertex*)(region + h.vtxOffset) + h.vtxCount);
    }
    g_roundTowers = !towers.empty();
    uint32_t plainAway = 0;                              // where its own vertices are in the buffer: behind the two copies'
    if (!cut.groups.empty()) {
        for (WorldGroup& g : cut.groups) g.firstIndex += h.idxCount;
        for (WorldGroup& g : rays.groups) g.firstIndex += h.idxCount + (uint32_t)cut.idx.size();
        for (uint32_t& i : rays.idx) if (i >= h.vtxCount) i += (uint32_t)cut.vtx.size();
        cut.vtx.insert(cut.vtx.end(), rays.vtx.begin(), rays.vtx.end());
        cut.idx.insert(cut.idx.end(), rays.idx.begin(), rays.idx.end());
        plainAway = (uint32_t)cut.vtx.size();
        if (!plain.vtx.empty()) cut.vtx.insert(cut.vtx.end(), plain.vtx.begin() + h.vtxCount, plain.vtx.end());
    }
    const uint64_t ownVb = (uint64_t)h.vtxCount * sizeof(WorldVertex), ownIb = (uint64_t)h.idxCount * 4;
    const uint64_t vbBytes = ownVb + cut.vtx.size() * sizeof(WorldVertex), ibBytes = ownIb + cut.idx.size() * 4;
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, vbBytes + ibBytes, D3D12_RESOURCE_STATE_GENERIC_READ);
    auto vb = Buffer(D3D12_HEAP_TYPE_DEFAULT, vbBytes, D3D12_RESOURCE_STATE_COPY_DEST);
    auto ib = Buffer(D3D12_HEAP_TYPE_DEFAULT, ibBytes, D3D12_RESOURCE_STATE_COPY_DEST);
    const uint32_t treeCount = h.treeCount ? h.treeCount : 1;   // never empty: the shader's buffer must exist
    auto tb = Buffer(D3D12_HEAP_TYPE_UPLOAD, (uint64_t)treeCount * sizeof(WorldTree), D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!up || !vb || !ib || !tb) { RLog("world %u: buffer creation failed (%llu MB)", h.worldSeq, (unsigned long long)((vbBytes + ibBytes) >> 20)); return false; }
    uint8_t* p = nullptr;
    up->Map(0, nullptr, (void**)&p);
    memcpy(p, region + h.vtxOffset, (size_t)ownVb);
    if (!cut.vtx.empty()) memcpy(p + ownVb, cut.vtx.data(), cut.vtx.size() * sizeof(WorldVertex));
    memcpy(p + vbBytes, region + h.idxOffset, (size_t)ownIb);
    if (!cut.idx.empty()) memcpy(p + vbBytes + ownIb, cut.idx.data(), cut.idx.size() * 4);
    up->Unmap(0, nullptr);
    tb->Map(0, nullptr, (void**)&p);
    memset(p, 0, (size_t)treeCount * sizeof(WorldTree));
    memcpy(p, region + h.treeOffset, (size_t)h.treeCount * sizeof(WorldTree));
    tb->Unmap(0, nullptr);
    MemoryBarrier();
    if (((const volatile WorldHeader*)region)->worldSeq != h.worldSeq) { RLog("world %u changed while copying - retry", h.worldSeq); return false; }
    Begin();
    if (vbBytes) g_cl->CopyBufferRegion(vb.Get(), 0, up.Get(), 0, vbBytes);
    if (ibBytes) g_cl->CopyBufferRegion(ib.Get(), 0, up.Get(), vbBytes, ibBytes);
    Barrier(vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Barrier(ib.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Submit();
    WaitIdle();
    RtNewLevel();
    RtLightNewLevel();
    // the GPU is idle: meshes of other worlds go, then textures neither this world nor its meshes use
    for (auto it = g_meshes.begin(); it != g_meshes.end();) it = it->second.worldSeq == h.worldSeq ? std::next(it) : g_meshes.erase(it);
    std::unordered_set<uint32_t> used;
    for (auto& kv : g_meshes) for (auto& sb : kv.second.subs) if (sb.texId) used.insert(sb.texId);
    for (auto& m : mats) if (m.texId) used.insert(m.texId);
    for (auto& g : groups) if (g.lmTexId) used.insert(g.lmTexId);
    if (h.waterBodyCount && h.waterBodyOffset <= cap && h.waterBodyCount <= (cap - h.waterBodyOffset) / sizeof(WaterBody))
        for (uint32_t i = 0; i < h.waterBodyCount; ++i) used.insert(((const WaterBody*)(region + h.waterBodyOffset))[i].texId);
    PaintedMeshes(region, cap, h);
    size_t evicted = 0;
    for (auto it = g_tex.begin(); it != g_tex.end();) {
        if (used.count(it->first)) { ++it; continue; }
        if ((it->first & 3) == 2) { ++it; continue; }   // the pack's: for every level
        // an effect's texture (odd id) may have come for this very level just before it: gone at the next one if not sent again
        if ((it->first & 1) && !it->second.old) { it->second.old = true; ++it; continue; }
        g_freeSlots.push_back(it->second.slot);
        it = g_tex.erase(it);
        ++evicted;
    }
    if (evicted) RLog("world %u: %zu textures of the previous world released", h.worldSeq, evicted);
    g_vb = vb; g_ib = ib;
    g_trees = tb; g_treeCount = treeCount;
    g_vbv = {vb->GetGPUVirtualAddress(), (UINT)vbBytes, sizeof(WorldVertex)};
    g_ibv = {ib->GetGPUVirtualAddress(), (UINT)ibBytes, DXGI_FORMAT_R32_UINT};
    g_mats.swap(mats);
    g_groups.swap(groups);
    g_cutGroups.swap(cut.groups);
    g_rayGroups.swap(rays.groups);
    g_openings.swap(openings);
    g_windowPlaces.swap(places);
    g_ownIndices = h.idxCount;
    g_worldSeq = h.worldSeq;
    GroupsNewLevel((const WorldVertex*)(region + h.vtxOffset), (const uint32_t*)(region + h.idxOffset));
    if (g_cutGroups.empty()) FirsNewLevel((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, (const uint32_t*)(region + h.idxOffset), h.idxCount);
    else {                                              // trees are not cut: their corners are the level's own
        std::vector<uint32_t> all((const uint32_t*)(region + h.idxOffset), (const uint32_t*)(region + h.idxOffset) + h.idxCount);
        all.insert(all.end(), cut.idx.begin(), cut.idx.end());
        FirsNewLevel((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, all.data(), (uint32_t)all.size());
    }
    {
        std::vector<bool> ground(h.idxCount / 3, false), nature(h.idxCount / 3, false);
        for (const WorldGroup& g : g_groups) {
            const WorldMaterial& m = g_mats[g.matIndex];
            if (m.treePart == WORLD_NO_TREE && m.alphaMode == WORLD_OPAQUE) for (uint32_t t = g.firstIndex / 3; t < (g.firstIndex + g.indexCount) / 3; ++t) { ground[t] = true; nature[t] = m.land != 0; }
        }
        AirNewLevel(AirGroundOf((const WorldVertex*)(region + h.vtxOffset), (const uint32_t*)(region + h.idxOffset), h.idxCount, ground, &nature));
    }
    if (landGroups.empty()) LandNewLevel((const WorldVertex*)(region + h.vtxOffset), h.vtxCount, (const uint32_t*)(region + h.idxOffset), h.idxCount, g_groups);
    else LandNewLevel(plain.vtx.data(), (uint32_t)plain.vtx.size(), plain.idx.data(), (uint32_t)plain.idx.size(), landGroups, h.vtxCount, plainAway);
    // What grows on the ground stands on the drawn one
    const bool moved = !landGroups.empty();
    const WorldVertex* gv = moved ? plain.vtx.data() : (const WorldVertex*)(region + h.vtxOffset);
    const uint32_t* gi = moved ? plain.idx.data() : (const uint32_t*)(region + h.idxOffset);
    const uint32_t gvn = moved ? (uint32_t)plain.vtx.size() : h.vtxCount, gin = moved ? (uint32_t)plain.idx.size() : h.idxCount;
    const std::vector<WorldGroup>& gg = moved ? landGroups : g_groups;
    WaterLoad(region, cap);
    if (g_clutterJob.valid()) g_clutterJob.get();   // it reads the triangles that are replaced now
    ClutterBuild(gv, gvn, gi, gin, gg.data(), (uint32_t)gg.size(), g_mats.data(), h.worldSeq);
    if (g_floorJob.valid()) g_floorJob.get();
    FloorBuild(gv, gvn, gi, gin, gg.data(), (uint32_t)gg.size(), g_mats.data(), h.worldSeq);
    if (ClutterTriangles()) RLog("clutter: grass can grow on %u triangles", ClutterTriangles());
    RLog("world %u loaded: %u vertices, %u indices, %u materials, %u groups, %u swaying trees", h.worldSeq, h.vtxCount, h.idxCount, h.matCount, h.groupCount, g_treeCount - 1);
    return true;
}

void ConsumeTextures(uint8_t* region) {
    if (!Setup()) return;
    TexRingHeader* rh = (TexRingHeader*)region;
    const uint8_t* data = region + sizeof(TexRingHeader);
    const uint64_t cap = rh->cap;
    if (!cap) return;
    std::vector<ComPtr<ID3D12Resource>> keep;
    size_t done = 0;
    uint32_t added = 0;
    bool open = false;
    for (;;) {
        const uint64_t writePos = *(volatile uint64_t*)&rh->writePos;
        MemoryBarrier();
        uint64_t readPos = rh->readPos;
        if (readPos >= writePos || done >= kTexBytesPerCall) break;
        const uint64_t off = readPos % cap;
        if (cap - off < sizeof(TexRecord)) { rh->readPos = readPos + (cap - off); continue; }
        TexRecord r;
        memcpy(&r, data + off, sizeof(r));
        if (r.id == 0) { rh->readPos = readPos + (cap - off); continue; }
        const uint64_t size = G2TexRecordSize(r.bytes);
        if (size > cap - off) { RLog("texture ring: bad record - ring reset"); rh->readPos = writePos; break; }
        if (!open) { Begin(); open = true; }
        if (AddTexture(r, data + off + sizeof(r), keep)) ++added;
        done += (size_t)size;
        MemoryBarrier();
        rh->readPos = readPos + size;
    }
    if (open) {
        Submit();
        WaitIdle();   // descriptors of replaced textures may be in use by earlier frames; upload buffers die here
    }
    // one texture re-sent per frame (an animated texture) is counted, not logged each time
    static size_t lastTotal = 0;
    static uint32_t singles = 0;
    if (added == 1 && g_tex.size() == lastTotal) {
        if (++singles % 1000 == 0) RLog("textures: %u single re-sends so far (%zu total)", singles, g_tex.size());
    } else if (added) RLog("textures: %u added (%zu KB), %zu total", added, done >> 10, g_tex.size());
    lastTotal = g_tex.size();
}

// Phase 1E: grass around the camera, after the world (whose constants and light table it uses).
void DrawClutter(ID3D12GraphicsCommandList* cl, const FramePacket& p, Constants c) {
    if (!(p.clutterDensity > 0) || !(p.clutterRadius > 0) || ClutterWorld() != g_worldSeq || !ClutterTriangles()) return;
    const Mesh* mesh[4];
    uint32_t protos = 0;
    for (uint32_t id : p.clutterMesh) {
        auto it = id ? g_meshes.find(id) : g_meshes.end();
        if (it != g_meshes.end() && it->second.worldSeq == p.worldSeq && it->second.kind == MESH_STATIC) mesh[protos++] = &it->second;
    }
    if (!protos) return;
    float cam[3];   // the camera's place: -translation * transposed rotation (the view is rigid)
    for (int k = 0; k < 3; ++k) cam[k] = -(p.view[12] * p.view[k * 4] + p.view[13] * p.view[k * 4 + 1] + p.view[14] * p.view[k * 4 + 2]);
    const float dx = cam[0] - g_clutterKey.cam[0], dz = cam[2] - g_clutterKey.cam[2];
    const ClutterKey want = {{cam[0], cam[1], cam[2]}, p.clutterRadius, p.clutterDensity, protos, g_worldSeq};
    const bool changed = g_clutterKey.seq != want.seq || g_clutterKey.protos != protos || g_clutterKey.radius != want.radius ||
                         g_clutterKey.density != want.density;
    float moved2 = dx * dx + dz * dz;
    const bool stale = changed || moved2 > kClutterSlack * kClutterSlack;   // a new world, new settings, a teleport: wait for it
    if (g_clutterJob.valid() && (stale || g_clutterJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
        g_clutterNext.resize(g_clutterJob.get());
        g_clutter.swap(g_clutterNext);
        memcpy(g_clutterStart, g_clutterNextStart, sizeof(g_clutterStart));
        g_clutterKey = g_clutterNextKey;
        moved2 = (cam[0] - g_clutterKey.cam[0]) * (cam[0] - g_clutterKey.cam[0]) + (cam[2] - g_clutterKey.cam[2]) * (cam[2] - g_clutterKey.cam[2]);
    }
    if (stale || (moved2 > kClutterStep * kClutterStep && !g_clutterJob.valid())) {
        auto gather = [](ClutterKey k, std::vector<ClutterInstance>* to, uint32_t* start) {
            to->resize(kClutterMax);
            return ClutterGather(k.cam, k.radius, kClutterSlack, k.density, k.protos, to->data(), kClutterMax, start);
        };
        if (stale) {
            g_clutter.resize(gather(want, &g_clutter, g_clutterStart));
            g_clutterKey = want;
        } else {
            g_clutterNextKey = want;
            g_clutterJob = std::async(std::launch::async, gather, want, &g_clutterNext, g_clutterNextStart);
        }
    }
    const uint64_t slot = (uint64_t)g_fi * kClutterMax * sizeof(ClutterInstance);
    uint32_t start[5];
    const uint32_t seen = ClutterVisible(g_clutter.data(), g_clutterStart, p.view, p.proj, (ClutterInstance*)(g_clutterCpu + slot), start);
    static uint64_t frames = 0, sum = 0, all = 0;   // diagnostics
    sum += seen; all += g_clutter.size();
    if (++frames % 3600 == 0) {
        RLog("clutter: grass meshes per frame avg %llu in view of %llu gathered", (unsigned long long)(sum / 3600), (unsigned long long)(all / 3600));
        sum = all = 0;
    }
    if (!seen) return;
    cl->SetPipelineState((g_gbuffer ? g_clutterPsoG : g_clutterPso).Get());
    for (uint32_t k = 0; k < protos; ++k) {
        const uint32_t n = start[k + 1] - start[k];
        if (!n) continue;
        const Mesh& m = *mesh[k];
        const float cb[8] = {cam[0], cam[1], cam[2], p.clutterRadius, m.minY, m.maxY - m.minY, kClutterHeight, 0.1f};   // 10 cm at the tip
        const uint64_t at = ((uint64_t)g_fi * 4 + k) * 256;
        memcpy(g_clutterCbCpu + at, cb, sizeof(cb));
        cl->SetGraphicsRootConstantBufferView(6, g_clutterCB->GetGPUVirtualAddress() + at);
        cl->SetGraphicsRootShaderResourceView(5, g_clutterBuf->GetGPUVirtualAddress() + slot + (uint64_t)start[k] * sizeof(ClutterInstance));
        cl->IASetVertexBuffers(0, 1, &m.vbv);
        cl->IASetIndexBuffer(&m.ibv);
        for (const MeshSub& sb : m.subs) {
            const HdTexDraw td = {SlotOf(sb.texId), 0};   // the game's own: the enlarged one keeps its share of holes far away, and lawns turned into a carpet
            const UINT tex = td.slot;
            if (sb.texId && !tex) continue;            // its texture has not arrived: no white grass
            c.alphaTest = sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(sb.texId) ? 1 : 0;
            c.alphaTest |= td.bits;
            c.hasLightmap = 0;
            cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
            cl->SetGraphicsRootDescriptorTable(1, SrvGpu(tex));
            cl->DrawIndexedInstanced(sb.indexCount, n, sb.firstIndex, 0, 0);
        }
    }
}

// The forest floor, after the grass (whose constants and light table it uses).
void DrawFloor(ID3D12GraphicsCommandList* cl, const FramePacket& p, Constants c, const float cam[3]) {
    g_fliesSeen = 0;
    if (!(p.floor > 0) || FloorWorld() != g_worldSeq || !FloorTriangles() || !g_floorPso || (g_gbuffer && !g_floorPsoG)) return;
    const float dx = cam[0] - g_floor.cam[0], dz = cam[2] - g_floor.cam[2];
    float moved2 = dx * dx + dz * dz;
    const bool stale = g_floor.seq != g_worldSeq || g_floor.amount != p.floor || moved2 > kClutterSlack * kClutterSlack;
    if (g_floorJob.valid() && (stale || g_floorJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
        g_floorJob.get(); std::swap(g_floor, g_floorNext);
        moved2 = (cam[0] - g_floor.cam[0]) * (cam[0] - g_floor.cam[0]) + (cam[2] - g_floor.cam[2]) * (cam[2] - g_floor.cam[2]);
    }
    if (stale || (moved2 > kClutterStep * kClutterStep && !g_floorJob.valid())) {
        FloorSet& to = stale ? g_floor : g_floorNext;
        memcpy(to.cam, cam, sizeof(to.cam)); to.amount = p.floor; to.seq = g_worldSeq;
        auto gather = [](FloorSet* s) { s->at.resize(kFloorMax); s->at.resize(FloorGather(s->cam, kClutterSlack, s->amount, s->at.data(), kFloorMax, s->start)); };
        if (stale) gather(&to); else g_floorJob = std::async(std::launch::async, gather, &to);
    }
    const uint64_t slot = (uint64_t)g_fi * kFloorMax * sizeof(FloorInstance);
    uint32_t start[FLOOR_KINDS + 1];
    const uint32_t seen = FloorVisible(g_floor.at.data(), g_floor.start, p.view, p.proj, (FloorInstance*)(g_floorCpu + slot), start);
    static uint64_t frames = 0, sum = 0;
    sum += seen;
    if (++frames % 3600 == 0) { RLog("forest floor: plants per frame avg %llu in view, %zu gathered", (unsigned long long)(sum / 3600), g_floor.at.size()); sum = 0; }
    g_fliesSeen = start[FLOOR_FLIES + 1] - start[FLOOR_FLIES];
    g_fliesAt = g_floorBuf->GetGPUVirtualAddress() + slot + (uint64_t)start[FLOOR_FLIES] * sizeof(FloorInstance);
    if (!seen) return;
    cl->SetPipelineState((g_gbuffer ? g_floorPsoG : g_floorPso).Get());
    cl->IASetVertexBuffers(0, 1, &g_floorVb);
    cl->IASetIndexBuffer(&g_floorIb);
    c.alphaTest = 0; c.hasLightmap = 0;
    cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
    for (uint32_t k = 0; k < FLOOR_FLIES; ++k) {
        const uint32_t n = start[k + 1] - start[k];
        if (!n) continue;
        const FloorRule& r = FloorRuleOf(k);
        const float cb[8] = {cam[0], cam[1], cam[2], r.radius, r.full, g_floorPart[k].height, (float)k, r.wind * p.treeWind};
        const uint64_t at = ((uint64_t)g_fi * FLOOR_KINDS + k) * 256;
        memcpy(g_floorCbCpu + at, cb, sizeof(cb));
        cl->SetGraphicsRootConstantBufferView(6, g_floorCB->GetGPUVirtualAddress() + at);
        cl->SetGraphicsRootShaderResourceView(5, g_floorBuf->GetGPUVirtualAddress() + slot + (uint64_t)start[k] * sizeof(FloorInstance));
        cl->DrawIndexedInstanced(g_floorPart[k].indexCount, n, g_floorPart[k].firstIndex, g_floorPart[k].baseVertex, 0);
    }
}

void CameraOf(const FramePacket& p, float* cam) {   // the view is a rotation and a translation
    for (int k = 0; k < 3; ++k) cam[k] = -(p.view[12] * p.view[k * 4] + p.view[13] * p.view[k * 4 + 1] + p.view[14] * p.view[k * 4 + 2]);
}
// Phase 4B: the detailed model of a mesh, once it is there; asks for it.
uint32_t g_doorModels = 0;   // of kG2DoorModels: those in use with doors
HdGpu* HdOf(Mesh& m) {
    if (m.hd || m.name.empty()) return m.hd;
    auto it = g_hd.find(m.name);
    if (it == g_hd.end()) {
        if (!m.asked) { m.asked = true; HdWant(m.name.c_str()); }
        return nullptr;
    }
    if (it->second.info.origVtx != m.vtxCount || it->second.info.origIdx != m.idxCount) {
        RLog("high detail: %s was made from another model (%u vertices, here %u): not used", m.name.c_str(), it->second.info.origVtx, m.vtxCount);
        m.name.clear();
        return nullptr;
    }
    HdGpu& h = it->second;
    if (h.strands ? m.kind != MESH_MORPH_BASE : (m.kind == MESH_SKINNED) != h.lods.empty()) {
        RLog("high detail: %s was made for another kind of model: not used", m.name.c_str());
        m.name.clear();
        return nullptr;
    }
    if (m.kind == MESH_MORPH_BASE && std::any_of(h.lods.begin(), h.lods.end(), [](const Mesh& l) { return !l.bind.SizeInBytes; })) {
        RLog("high detail: %s was made for a still model: not used", m.name.c_str());
        m.name.clear();
        return nullptr;
    }
    for (int pass = 0; pass < 2; ++pass)      // parts in the game's materials: this level's
        for (size_t l = 0; l < h.lods.size(); ++l) for (size_t k = 0; k < h.game[l].size(); ++k) {
            const uint32_t part = h.game[l][k];
            if (!part) continue;
            if (part > m.subs.size()) {
                RLog("high detail: %s has no part %u here: not used", m.name.c_str(), part);
                m.name.clear();
                return nullptr;
            }
            if (!pass) continue;
            MeshSub& to = h.lods[l].subs[k];
            const MeshSub& from = m.subs[part - 1];
            to.texId = from.texId; to.alphaMode = from.alphaMode; to.opacity = from.opacity; to.shine = from.shine;
            if (part - 1 == PaneOf(m.name) && !g_cutGroups.empty()) { to.alphaMode = WORLD_BLEND; to.opacity = kGlass; to.shine = (std::max)(to.shine, 0.35f); }
        }
    for (int k = 0; k < 5; ++k)
        if (m.name == kG2DoorModels[k] && std::any_of(h.hinges.begin(), h.hinges.end(), [](const std::vector<HdHinge>& l) { return !l.empty(); })) g_doorModels |= 1u << k;
    return m.hd = &h;
}
// Phase 4D: bent edges are worked out on a thread of their own, a batch at a time.
struct RoundJob {
    uint32_t meshId, job, kind;
    std::vector<uint8_t> v; std::vector<uint32_t> ix; std::vector<bool> flat;
    std::vector<MeshSub> subs; std::vector<bool> subFlat;
    std::vector<uint8_t> out; float most = 0;
};
std::vector<RoundJob> g_roundWaiting;
std::future<std::vector<RoundJob>> g_roundWork;
uint32_t g_roundJobs = 0, g_roundNext = 0;   // the frame to look through the waiting ones again
void RoundFind(RoundJob& j) {
    const uint32_t ni = (uint32_t)j.ix.size();
    auto keep = [&](const void* p, size_t n) { j.out.assign((const uint8_t*)p, (const uint8_t*)p + n); };
    if (j.kind == MESH_STATIC) {
        const MeshVertex* v = (const MeshVertex*)j.v.data();
        std::vector<ShapeTri> s = RoundShape(v, (uint32_t)(j.v.size() / sizeof(MeshVertex)), j.ix.data(), ni, j.flat);
        if (!s.empty()) { ToFrame(s, v, j.ix.data(), &j.most); keep(s.data(), s.size() * sizeof(ShapeTri)); }
    } else if (j.kind == MESH_SKINNED) {
        const std::vector<SkinTri> s = RoundSkin((const SkinVertex*)j.v.data(), (uint32_t)(j.v.size() / sizeof(SkinVertex)), j.ix.data(), ni, j.flat);
        j.most = 3;
        if (!s.empty()) keep(s.data(), s.size() * sizeof(SkinTri));
    } else {
        const std::vector<uint32_t> s = SoftEdges((const MeshVertex*)j.v.data(), (uint32_t)(j.v.size() / sizeof(MeshVertex)), j.ix.data(), ni, j.flat);
        j.most = 3;                                      // about what a body's outline moves
        if (!s.empty()) keep(s.data(), s.size() * 4);
    }
    j.v = {}; j.ix = {}; j.flat = {};
}
// Which parts have holes shows only in their textures: a mesh waits for all of them.
bool RoundReady(const RoundJob& j) {
    for (const MeshSub& sb : j.subs) if (sb.alphaMode == WORLD_OPAQUE && sb.texId && !HasTexture(sb.texId)) return false;
    return true;
}
void RoundFrame(bool on, float dt) {
    g_roundShare = on ? (std::min)(1.0f, g_roundShare + dt * 2) : (std::max)(0.0f, g_roundShare - dt * 2);
    if (g_roundWork.valid() && g_roundWork.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        for (RoundJob& j : g_roundWork.get()) {
            auto it = g_meshes.find(j.meshId);
            if (j.out.empty() || it == g_meshes.end() || it->second.roundJob != j.job) continue;   // another mesh by now
            Mesh& m = it->second;
            m.round = Buffer(D3D12_HEAP_TYPE_UPLOAD, j.out.size(), D3D12_RESOURCE_STATE_GENERIC_READ);
            uint8_t* p = nullptr;
            if (!m.round || FAILED(m.round->Map(0, nullptr, (void**)&p))) { m.round.Reset(); continue; }
            memcpy(p, j.out.data(), j.out.size());
            m.round->Unmap(0, nullptr);
            m.roundMost = j.most; m.roundSince = g_now; m.roundFlat = std::move(j.subFlat);
        }
    }
    if (on && !g_roundWork.valid() && !g_roundWaiting.empty() && (int32_t)(g_frameNo - g_roundNext) >= 0) {
        std::vector<RoundJob> now;
        size_t kept = 0;
        for (size_t i = 0; i < g_roundWaiting.size(); ++i) {
            RoundJob& j = g_roundWaiting[i];
            const auto it = g_meshes.find(j.meshId);
            if (it == g_meshes.end() || it->second.roundJob != j.job) continue;   // gone or replaced
            if (now.size() < 64 && RoundReady(j)) {
                j.flat.assign(j.ix.size() / 3, false);
                for (const MeshSub& sb : j.subs) {
                    const bool flat = (j.kind == MESH_MORPH_BASE ? sb.alphaMode == WORLD_BLEND : sb.alphaMode != WORLD_OPAQUE || TexCutout(sb.texId)) || sb.firstIndex % 3;   // what moves by itself and has holes is a flag or a fin, not leaves
                    j.subFlat.push_back(flat);
                    if (flat) for (uint32_t t = sb.firstIndex / 3; t < (sb.firstIndex + sb.indexCount + 2) / 3 && t < j.flat.size(); ++t) j.flat[t] = true;
                }
                now.push_back(std::move(j));
            } else {
                if (kept != i) g_roundWaiting[kept] = std::move(j);
                ++kept;
            }
        }
        g_roundWaiting.resize(kept);
        if (now.empty()) g_roundNext = g_frameNo + 8;       // all of them wait for textures
        else
        g_roundWork = std::async(std::launch::async, [jobs = std::move(now)]() mutable { for (RoundJob& j : jobs) RoundFind(j); return std::move(jobs); });
    }
}
// How much of its bends a mesh shows, 0..31; 0 when they would not be seen from there. viewZ: its middle's, scale: of its size.
uint32_t RoundOf(const Mesh& m, float viewZ, float scale) {
    if (!m.round || g_roundShare <= 0) return 0;
    const float z = (std::max)(viewZ - m.roundSize * scale, 1.0f);
    if (m.roundMost * scale * (float)g_rh / z < 0.4f) return 0;
    return (uint32_t)((std::min)(g_roundShare, (float)((std::min)(1.0, (std::max)(0.0, (g_now - m.roundSince) * 2)))) * 31 + 0.5f);
}
void DrawMeshSub(ID3D12GraphicsCommandList* cl, const Mesh& m, const MeshSub& sb, uint32_t round, ID3D12PipelineState* plain, int what, ID3D12PipelineState** bound) {
    ID3D12PipelineState* const pso = round ? g_roundPso[g_gbuffer][what].Get() : plain;
    if (pso != *bound) { cl->SetPipelineState(pso); cl->IASetPrimitiveTopology(round ? D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); *bound = pso; }
    if (round) cl->SetGraphicsRootShaderResourceView(9, m.round->GetGPUVirtualAddress() + (uint64_t)(sb.firstIndex / 3) * (m.kind == MESH_STATIC ? sizeof(ShapeTri) : m.kind == MESH_SKINNED ? sizeof(SkinTri) : 4));
    cl->DrawIndexedInstanced(sb.indexCount, 1, sb.firstIndex, 0, 0);
}
// As it was when the shape was worked out, whatever its texture has become: its neighbours are bent or straight to fit.
bool RoundSub(const Mesh& m, const MeshSub& sb, int what) { const size_t i = &sb - m.subs.data(); return i < m.roundFlat.size() && !m.roundFlat[i] && g_roundPso[g_gbuffer][what]; }

struct HdParts { const Mesh* mesh[3]; uint32_t bits[3]; int n = 0; void Add(const Mesh* m, uint32_t b) { mesh[n] = m; bits[n++] = b; } };
// What stands for a mesh in this frame. dist: to the camera, in the model's own size.
// A window on its way between two of its nine positions: all are of the same triangles, NAME and NAME#1 .. #8.
constexpr uint32_t kDoorRays = 0x444F5203u;              // ids in the ray scene of furniture with open doors: no mesh of the game's, nor one's + 1, ends in 3
constexpr int kPoses = 8;
constexpr uint64_t kPoseBytes = 6ull << 20;              // a frame's moving windows
ComPtr<ID3D12Resource> g_poseBuf;
uint8_t* g_poseCpu = nullptr;
uint64_t g_poseUsed = 0;
std::deque<Mesh> g_posed;                                // this frame's
bool IsWindow(const std::string& mesh) { return mesh.compare(0, 15, "NW_CITY_WINDOW_") == 0; }
HdGpu* PoseOf(Mesh& m, int k) {
    if (!k) return m.hd;
    const std::string name = m.name + "#" + std::to_string(k);
    auto it = g_hd.find(name);
    if (it != g_hd.end()) return it->second.lods.size() == m.hd->lods.size() ? &it->second : nullptr;
    if (!(m.poseAsked >> k & 1)) { m.poseAsked |= 1u << k; HdWant(name.c_str()); }
    return nullptr;
}
const Mesh* PosedLod(Mesh& m, size_t lod, float closed) {
    const float at = closed * kPoses;
    const int k = (std::min)((int)at, kPoses);
    const float t = at - k;
    const Mesh& open = m.hd->lods[lod];
    if (!m.poseAsked) for (int i = kPoses; i > 0; --i) PoseOf(m, i);   // all of them at the first movement
    HdGpu *a = PoseOf(m, k), *b = t > 0.01f ? PoseOf(m, k + 1) : a;
    for (int d = 1; !a && d <= kPoses; ++d) {                         // not there: the nearest that is
        if (k + d <= kPoses) a = PoseOf(m, k + d);
        if (!a && k - d >= 0) a = PoseOf(m, k - d);
        b = a;
    }
    if (!a) return &open;
    if (!b) b = a;
    const uint64_t bytes = open.vbv.SizeInBytes;
    if ((a == m.hd && b == a) || a->lods[lod].vbv.SizeInBytes != bytes) return &open;
    g_posed.push_back(open);                             // its parts and indices, other corners
    Mesh& r = g_posed.back();
    r.vbv = a->lods[lod].vbv;
    if (a == b || lod >= a->corners.size() || lod >= b->corners.size() || a->corners[lod].size() * sizeof(MeshVertex) != bytes || b->corners[lod].size() != a->corners[lod].size()) return &r;
    if (!g_poseBuf) {
        g_poseBuf = Buffer(D3D12_HEAP_TYPE_UPLOAD, kPoseBytes * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (!g_poseBuf || FAILED(g_poseBuf->Map(0, nullptr, (void**)&g_poseCpu))) { g_poseBuf.Reset(); return &r; }
    }
    if (g_poseUsed + bytes > kPoseBytes) return &r;      // many at once: the nearest position will do
    const uint64_t to = kPoseBytes * g_fi + g_poseUsed;
    g_poseUsed += (bytes + 15) / 16 * 16;
    static std::vector<MeshVertex> mid;                  // built in ordinary memory: the upload heap is slow to read
    mid = a->corners[lod];
    const std::vector<MeshVertex>& next = b->corners[lod];
    for (size_t i = 0; i < mid.size(); ++i) for (int c = 0; c < 3; ++c) {
        mid[i].pos[c] += (next[i].pos[c] - mid[i].pos[c]) * t;
        mid[i].nrm[c] += (next[i].nrm[c] - mid[i].nrm[c]) * t;
    }
    memcpy(g_poseCpu + to, mid.data(), (size_t)bytes);
    r.vbv.BufferLocation = g_poseBuf->GetGPUVirtualAddress() + to;
    return &r;
}
HdParts HdChoose(Mesh& m, bool on, float dist, float closed = 0) {
    HdParts r;
    HdGpu* h = on || m.hd ? HdOf(m) : nullptr;
    if (!h || h->share <= 0) { r.Add(&m, 0); return r; }
    const HdPick k = HdPickLod(h->until, dist);
    auto lod = [&](int i) { return closed > 0 && IsWindow(m.name) ? PosedLod(m, (size_t)i, closed) : &h->lods[i]; };
    if (h->share < 1) {                   // coming or going: the simple one has the rest
        r.Add(lod(k.other >= 0 && k.in < 0.5f ? k.other : k.lod), HdDither(h->share, false) | h->bits);
        r.Add(&m, HdDither(h->share, true));
    } else if (k.other < 0) r.Add(lod(k.lod), h->bits);
    else {
        r.Add(lod(k.lod), HdDither(k.in, false) | h->bits);
        r.Add(lod(k.other), HdDither(k.in, true) | h->bits);
    }
    return r;
}
// Furniture with doors: those that stand open are drawn by themselves, each turned about its hinge, and the rest without them
struct DoorLeaf { const Mesh* mesh; uint32_t bits, door; float turn[16]; };
void DoorTurn(const HdHinge& h, float open, float t[16]) {   // row vectors
    const float c = cosf(h.turn * open), s = sinf(h.turn * open);
    const float r[16] = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, h.x - h.x * c - h.z * s, 0, h.z + h.x * s - h.z * c, 1};
    memcpy(t, r, sizeof(r));
}
float DoorOpen(uint32_t doors, size_t k) { return (doors >> (8 * k) & 255) / 255.0f; }
void Times(const float a[16], const float b[16], float out[16]) {
    float r[16];
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) { r[4 * i + j] = 0; for (int k = 0; k < 4; ++k) r[4 * i + j] += a[4 * i + k] * b[4 * k + j]; }
    memcpy(out, r, sizeof(r));
}
void OpenDoors(const Mesh& m, uint32_t doors, HdParts* parts, std::vector<DoorLeaf>* out) {
    out->clear();
    if (!doors || !m.hd) return;
    for (int k = 0; k < parts->n; ++k)
        for (size_t l = 0; l < m.hd->lods.size() && l < m.hd->hinges.size(); ++l) {
            const std::vector<HdHinge>& hinges = m.hd->hinges[l];
            if (parts->mesh[k] != &m.hd->lods[l] || hinges.empty()) continue;
            g_posed.push_back(m.hd->lods[l]);
            Mesh& body = g_posed.back();
            for (size_t d = 0; d < hinges.size(); ++d) {
                const HdHinge& h = hinges[d];
                if (DoorOpen(doors, d) <= 0) continue;
                g_posed.push_back(m.hd->lods[l]);
                Mesh& leaf = g_posed.back();
                leaf.subs.assign(m.hd->lods[l].subs.begin() + h.firstSub, m.hd->lods[l].subs.begin() + h.firstSub + h.subs);
                for (uint32_t s = 0; s < h.subs; ++s) body.subs[h.firstSub + s].indexCount = 0;
                DoorLeaf x = {&leaf, parts->bits[k], (uint32_t)d};
                DoorTurn(h, DoorOpen(doors, d), x.turn);
                out->push_back(x);
            }
            body.subs.erase(std::remove_if(body.subs.begin(), body.subs.end(), [](const MeshSub& s) { return !s.indexCount; }), body.subs.end());
            parts->mesh[k] = &body;
            break;
        }
}
bool g_mirrors = false;               // this frame's armour and blades mirror what is around them: from RAYS_VERY_HIGH on
uint32_t ShineBits(const MeshSub& s) { return s.shine > 0 ? (uint32_t)((std::min)(s.shine, 1.0f) * 255.0f + 0.5f) << 8 : 0; }
// as above, for the ray-traced picture; bit 16: this frame has mirrors, bit 17: this is one (vobs.hlsl: ShineCode)
uint32_t ShineBits(const MeshSub& s, uint32_t texId) {
    if (!g_gbuffer || !g_mirrors) return ShineBits(s);
    const auto t = g_tex.find(texId);
    return ShineBits(s) | 1u << 16 | (t != g_tex.end() && t->second.metal ? 1u << 17 : 0);
}

// The solid parts of a mesh whose Instance constants are set
void DrawSolid(ID3D12GraphicsCommandList* cl, const Mesh& m, Constants c, uint32_t bits, float depth, float size, ID3D12PipelineState* plain, ID3D12PipelineState** bound) {
    const uint32_t round = RoundOf(m, depth, size);
    cl->IASetVertexBuffers(0, 1, &m.vbv);
    cl->IASetIndexBuffer(&m.ibv);
    for (const MeshSub& sb : m.subs) {
        if (sb.alphaMode == WORLD_BLEND) continue;
        c.alphaTest = (sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(sb.texId) ? 1 : 0) | ShineBits(sb, sb.texId) | bits;
        c.hasLightmap = 0;
        const HdTexDraw td = DrawTex(sb.texId, fabsf(depth));
        const UINT slot = td.slot;
        const uint32_t bend = RoundSub(m, sb, 0) ? round : 0;
        c.alphaTest |= td.bits | bend << 3;
        cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
        if (sb.texId && !slot) NoteMissing(sb.texId, "object mesh");
        cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
        DrawMeshSub(cl, m, sb, bend, plain, 0, bound);
    }
}
// The static-mesh vobs of this frame, after the world (same targets and depth): one draw per submesh.
void DrawVobs(ID3D12GraphicsCommandList* cl, const FramePacket& p, const VobInstance* instances, Constants c) {
    ID3D12PipelineState *const plain = (g_gbuffer ? g_vobPsoG : g_vobPso).Get(), *bound = plain;
    cl->SetPipelineState(plain);
    uint8_t* cpu = g_vobCpu + (size_t)g_fi * kVobStride * kG2MaxInstances;
    const D3D12_GPU_VIRTUAL_ADDRESS gpu = g_vobCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kVobStride * kG2MaxInstances;
    const uint32_t n = p.instanceCount < kG2MaxInstances ? p.instanceCount : kG2MaxInstances;
    const float windTime = (float)g_now;
    float cam[3];
    CameraOf(p, cam);
    uint32_t drawn = 0, swaying = 0;
    std::vector<DoorLeaf> leaves;
    for (uint32_t i = 0; i < n; ++i) {
        VobInstance in = instances[i];   // shared memory: one copy
        if (in.flags & VOB_RAYS_ONLY) continue;
        auto it = g_meshes.find(in.meshId);
        if (it == g_meshes.end() || it->second.worldSeq != p.worldSeq || it->second.kind != MESH_STATIC) continue;
        const Mesh& m = it->second;
        const float away[3] = {in.world[12] - cam[0], in.world[13] - cam[1], in.world[14] - cam[2]};
        const float size = sqrtf(in.world[0] * in.world[0] + in.world[1] * in.world[1] + in.world[2] * in.world[2]);
        HdParts parts = HdChoose(it->second, p.highDetail != 0, sqrtf(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]) / (size > 1e-3f ? size : 1), G2VobClosed(in.flags));
        const bool farTree = (in.flags & VOB_FAR) != 0;
        if (farTree && in.transparency > 0) {   // at the end of the tree distance: some of its pixels, solid ones
            if (in.transparency >= 1) continue;
            parts.n = 1;
            parts.bits[0] = (parts.bits[0] & ~0x03FF0000u) | HdDither(1 - in.transparency, false);
        }
        if (IsPainted(in.meshId) && ((in.meshId - kG2PaintedMesh) / 2 & WINDOW_ROOM)   // its small room is for those in front of it: in the house it would stand in the way
            && in.world[8] * away[0] + in.world[9] * away[1] + in.world[10] * away[2] < 0) continue;
        if (IsPainted(in.meshId) && !WallsOpen()) continue;   // the wall shows it. Where the wall is open and the model is not there (yet), its picture stands in
        OpenDoors(m, in.doors, &parts, &leaves);
        for (size_t leaf = 0; leaf <= leaves.size() && drawn < kG2MaxInstances; ++leaf) {   // the thing itself, then its open doors
        if (leaf) {
            const DoorLeaf& d = leaves[leaf - 1];
            Times(d.turn, instances[i].world, in.world);
            parts.n = 0; parts.Add(d.mesh, d.bits);
        }
        StaticGpu sg = {};
        VobGpu& g = sg.v;
        memcpy(g.world, in.world, sizeof(g.world));
        sg.wind[0] = m.minY; sg.wind[1] = m.maxY;
        if (in.wind > 0 && in.wind < 100) {   // Phase 1E: a swaying plant
            sg.wind[2] = in.wind; sg.wind[3] = windTime;
            ++swaying;
        }
        memcpy(sg.camera, cam, sizeof(cam));
        memcpy(sg.prevWorld, in.world, sizeof(sg.prevWorld));
        if (in.key) {
            const uint64_t key = ((uint64_t)in.key << 32 | in.meshId) + (leaf ? leaves[leaf - 1].door + 1 : 0);
            auto was = g_hist.vobs.find(key);
            if (leaf && was == g_hist.vobs.end()) was = g_hist.vobs.find((uint64_t)in.key << 32 | in.meshId);   // it was shut until now
            if (was != g_hist.vobs.end()) memcpy(sg.prevWorld, was->second.data(), sizeof(sg.prevWorld));
            memcpy(g_histNext.vobs[key].data(), in.world, sizeof(in.world));
        }
        g.info[0] = in.ambient;
        g.info[1] = in.numLights < kG2MaxVobLights ? in.numLights : kG2MaxVobLights;
        g.info[2] = p.alphaRef;
        memcpy(&g.info[3], &in.transparency, 4);
        for (uint32_t k = 0; k < g.info[1]; ++k) {
            const VobLight& l = in.lights[k];
            float* o = g.lights[k];
            o[0] = l.color[0]; o[1] = l.color[1]; o[2] = l.color[2]; o[3] = (float)l.type;
            o[4] = l.pos[0]; o[5] = l.pos[1]; o[6] = l.pos[2]; o[7] = l.range;
            o[8] = l.dir[0]; o[9] = l.dir[1]; o[10] = l.dir[2];
            o[12] = l.att[0]; o[13] = l.att[1]; o[14] = l.att[2];
        }
        memcpy(cpu + (size_t)drawn * kVobStride, &sg, sizeof(sg));
        cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)drawn * kVobStride);
        ++drawn;
        const bool fading = in.transparency > 0 && !farTree;
        bool glass = false;
        for (int k = 0; k < parts.n; ++k) for (const MeshSub& sb : parts.mesh[k]->subs) glass = glass || sb.alphaMode == WORLD_BLEND;
        if (glass && !(sg.wind[2] > 0)) { sg.wind[3] = windTime; memcpy(cpu + (size_t)(drawn - 1) * kVobStride, &sg, sizeof(sg)); }   // broth moves
        if (fading || glass)
            g_seeThrough.push_back({parts.mesh[parts.n > 1 && (parts.bits[0] >> 16 & 255) < 128 ? 1 : 0], drawn - 1, fading, in.transparency > 0.5f, in.world[12] * c.viewZ[0] + in.world[13] * c.viewZ[1] + in.world[14] * c.viewZ[2] + c.viewZ[3], parts.bits[0] & (kHdDetailed | 0xF8)});
        if (fading) continue;
        const float depth = in.world[12] * c.viewZ[0] + in.world[13] * c.viewZ[1] + in.world[14] * c.viewZ[2] + c.viewZ[3];
        for (int k = 0; k < parts.n; ++k) DrawSolid(cl, *parts.mesh[k], c, parts.bits[k], depth, size, plain, &bound);
        }
    }
    g_vobsDrawn = drawn;
    if (bound != plain) cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    static uint64_t frames = 0, sum = 0;   // diagnostics: proof the sway runs (Phase 1E)
    static uint32_t peak = 0;
    sum += swaying; ++frames;
    if (swaying > peak) peak = swaying;
    if (frames % 3600 == 0) { RLog("vobs: swaying plants per frame avg %.1f max %u", (double)sum / 3600, peak); sum = 0; peak = 0; }
}

// Phase 1D: the models of this frame, after the vobs: soft skins, rigid node meshes, the head.
void FillLights(VobGpu& g, const uint32_t ambient, const uint32_t numLights, const VobLight* lights, uint32_t alphaRef) {
    g.info[0] = ambient;
    g.info[1] = numLights < kG2MaxVobLights ? numLights : kG2MaxVobLights;
    g.info[2] = alphaRef;
    for (uint32_t k = 0; k < g.info[1]; ++k) {
        const VobLight& l = lights[k];
        float* o = g.lights[k];
        o[0] = l.color[0]; o[1] = l.color[1]; o[2] = l.color[2]; o[3] = (float)l.type;
        o[4] = l.pos[0]; o[5] = l.pos[1]; o[6] = l.pos[2]; o[7] = l.range;
        o[8] = l.dir[0]; o[9] = l.dir[1]; o[10] = l.dir[2];
        o[12] = l.att[0]; o[13] = l.att[1]; o[14] = l.att[2];
    }
}
// The texture a model shows for a prototype texture: its swap (body variant) when it has one and g2render holds it.
void ModelConstants(const ModelInstance& m, uint32_t morphEnd, uint32_t out[4]) {
    out[0] = m.firstNode;
    out[1] = m.firstMorphVert;
    out[2] = m.firstMorphVert + m.morphVertCount <= morphEnd ? m.morphVertCount : 0;
    out[3] = m.nodeCount;
}

uint32_t ModelTexture(const ModelInstance& mi, uint32_t texId) {
    for (uint32_t t = 0; t < mi.texRemapCount && t < kG2MaxModelTexRemap; ++t)
        if (mi.texRemap[t][0] == texId && HasTexture(mi.texRemap[t][1])) return mi.texRemap[t][1];
    return texId;
}
// After everything solid, far to near: a fading object writes its depth first, so only its nearest surface shows
// through; see-through parts test the depth without writing it.
void DrawSeeThrough(ID3D12GraphicsCommandList* cl, Constants c) {
    if (g_seeThrough.empty()) return;
    std::sort(g_seeThrough.begin(), g_seeThrough.end(), [](const SeeThrough& a, const SeeThrough& b) { return a.viewZ > b.viewZ; });
    const D3D12_GPU_VIRTUAL_ADDRESS gpu = g_vobCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kVobStride * kG2MaxInstances;
    auto draw = [&](const SeeThrough& s, ID3D12PipelineState* pso, bool glass) {
        cl->SetPipelineState(pso);
        for (const MeshSub& sb : s.mesh->subs) {
            if ((sb.alphaMode == WORLD_BLEND) != glass) continue;
            c.alphaTest = (!glass && (sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(sb.texId)) ? 1 : 0) | ShineBits(sb) | s.detailed;
            const float opacity = glass ? (std::max)(sb.opacity, 1e-4f) : 1.0f;
            memcpy(&c.hasLightmap, &opacity, 4);   // vobs.hlsl: blendAlpha
            const HdTexDraw td = DrawTex(sb.texId, fabsf(s.viewZ));
            const UINT slot = td.slot;
            c.alphaTest |= td.bits;
            cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
            if (sb.texId && !slot) { NoteMissing(sb.texId, "see-through part"); continue; }
            cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
            cl->DrawIndexedInstanced(sb.indexCount, 1, sb.firstIndex, 0, 0);
        }
    };
    for (const SeeThrough& s : g_seeThrough) {
        cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)s.cb * kVobStride);
        cl->IASetVertexBuffers(0, 1, &s.mesh->vbv);
        cl->IASetIndexBuffer(&s.mesh->ibv);
        const bool lit = RtLit();
        if (s.fading) {
            draw(s, (lit ? g_vobRayPso[0] : g_vobDepthPso).Get(), false);
            draw(s, (lit ? g_vobRayPso[s.faint ? 2 : 1] : s.faint ? g_vobFaintPso : g_vobFadePso).Get(), false);
        }
        draw(s, (lit ? g_vobRayPso[3] : g_vobGlassPso).Get(), true);
    }
    g_seeThrough.clear();
}

void DrawModelMesh(ID3D12GraphicsCommandList* cl, const Mesh& m, Constants c, uint32_t node, const ModelInstance& mi, ID3D12PipelineState* plain, int what, ID3D12PipelineState** bound, uint32_t bits = 0) {
    cl->IASetVertexBuffers(0, 1, &m.vbv);
    if (what == 2 && m.bind.SizeInBytes) { cl->IASetVertexBuffers(1, 1, &m.bind); plain = g_boundPso[g_gbuffer].Get(); }
    cl->IASetIndexBuffer(&m.ibv);
    const float away = fabsf(mi.world[12] * c.viewZ[0] + mi.world[13] * c.viewZ[1] + mi.world[14] * c.viewZ[2] + c.viewZ[3]);
    const uint32_t round = RoundOf(m, away - (m.kind == MESH_STATIC ? 100 : 0), mi.scale > 0 ? mi.scale : 1);
    for (const MeshSub& sb : m.subs) {
        if (sb.alphaMode == WORLD_BLEND) continue;   // glass of a held item: the stream draws it
        const uint32_t texId = ModelTexture(mi, sb.texId);
        c.alphaTest = (sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(texId) ? 1 : 0) | ShineBits(sb, texId);
        c.hasLightmap = node;   // models.hlsl: drawNode
        const HdTexDraw td = DrawTex(texId, away);
        const UINT slot = td.slot;
        const uint32_t bend = RoundSub(m, sb, what) ? round : 0;
        c.alphaTest |= td.bits | bend << 3 | bits;
        cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
        if (texId && !slot) NoteMissing(texId, "model mesh");
        cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
        DrawMeshSub(cl, m, sb, bend, plain, what, bound);
    }
}
// One model, whole: what is carried and what lies in the inventory. No blending between its versions, so what is carried
// has only two, and they change 15 m away. `bits`: hd_draw.h
const Mesh& HdWhole(const Mesh& simple, bool on, float dist, uint32_t* bits = nullptr) {
    Mesh& m = const_cast<Mesh&>(simple);
    HdGpu* h = on || m.hd ? HdOf(m) : nullptr;
    if (!h || h->share < 0.5f || h->lods.empty()) return simple;
    if (bits) *bits = h->bits;
    return h->lods[HdPickLod(h->whole, dist).lod];
}
// What grows on a body: after it, in the same place
void DrawFur(ID3D12GraphicsCommandList* cl, const Mesh& m, bool on, Constants c, const ModelInstance& mi, float dist) {
    ID3D12PipelineState* pso = g_furPso[g_gbuffer].Get();
    const float len = FurLength(dist);
    if (!pso || m.name.empty() || len <= 0) return;
    const HdGpu* h = on || m.hd ? HdOf(const_cast<Mesh&>(m)) : nullptr;
    if (!h || !h->fur || h->share <= 0) return;
    const float share = FurShare(dist);
    c.hasLightmap = (uint32_t)(share * 65535) | (uint32_t)(len * h->share * 65535) << 16;   // models.hlsl: drawNode
    cl->SetPipelineState(pso);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_INDEX_BUFFER_VIEW ib = {g_furIb->GetGPUVirtualAddress(), (UINT)g_furIb->GetDesc().Width, DXGI_FORMAT_R32_UINT};
    cl->IASetIndexBuffer(&ib);
    cl->SetGraphicsRootShaderResourceView(9, h->fur->GetGPUVirtualAddress());
    for (const HdFur::Sub& s : h->info.fur.subs) {
        if (s.part >= m.subs.size()) continue;
        const UINT slot = SlotOf(ModelTexture(mi, m.subs[s.part].texId));   // the game's own picture: one spot of it a blade
        const uint32_t n = (std::min)(s.count, (uint32_t)(s.count * share * 1.125f) + 1);
        c.alphaTest = 0;
        cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
        cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
        cl->DrawIndexedInstanced(n * 9, 1, s.first * 9, 0, 0);
    }
}
// The hair of a head, after it, in the same place; where it grows says the map of the face this one has
void DrawHair(ID3D12GraphicsCommandList* cl, const Mesh& m, bool on, Constants c, const ModelInstance& mi, float dist) {
    ID3D12PipelineState* pso = g_hairPso[g_gbuffer].Get();
    const float len = FurLength(dist);
    if (!pso || m.name.empty() || m.subs.empty() || len <= 0) return;
    if (on && !g_hair.maps) HdWant("HAIR_MAPS");
    HdGpu* h = on || m.hd ? HdOf(const_cast<Mesh&>(m)) : nullptr;
    if (!h || !h->strands) return;
    if (!g_hair.maps) h->share = 0;                           // it begins to grow when all is there
    if (h->share <= 0) return;
    const uint32_t tex = ModelTexture(mi, m.subs[0].texId);
    auto t = g_tex.find(tex);
    if (t == g_tex.end() || t->second.face < 0) return;       // a mod's own face: its hair stays painted
    const float share = FurShare(dist);
    const uint32_t n = (std::min)(h->strands, (uint32_t)(h->strands * share * 1.125f) + 1);
    c.hasLightmap = (std::min)(mi.morphNode, 255u) | (uint32_t)(len * h->share * 4095) << 8 | (uint32_t)(share * 4095) << 20;   // models.hlsl: drawNode
    c.alphaTest = 0;
    cl->SetPipelineState(pso);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_INDEX_BUFFER_VIEW ib = {g_furIb->GetGPUVirtualAddress(), (UINT)g_furIb->GetDesc().Width, DXGI_FORMAT_R32_UINT};
    cl->IASetIndexBuffer(&ib);
    cl->SetGraphicsRootShaderResourceView(9, h->fur->GetGPUVirtualAddress());
    cl->SetGraphicsRootConstantBufferView(6, g_hair.maps->GetGPUVirtualAddress() + (uint64_t)t->second.face * kHdFaceMap);
    cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
    cl->SetGraphicsRootDescriptorTable(1, SrvGpu(t->second.slot));
    cl->DrawIndexedInstanced(n * 9, 1, 0, 0, 0);
}
struct { std::vector<ModelInstance> in; std::vector<uint8_t> inside; uint32_t nodeEnd = 0, morphEnd = 0; } g_models;   // this frame's, copied once
constexpr float kInHead = 25;                             // cm from the middle of a head: the camera is in it
void CopyModels(const FramePacket& p, const uint8_t* slot) {
    const ModelInstance* models = (const ModelInstance*)slot;
    const float* nodes = (const float*)(slot + (size_t)kG2MaxModels * sizeof(ModelInstance));
    const float* morph = (const float*)(slot + (size_t)kG2MaxModels * sizeof(ModelInstance) + (size_t)kG2MaxNodes * 48);
    const uint32_t n = p.modelCount < kG2MaxModels ? p.modelCount : kG2MaxModels;
    std::vector<ModelInstance>& in = g_models.in;
    in.assign(models, models + n);   // shared memory: one copy
    uint32_t nodeEnd = 0, morphEnd = 0;
    for (const ModelInstance& m : in) {
        if (m.firstNode + m.nodeCount <= kG2MaxNodes && m.firstNode + m.nodeCount > nodeEnd) nodeEnd = m.firstNode + m.nodeCount;
        if (m.firstMorphVert + m.morphVertCount <= kG2MaxMorphVerts && m.firstMorphVert + m.morphVertCount > morphEnd)
            morphEnd = m.firstMorphVert + m.morphVertCount;
        for (uint32_t x = 0; x < m.extraMorphCount && x < kG2MaxModelExtraMorphs; ++x) {
            const uint32_t e = m.extraMorph[x][2] + m.extraMorph[x][3];
            if (e <= kG2MaxMorphVerts && e > morphEnd) morphEnd = e;
        }
    }
    // First person: the camera is in the player's head, 13 cm behind its middle. The game draws nothing of them then.
    float cam[3];
    CameraOf(p, cam);
    g_models.inside.assign(in.size(), 0);
    for (size_t i = 0; i < in.size(); ++i) {
        const ModelInstance& m = in[i];
        if (!m.morph || m.morphNode >= m.nodeCount || m.firstNode + m.nodeCount > nodeEnd) continue;
        const float* h = nodes + (size_t)(m.firstNode + m.morphNode) * 12;
        float away = 0;
        for (int k = 0; k < 3; ++k) {
            const float d = m.world[k] * h[3] + m.world[4 + k] * h[7] + m.world[8 + k] * h[11] + m.world[12 + k] - cam[k];
            away += d * d;
        }
        g_models.inside[i] = away < kInHead * kInHead;
    }
    memcpy(g_nodeCpu + (size_t)g_fi * 48 * kG2MaxNodes, nodes, (size_t)nodeEnd * 48);
    memcpy(g_morphCpu + (size_t)g_fi * 12 * kG2MaxMorphVerts, morph, (size_t)morphEnd * 12);
    g_models.nodeEnd = nodeEnd; g_models.morphEnd = morphEnd;
}
// The broth in a jointed cauldron: with the see-through things, as a still object that stands where its node does
void BrothInModel(const FramePacket& p, const Constants& c, const ModelInstance& m, uint32_t node, const Mesh& mesh, uint32_t detailed) {
    if (g_vobsDrawn >= kG2MaxInstances || std::none_of(mesh.subs.begin(), mesh.subs.end(), [](const MeshSub& s) { return s.alphaMode == WORLD_BLEND && s.opacity > 2; })) return;
    float n[12];
    memcpy(n, g_nodeCpu + ((size_t)g_fi * kG2MaxNodes + m.firstNode + node) * 48, sizeof(n));
    StaticGpu sg = {};
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k)
        sg.v.world[4 * r + k] = n[r] * m.world[k] + n[4 + r] * m.world[4 + k] + n[8 + r] * m.world[8 + k] + (r == 3 ? m.world[12 + k] : 0);
    FillLights(sg.v, m.ambient, m.numLights, m.lights, p.alphaRef);
    sg.wind[0] = mesh.minY; sg.wind[1] = mesh.maxY; sg.wind[3] = (float)g_now;
    CameraOf(p, sg.camera);
    memcpy(sg.prevWorld, sg.v.world, sizeof(sg.prevWorld));
    memcpy(g_vobCpu + ((size_t)g_fi * kG2MaxInstances + g_vobsDrawn) * kVobStride, &sg, sizeof(sg));
    const float* w = sg.v.world;
    g_seeThrough.push_back({&mesh, g_vobsDrawn++, false, false, w[12] * c.viewZ[0] + w[13] * c.viewZ[1] + w[14] * c.viewZ[2] + c.viewZ[3], detailed});
}
// An open door of a jointed thing (a stove): drawn as a still one, where its node is
void DoorInModel(ID3D12GraphicsCommandList* cl, const FramePacket& p, const Constants& c, const ModelInstance& m, uint32_t node, const DoorLeaf& d, uint32_t meshId) {
    if (g_vobsDrawn >= kG2MaxInstances) return;
    float n[12];
    memcpy(n, g_nodeCpu + ((size_t)g_fi * kG2MaxNodes + m.firstNode + node) * 48, sizeof(n));
    StaticGpu sg = {};
    float at[16];
    const float size = m.scale > 0 ? m.scale : 1;
    for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k)
        at[4 * r + k] = size * (n[r] * m.world[k] + n[4 + r] * m.world[4 + k] + n[8 + r] * m.world[8 + k]) + (r == 3 ? m.world[12 + k] : 0);
    Times(d.turn, at, sg.v.world);
    FillLights(sg.v, m.ambient, m.numLights, m.lights, p.alphaRef);
    sg.wind[0] = d.mesh->minY; sg.wind[1] = d.mesh->maxY;
    CameraOf(p, sg.camera);
    memcpy(sg.prevWorld, sg.v.world, sizeof(sg.prevWorld));
    if (m.modelId) {
        const uint64_t key = ((uint64_t)m.modelId << 32 | meshId) + d.door + 1;
        auto was = g_hist.vobs.find(key);
        if (was != g_hist.vobs.end()) memcpy(sg.prevWorld, was->second.data(), sizeof(sg.prevWorld));
        memcpy(g_histNext.vobs[key].data(), sg.v.world, sizeof(sg.v.world));
    }
    const uint32_t slot = g_vobsDrawn++;
    memcpy(g_vobCpu + ((size_t)g_fi * kG2MaxInstances + slot) * kVobStride, &sg, sizeof(sg));
    cl->SetGraphicsRootConstantBufferView(3, g_vobCB->GetGPUVirtualAddress() + ((uint64_t)g_fi * kG2MaxInstances + slot) * kVobStride);
    ID3D12PipelineState* bound = nullptr;
    const float* w = sg.v.world;
    DrawSolid(cl, *d.mesh, c, d.bits, w[12] * c.viewZ[0] + w[13] * c.viewZ[1] + w[14] * c.viewZ[2] + c.viewZ[3], size, (g_gbuffer ? g_vobPsoG : g_vobPso).Get(), &bound);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}
void DrawModels(ID3D12GraphicsCommandList* cl, const FramePacket& p, Constants c) {
    const std::vector<ModelInstance>& in = g_models.in;
    const uint32_t nodeEnd = g_models.nodeEnd, morphEnd = g_models.morphEnd, n = (uint32_t)in.size();
    // the whole buffers: the shader reads the frame before's slot too, for the motion
    cl->SetGraphicsRootShaderResourceView(4, g_nodeBuf->GetGPUVirtualAddress());
    cl->SetGraphicsRootShaderResourceView(5, g_morphBuf->GetGPUVirtualAddress());
    const uint32_t nodeSlot = g_fi * kG2MaxNodes, morphSlot = g_fi * kG2MaxMorphVerts;
    const bool slotKept = g_hist.slot != g_fi;   // else this frame's data has just replaced it
    uint8_t* cpu = g_modelCpu + (size_t)g_fi * kVobStride * kModelSlots;
    const D3D12_GPU_VIRTUAL_ADDRESS gpu = g_modelCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kVobStride * kModelSlots;
    ID3D12PipelineState *const skin = (g_gbuffer ? g_skinPsoG : g_skinPso).Get(), *const rigid = (g_gbuffer ? g_rigidPsoG : g_rigidPso).Get(), *bound = nullptr;
    for (uint32_t i = 0; i < n; ++i) {
        const ModelInstance& m = in[i];
        if (m.firstNode + m.nodeCount > nodeEnd || !m.nodeCount) continue;
        PrevModel here = {};
        memcpy(here.world, m.world, sizeof(here.world));
        here.firstNode = nodeSlot + m.firstNode; here.nodeCount = m.nodeCount;
        here.morph = m.morph;
        here.firstMorph = morphSlot + m.firstMorphVert;
        here.morphCount = m.firstMorphVert + m.morphVertCount <= morphEnd ? m.morphVertCount : 0;
        here.extraCount = (std::min)(m.extraMorphCount, kG2MaxModelExtraMorphs);
        for (uint32_t x = 0; x < here.extraCount; ++x) {
            memcpy(here.extra[x], m.extraMorph[x], 16);
            if (here.extra[x][2] + here.extra[x][3] > morphEnd) here.extra[x][3] = 0;
            here.extra[x][2] += morphSlot;
        }
        PrevModel was = here;
        auto old = m.modelId ? g_hist.models.find(m.modelId) : g_hist.models.end();
        if (old != g_hist.models.end()) {
            if (slotKept && old->second.nodeCount == m.nodeCount) was = old->second;
            else memcpy(was.world, old->second.world, sizeof(was.world));
        }
        if (m.modelId) g_histNext.models[m.modelId] = here;
        if (!(m.flags & MODEL_DRAWN) || g_models.inside[i] || m.gone >= 1) continue;
        const uint32_t far_ = m.gone > 0 ? HdDither(1 - m.gone, false) : 0;   // some of its pixels, solid ones
        auto veil = [far_](uint32_t bits) { return far_ ? (bits & ~0x03FF0000u) | far_ : bits; };
        ModelGpu g = {};
        memcpy(g.v.world, m.world, sizeof(g.v.world));
        FillLights(g.v, m.ambient, m.numLights, m.lights, p.alphaRef);
        ModelConstants(m, morphEnd, g.model);
        g.model[0] += nodeSlot; g.model[1] += morphSlot;
        memcpy(g.prevWorld, was.world, sizeof(g.prevWorld));
        g.prevModel[0] = was.firstNode; g.prevModel[1] = was.firstMorph;
        g.prevModel[2] = was.morph == m.morph && was.morphCount == m.morphVertCount ? was.morphCount : 0;
        g.shape[0] = m.fatness;
        g.shape[1] = m.scale;
        CameraOf(p, g.camera);
        ModelGpu head = g;   // only the head uses the head's morph positions; the body and node meshes keep their own
        g.model[2] = g.prevModel[2] = 0;
        const uint32_t base = i * kModelSlotsPer;
        memcpy(cpu + (size_t)base * kVobStride, &g, sizeof(g));
        memcpy(cpu + (size_t)(base + 1) * kVobStride, &head, sizeof(head));
        cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)base * kVobStride);
        auto find = [&](uint32_t id, uint32_t kind) -> const Mesh* {
            auto it = g_meshes.find(id);
            return it != g_meshes.end() && it->second.worldSeq == p.worldSeq && it->second.kind == kind ? &it->second : nullptr;
        };
        const float dx = m.world[12] - g.camera[0], dy = m.world[13] - g.camera[1], dz = m.world[14] - g.camera[2];
        const float near_ = dx * dx + dy * dy + dz * dz < 1500.0f * 1500 ? 0.0f : 1500.0f;   // HdWhole: what it carries changes once
        for (uint32_t s = 0; s < m.skinCount && s < 16; ++s)
            if (const Mesh* mesh = find(m.skin[s], MESH_SKINNED)) {
                DrawModelMesh(cl, *mesh, c, 0, m, skin, 3, &bound, veil(0));
                if (!far_) DrawFur(cl, *mesh, p.highDetail != 0, c, m, sqrtf(dx * dx + dy * dy + dz * dz));
                bound = nullptr;
            }
        for (uint32_t r = 0; r < m.rigidCount && r < kG2MaxModelRigid; ++r)
            if (m.rigid[r][1] < m.nodeCount)
                if (const Mesh* mesh = find(m.rigid[r][0], MESH_STATIC)) {
                    if (!mesh->name.compare(0, 5, "PART_")) {   // of a chest or a golem: as still things
                        HdParts parts = HdChoose(const_cast<Mesh&>(*mesh), p.highDetail != 0, sqrtf(dx * dx + dy * dy + dz * dz) / (m.scale > 0 ? m.scale : 1));
                        std::vector<DoorLeaf> leaves;
                        OpenDoors(*mesh, m.doors, &parts, &leaves);
                        for (int k = 0; k < parts.n; ++k) DrawModelMesh(cl, *parts.mesh[k], c, m.rigid[r][1], m, rigid, 1, &bound, veil(parts.bits[k]));
                        for (const DoorLeaf& d : leaves) { DoorLeaf x = d; x.bits = veil(d.bits); DoorInModel(cl, p, c, m, m.rigid[r][1], x, m.rigid[r][0]); }
                        if (!leaves.empty()) { bound = nullptr; cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)base * kVobStride); }
                        if (!far_) BrothInModel(p, c, m, m.rigid[r][1], *parts.mesh[parts.n > 1 && (parts.bits[0] >> 16 & 255) < 128 ? 1 : 0], parts.bits[0] & (kHdDetailed | 0xF8));
                        continue;
                    }
                    uint32_t bits = 0;
                    const Mesh& whole = HdWhole(*mesh, p.highDetail != 0, near_, &bits);
                    DrawModelMesh(cl, whole, c, m.rigid[r][1], m, rigid, 1, &bound, veil(bits));
                }
        if (m.morph && m.morphNode < m.nodeCount)
            if (const Mesh* mesh = find(m.morph, MESH_MORPH_BASE)) {
                cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)(base + 1) * kVobStride);
                uint32_t bits = 0;
                const Mesh& whole = HdWhole(*mesh, p.highDetail != 0, near_, &bits);
                DrawModelMesh(cl, whole, c, m.morphNode, m, rigid, 2, &bound, veil(bits));
                bool covered = m.morphNode > 255;
                for (uint32_t s = 0; s < m.skinCount && s < 16 && !covered; ++s)
                    if (const Mesh* body = find(m.skin[s], MESH_SKINNED)) covered = body->covers[m.morphNode >> 5] >> (m.morphNode & 31) & 1;
                if (!covered && !far_) DrawHair(cl, *mesh, p.highDetail != 0, c, m, sqrtf(dx * dx + dy * dy + dz * dz));
                bound = nullptr;
            }
        for (uint32_t x = 0; x < m.extraMorphCount && x < kG2MaxModelExtraMorphs; ++x) {   // Phase 1E: other morph meshes
            const uint32_t* xm = m.extraMorph[x];
            const Mesh* mesh = xm[1] < m.nodeCount ? find(xm[0], MESH_MORPH_BASE) : nullptr;
            if (!mesh) continue;
            ModelGpu gx = g;   // its own constants: its morph positions instead of the head's
            gx.model[1] = here.extra[x][2];
            gx.model[2] = here.extra[x][3];
            if (x < was.extraCount && was.extra[x][0] == xm[0] && was.extra[x][3] == xm[3]) { gx.prevModel[1] = was.extra[x][2]; gx.prevModel[2] = was.extra[x][3]; }
            const uint32_t at = base + 2 + x;
            memcpy(cpu + (size_t)at * kVobStride, &gx, sizeof(gx));
            cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)at * kVobStride);
            uint32_t bits = 0;
            const Mesh& whole = HdWhole(*mesh, p.highDetail != 0, near_, &bits);
            DrawModelMesh(cl, whole, c, xm[1], m, rigid, 2, &bound, veil(bits));
        }
    }
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

// Phase 3: this frame's scene for the rays; after CopyModels.
RtPart RayPart(uint32_t texId, uint32_t alphaMode, uint32_t firstIndex, uint32_t indexCount) {
    const UINT slot = SlotOf(texId);
    return {firstIndex, indexCount, slot, alphaMode == WORLD_ALPHA_TEST || TexCutout(texId), !texId || slot != 0};
}
bool GatherRays(ID3D12GraphicsCommandList* cl, const FramePacket& p, const VobInstance* instances, const uint8_t* modelSlot, const float* cam) {
    if (!RtSetup(g_srvHeap.Get(), kSrvSlots) || !RtBegin(cl, g_fi, p)) return false;
    if (RtWantsLevel()) {
        RtMesh m = {g_vb.Get(), g_ib.Get(), 0, 0, sizeof(WorldVertex), g_vbv.SizeInBytes / (uint32_t)sizeof(WorldVertex)};
        for (const WorldGroup& g : RaysNow())
            if (g.indexCount && g_mats[g.matIndex].alphaMode != WORLD_BLEND && !g_mats[g.matIndex].fall) {   // light goes through a waterfall
                const WorldMaterial& of = g_mats[g.matIndex];
                m.parts.push_back(RayPart(of.texId, of.alphaMode, g.firstIndex, g.indexCount));
                m.parts.back().house = !of.land && of.treePart == WORLD_NO_TREE && of.alphaMode == WORLD_OPAQUE;
            }
        RtLevel(m);
    }
    auto object = [&](uint32_t id, bool shut = false) {   // known to the ray scene, or made known; shut: a window through which nothing falls, as id + 1
        auto it = g_meshes.find(id);
        if (it == g_meshes.end() || it->second.worldSeq != p.worldSeq || it->second.kind != MESH_STATIC) return false;
        if (RtWantsMesh(id + shut)) {
            const Mesh& s = it->second;
            RtMesh m = {s.buf.Get(), s.buf.Get(), 0, s.vbv.SizeInBytes, sizeof(MeshVertex), s.vbv.SizeInBytes / (uint32_t)sizeof(MeshVertex)};
            for (const MeshSub& sb : s.subs) if (sb.alphaMode != WORLD_BLEND && sb.indexCount && !(g_cutNow && !shut && (size_t)(&sb - s.subs.data()) == PaneOf(s.name))) m.parts.push_back(RayPart(sb.texId, sb.alphaMode, sb.firstIndex, sb.indexCount));
            RtObjectMesh(id + shut, m);
        }
        return true;
    };
    // Furniture with an open door: its simple shape is closed, and inside it would be night. A coarse version of the detailed one, each door by itself
    auto opened = [&](uint32_t id, uint32_t doors, const float world[16], uint32_t mask) {
        auto it = g_meshes.find(id);
        if (!doors || !p.highDetail || it == g_meshes.end() || it->second.worldSeq != p.worldSeq || it->second.kind != MESH_STATIC) return false;
        HdGpu* h = HdOf(it->second);
        size_t l = h ? h->hinges.size() : 0;
        while (l && h->hinges[l - 1].empty()) --l;
        if (!l-- || h->share < 0.5f) return false;
        static std::map<std::string, uint32_t> known;
        const uint32_t base = kDoorRays + 32 * known.emplace(it->second.name, (uint32_t)known.size()).first->second;
        const Mesh& s = h->lods[l];
        const std::vector<HdHinge>& hinges = h->hinges[l];
        for (size_t d = 0; d <= hinges.size(); ++d) {        // 0: what is no door
            const uint32_t as = base + 4 * (uint32_t)d;
            if (RtWantsMesh(as)) {
                const uint64_t from = s.buf->GetGPUVirtualAddress();
                RtMesh m = {s.buf.Get(), s.buf.Get(), s.vbv.BufferLocation - from, s.ibv.BufferLocation - from, sizeof(MeshVertex), s.vbv.SizeInBytes / (uint32_t)sizeof(MeshVertex)};
                for (size_t k = 0; k < s.subs.size(); ++k) {
                    size_t of = 0;
                    for (size_t j = 0; j < hinges.size(); ++j) if (k >= hinges[j].firstSub && k < hinges[j].firstSub + hinges[j].subs) of = j + 1;
                    if (of == d && s.subs[k].alphaMode != WORLD_BLEND && s.subs[k].indexCount) m.parts.push_back(RayPart(s.subs[k].texId, s.subs[k].alphaMode, s.subs[k].firstIndex, s.subs[k].indexCount));
                }
                RtObjectMesh(as, m);
            }
            float at[16];
            memcpy(at, world, sizeof(at));
            if (d) { float turn[16]; DoorTurn(hinges[d - 1], DoorOpen(doors, d - 1), turn); Times(turn, world, at); }
            RtObject(as, at, mask);
        }
        return true;
    };
    for (uint32_t i = 0; instances && i < p.instanceCount && i < kG2MaxInstances; ++i) {
        const VobInstance in = instances[i];
        if (IsPainted(in.meshId) && !WallsOpen()) continue;
        if (in.transparency <= 0.5f && opened(in.meshId, in.doors, in.world, RT_OBJECT)) continue;
        const bool shut = G2VobClosed(in.flags) > 0.6f;
        if (in.transparency <= 0.5f && object(in.meshId, shut)) RtObject(in.meshId + shut, in.world, RT_OBJECT);
    }
    const float* nodes = modelSlot ? (const float*)(modelSlot + (size_t)kG2MaxModels * sizeof(ModelInstance)) : nullptr;
    for (const ModelInstance& m : g_models.in) {
        const float dx = m.world[12] - cam[0], dy = m.world[13] - cam[1], dz = m.world[14] - cam[2];
        if (m.gone > 0.5f || !m.nodeCount || m.firstNode > kG2MaxNodes || m.nodeCount > kG2MaxNodes - m.firstNode || !(dx * dx + dy * dy + dz * dz < kRayModels * kRayModels)) continue;
        float world[16];
        const float s = m.scale > 0 ? m.scale : 1;
        for (int k = 0; k < 16; ++k) world[k] = k < 12 ? m.world[k] * s : m.world[k];
        std::vector<RtDeform> parts;
        auto deform = [&](uint32_t id, uint32_t kind, uint32_t node, uint32_t firstMorph, uint32_t morphs) {
            auto it = g_meshes.find(id);
            if (it == g_meshes.end() || it->second.worldSeq != p.worldSeq || it->second.kind != kind || node >= m.nodeCount) return;
            const Mesh& me = it->second;
            if (firstMorph > kG2MaxMorphVerts || morphs > kG2MaxMorphVerts - firstMorph) morphs = 0;
            RtDeform d = {me.vbv.BufferLocation, me.buf.Get(), me.vbv.SizeInBytes, me.vbv.SizeInBytes / me.vbv.StrideInBytes, kind == MESH_SKINNED ? 1u : 0u,
                          g_fi * kG2MaxNodes + m.firstNode, m.nodeCount, node, g_fi * kG2MaxMorphVerts + firstMorph, morphs, m.fatness * kFatnessScale};
            for (const MeshSub& sb : me.subs) if (sb.alphaMode != WORLD_BLEND && sb.indexCount) d.parts.push_back(RayPart(ModelTexture(m, sb.texId), sb.alphaMode, sb.firstIndex, sb.indexCount));
            parts.push_back(std::move(d));
        };
        for (uint32_t k = 0; k < m.skinCount && k < 16; ++k) deform(m.skin[k], MESH_SKINNED, 0, 0, 0);
        if (m.morph) deform(m.morph, MESH_MORPH_BASE, m.morphNode, m.firstMorphVert, m.morphVertCount);
        for (uint32_t x = 0; x < m.extraMorphCount && x < kG2MaxModelExtraMorphs; ++x) deform(m.extraMorph[x][0], MESH_MORPH_BASE, m.extraMorph[x][1], m.extraMorph[x][2], m.extraMorph[x][3]);
        if (!parts.empty()) RtCharacter(world, parts, g_nodeBuf->GetGPUVirtualAddress(), g_morphBuf->GetGPUVirtualAddress());
        uint32_t remap[kG2MaxModelTexRemap][2], remaps = 0;
        for (uint32_t t = 0; t < m.texRemapCount && t < kG2MaxModelTexRemap; ++t)
            if (const UINT to = SlotOf(m.texRemap[t][1])) { remap[remaps][0] = SlotOf(m.texRemap[t][0]); remap[remaps++][1] = to; }
        for (uint32_t r = 0; r < m.rigidCount && r < kG2MaxModelRigid; ++r) {
            if (m.rigid[r][1] >= m.nodeCount || !(m.doors || object(m.rigid[r][0]))) continue;
            const float* n = nodes + (size_t)(m.firstNode + m.rigid[r][1]) * 12;   // column vectors: node, then the model's place
            float at[16];
            for (int row = 0; row < 4; ++row)
                for (int c = 0; c < 4; ++c)
                    at[row * 4 + c] = n[row] * world[c] + n[4 + row] * world[4 + c] + n[8 + row] * world[8 + c] + (row == 3 ? world[12 + c] : 0);
            if (!opened(m.rigid[r][0], m.doors, at, RT_CHARACTER) && object(m.rigid[r][0])) RtObject(m.rigid[r][0], at, RT_CHARACTER, remap, remaps);
        }
    }
    return RtBuild();
}

constexpr uint32_t kPreviewSmall = 110;   // pixels high; the picture of the selected item is larger
// Phase 1E: each preview into its atlas cell, drawn kPreviewFine times as large first and averaged (4E): the item mesh with
// the hook's camera (objToView, proj already remapped to the cell), vob lighting in camera space, no fog, no wind.
void RenderPreviews(ID3D12GraphicsCommandList* cl, const FramePacket& p, const PreviewInstance* previews, uint32_t n) {
    if (!g_preview || !n) return;
    if (n > kG2MaxPreviews) n = kG2MaxPreviews;
    Barrier(g_preview.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE atlas = Rtv(3), rtv = Rtv(12);
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = g_dsvHeap->GetCPUDescriptorHandleForHeapStart();
    dsv.ptr += Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    ID3D12DescriptorHeap* heaps[] = {g_srvHeap.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    uint8_t* cpu = g_previewCpu + (size_t)g_fi * kVobStride * kG2MaxPreviews;
    const D3D12_GPU_VIRTUAL_ADDRESS gpu = g_previewCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kVobStride * kG2MaxPreviews;
    const float zero[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < n; ++i) {
        const PreviewInstance in = previews[i];   // shared memory: one copy
        if (in.cell >= kG2MaxPreviews) continue;
        uint32_t r[4];
        G2PreviewCellRect(in.cell, r);
        const D3D12_RECT cell = {(LONG)r[0], (LONG)r[1], (LONG)(r[0] + r[2]), (LONG)(r[1] + r[3])};
        cl->ClearRenderTargetView(atlas, zero, 1, &cell);
        auto it = g_meshes.find(in.meshId);
        if (it == g_meshes.end() || it->second.worldSeq != p.worldSeq || it->second.kind != MESH_STATIC) continue;
        const uint32_t w = in.size[0] && in.size[0] < r[2] ? in.size[0] : r[2], h = in.size[1] && in.size[1] < r[3] ? in.size[1] : r[3];
        const Mesh& near_ = HdWhole(it->second, p.highDetail != 0, 0);
        // the thin limbs of a bow would break up in a small square: the version for far away is as thick as the game's
        const Mesh& m = near_.bind.SizeInBytes && h <= kPreviewSmall ? HdWhole(it->second, p.highDetail != 0, 1e8f) : near_;
        const D3D12_RECT rect = {0, 0, (LONG)(w * kPreviewFine), (LONG)(h * kPreviewFine)};
        cl->ClearRenderTargetView(rtv, zero, 1, &rect);
        cl->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 1, &rect);
        cl->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        cl->SetGraphicsRootSignature(g_root.Get());
        cl->SetGraphicsRootConstantBufferView(8, g_lightCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kLightCB + kMotionAt + 256);
        ID3D12PipelineState* bound = g_previewPso.Get();
        cl->SetPipelineState(bound);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D12_VIEWPORT vp = {0, 0, (float)(r[2] * kPreviewFine), (float)(r[3] * kPreviewFine), 0, 1};
        cl->RSSetViewports(1, &vp);
        cl->RSSetScissorRects(1, &rect);
        StaticGpu sg = {};
        memcpy(sg.v.world, in.objToView, sizeof(sg.v.world));
        FillLights(sg.v, in.ambient, in.numLights, in.lights, p.alphaRef);
        memcpy(cpu + (size_t)i * kVobStride, &sg, sizeof(sg));
        cl->SetGraphicsRootConstantBufferView(3, gpu + (uint64_t)i * kVobStride);
        Constants c = {};
        memcpy(c.viewProj, in.proj, sizeof(c.viewProj));   // camera space is the "world" here: view = identity
        cl->IASetVertexBuffers(0, 1, &m.vbv);
        cl->IASetIndexBuffer(&m.ibv);
        const uint32_t round = RoundOf(m, in.objToView[14], sqrtf(in.objToView[0] * in.objToView[0] + in.objToView[1] * in.objToView[1] + in.objToView[2] * in.objToView[2]));
        for (const MeshSub& sb : m.subs) {
            if (sb.alphaMode == WORLD_BLEND) continue;   // glass: the stream draws it over the item
            const bool holes = sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(sb.texId);
            const int what = holes ? 4 : 5;
            c.alphaTest = holes ? 1 : 0;
            const HdTexDraw td = DrawTex(sb.texId, 0);
            const UINT slot = td.slot;
            const uint32_t bend = RoundSub(m, sb, what) ? round : 0;
            c.alphaTest |= td.bits | bend << 3;
            cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
            if (sb.texId && !slot) NoteMissing(sb.texId, "preview mesh");
            cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
            DrawMeshSub(cl, m, sb, bend, holes ? g_previewPso.Get() : g_previewSolidPso.Get(), what, &bound);
        }
        Barrier(g_previewFine.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const D3D12_VIEWPORT whole = {(float)r[0], (float)r[1], (float)r[2], (float)r[3], 0, 1};
        const D3D12_RECT part = {(LONG)r[0], (LONG)r[1], (LONG)(r[0] + w), (LONG)(r[1] + h)};
        cl->OMSetRenderTargets(1, &atlas, FALSE, nullptr);
        cl->RSSetViewports(1, &whole);
        cl->RSSetScissorRects(1, &part);
        cl->SetGraphicsRootSignature(g_postRoot.Get());
        cl->SetPipelineState(g_averagePso.Get());
        const float corner[2] = {(float)r[0], (float)r[1]};
        cl->SetGraphicsRoot32BitConstants(0, 2, corner, 4);
        cl->SetGraphicsRootDescriptorTable(1, SrvGpu(kSrvSlots - 5));
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->DrawInstanced(3, 1, 0, 0);
        Barrier(g_previewFine.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    Barrier(g_preview.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
}

// Sun or moon, whichever is up; near the horizon it has no say, so that one can take over from the other.
void KeyLight(const SkyState& s, float out[4]) {
    const bool sun = s.sunDir[1] >= 0;
    const float* d = sun ? s.sunDir : s.moonDir;
    const float w = (std::min)(1.0f, (std::max)(0.0f, d[1] * 6)) * (1 - 0.6f * s.rain);
    out[0] = d[0]; out[1] = d[1]; out[2] = d[2]; out[3] = w;
}
// Fills every pixel nothing solid was drawn on. The caller sets its root signature and bindings again.
static void DrawSky(ID3D12GraphicsCommandList* cl, const FramePacket& p, const Constants& c, const float jitterNdc[2]) {
    SkyConstants k = {};
    for (int i = 0; i < 3; ++i) {   // view space (x, y, 1) of a pixel, turned back to world space
        const float *right = &p.view[i * 4], *up = &p.view[i * 4 + 1], *at = &p.view[i * 4 + 2];
        k.dirX[i] = *right / p.proj[0];
        k.dirY[i] = *up / p.proj[5];
        k.dir0[i] = *at - *right * p.proj[8] / p.proj[0] - *up * p.proj[9] / p.proj[5];
        k.dir0[i] -= jitterNdc[0] * k.dirX[i] + jitterNdc[1] * k.dirY[i];
    }
    k.time = p.sky.time; k.cloudTime = p.sky.cloudTime; k.rain = p.sky.rain; k.clouds = p.sky.clouds;
    memcpy(k.sunDir, p.sky.sunDir, 12); memcpy(k.moonDir, p.sky.moonDir, 12); memcpy(k.fog, c.fogColor, 12);
    cl->SetGraphicsRootSignature(g_skyRoot.Get());
    cl->SetPipelineState(g_skyPso.Get());
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->DrawInstanced(3, 1, 0, 0);
}

static void DrawSkyMap(ID3D12GraphicsCommandList* cl, const FramePacket& p, const Constants& c) {
    Barrier(g_skyMap.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = Rtv(4);
    cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const D3D12_VIEWPORT vp = {0, 0, (float)kSkyMapW, (float)kSkyMapH, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)kSkyMapW, (LONG)kSkyMapH};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);
    SkyConstants k = {};
    k.time = p.sky.time; k.cloudTime = p.sky.cloudTime; k.rain = p.sky.rain; k.clouds = p.sky.clouds;
    memcpy(k.sunDir, p.sky.sunDir, 12); memcpy(k.moonDir, p.sky.moonDir, 12); memcpy(k.fog, c.fogColor, 12);
    cl->SetGraphicsRootSignature(g_skyRoot.Get());
    cl->SetPipelineState(g_skyMapPso.Get());
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
    Barrier(g_skyMap.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

static bool EffectTexture(uint32_t id, D3D12_GPU_DESCRIPTOR_HANDLE* srv) {
    const UINT slot = SlotOf(id);
    *srv = SrvGpu(slot);
    return !id || slot;
}

// The pack's threads for a cobweb (webs.h)
static bool EffectWeb(uint32_t id, float away, WebDraw* out) {
    const auto it = id ? g_tex.find(id) : g_tex.end();
    if (it == g_tex.end() || it->second.web < 0) return false;
    out->kind = &WebKindAt(it->second.web);
    const HdTexDraw d = HdTexUse(HdTexFor(out->kind->picture), 1, away);
    out->srv = SrvGpu(d.slot);
    out->share = (d.bits >> kTexShareAt) / 31.0f;
    return d.slot != 0;
}

// Scene (HDR) and its depth -> the shared targets, through the tone curve, scaled up to their size. Leaves those COMMON, the scene's RENDER_TARGET.
// The picture for the upscalers: made when first wanted, for the present output size.
static bool UpscaledTarget() {
    if (g_upscaled) {
        const D3D12_RESOURCE_DESC d = g_upscaled->GetDesc();
        if (d.Width == g_w && d.Height == g_h) return true;
        WaitIdle();
    }
    const D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, g_w, g_h, 1, 1, kSceneFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    if (FAILED(Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                 IID_PPV_ARGS(g_upscaled.ReleaseAndGetAddressOf())))) { RLog("no memory for the upscaled picture"); return false; }
    auto h = g_postHeap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += 5 * g_srvInc;
    Device()->CreateShaderResourceView(g_upscaled.Get(), nullptr, h);
    return true;
}
static bool Upscale(ID3D12GraphicsCommandList* cl, const FramePacket& p, UpscaleMode mode, bool reset, float dtMs) {
    const D3D12_RESOURCE_STATES rt = D3D12_RESOURCE_STATE_RENDER_TARGET, cs = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, ps = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    struct { ID3D12Resource* r; D3D12_RESOURCE_STATES from, to; } b[5] = {{g_scene.Get(), rt, cs}, {g_reactive.Get(), rt, cs}, {g_motionRT.Get(), ps, cs},
        {g_dsv.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, cs}, {g_upscaled.Get(), ps, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    for (auto& x : b) Barrier(x.r, x.from, x.to);
    UpscaleInputs in = {g_scene.Get(), g_dsv.Get(), g_motionRT.Get(), g_reactive.Get(), g_upscaled.Get(), g_rw, g_rh, g_w, g_h, {g_jitter[0], g_jitter[1]}};
    in.dtMs = dtMs;
    in.nearZ = p.proj[10] > 1 ? -p.proj[14] / p.proj[10] : 1;
    in.farZ = p.proj[10] > 1 ? -p.proj[14] / (p.proj[10] - 1) : 100000;
    in.fovY = 2 * atanf(1 / (p.proj[5] > 0.01f ? p.proj[5] : 1));
    in.reset = reset;
    const bool done = UpscaleRecord(cl, mode, p.upscale >> 8 & 255, p.upscale >> 16 & 255, in);
    for (auto& x : b) Barrier(x.r, x.to, x.from);
    return done;
}

static void PostTonemap(ID3D12GraphicsCommandList* cl, const FramePacket& p, float glow, bool upscaled) {
    Barrier(g_scene.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Barrier(g_color.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Barrier(g_depthRT.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv[2] = {Rtv(0), Rtv(5)};
    cl->OMSetRenderTargets(2, rtv, FALSE, nullptr);
    D3D12_VIEWPORT vp = {0, 0, (float)g_w, (float)g_h, 0, 1};
    D3D12_RECT sc = {0, 0, (LONG)g_w, (LONG)g_h};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);
    ID3D12DescriptorHeap* heaps[] = {g_postHeap.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(g_postRoot.Get());
    cl->SetPipelineState(g_postPso.Get());
    const float exposure = p.exposure > 0 ? p.exposure : 1.0f;
    uint32_t k[6] = {p.look};
    const float outSize[2] = {(float)g_w, (float)g_h};
    memcpy(&k[1], &exposure, 4);
    memcpy(&k[2], &glow, 4);
    k[3] = g_waterDrawn;
    g_waterDrawn = false;
    memcpy(&k[4], outSize, 8);
    cl->SetGraphicsRoot32BitConstants(0, 6, k, 0);
    auto table = g_postHeap->GetGPUDescriptorHandleForHeapStart();
    if (upscaled) table.ptr += 5 * g_srvInc;
    cl->SetGraphicsRootDescriptorTable(1, table);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
    Barrier(g_color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
    Barrier(g_depthRT.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
    Barrier(g_scene.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
}

const Mesh* FindWindow(const char* name, uint32_t seq, uint32_t* id) {   // the game's own model, once it has sent it
    for (const auto& m : g_meshes) if (m.second.worldSeq == seq && m.second.kind == MESH_STATIC && m.second.name == name) { *id = m.first; return &m.second; }
    return nullptr;
}
const VobInstance* DressWindows(const FramePacket& p, const VobInstance* instances, uint32_t* count) {
    if (!g_cutNow || g_windowPlaces.empty() || p.worldSeq != g_worldSeq) return instances;   // as long as the walls are open
    uint32_t in[2] = {}, out = 0, stone = 0;
    FindWindow(WindowModel(WINDOW_IN_1), p.worldSeq, &in[0]); FindWindow(WindowModel(WINDOW_IN_2), p.worldSeq, &in[1]);
    FindWindow(WindowModel(WINDOW_WOOD_OUT), p.worldSeq, &out); FindWindow(WindowModel(WINDOW_STONE_OUT), p.worldSeq, &stone);
    if (!in[0]) in[0] = in[1];
    if (!in[1]) in[1] = in[0];
    if (!out) out = stone;
    float cam[3];
    CameraOf(p, cam);
    g_dressed.assign(instances, instances ? instances + (std::min)(*count, kG2MaxInstances) : instances);
    static std::vector<uint8_t> done;
    done.assign(g_windowPlaces.size(), 0);
    for (VobInstance& v : g_dressed) {
        const bool painted = IsPainted(v.meshId);
        if (!painted) {
            const auto m = g_meshes.find(v.meshId);
            if (m == g_meshes.end() || !IsWindow(m->second.name)) continue;
        }
        for (size_t k = 0; k < g_windowPlaces.size(); ++k) {
            const WindowPlace& f = g_windowPlaces[k];
            if (done[k] || fabsf(v.world[12] - f.at[0]) > 4 || fabsf(v.world[13] - f.at[1]) > 4 || fabsf(v.world[14] - f.at[2]) > 4) continue;
            if (painted != ((f.kind & 7) >= WINDOW_PAINTED_RICH)) continue;
            done[k] = 1;
            if (f.indoors && painted && HdHas(WindowModel(f.kind | WINDOW_INDOORS)) && g_meshes.count(v.meshId + 2 * WINDOW_INDOORS)) {
                v.meshId += 2 * WINDOW_INDOORS;
                v.flags &= ~0xFF00u;                     // it has nothing that closes
            } else if (f.indoors && !painted && (f.kind == WINDOW_STONE_OUT || f.kind == WINDOW_WOOD_OUT) && in[f.other]) v.meshId = in[f.other];
            break;
        }
    }
    // The added ones do not depend on what the game shows: it leaves out what is on a wall's other side, and the wall is open there
    for (const WindowPlace& f : g_windowPlaces) {
        const uint32_t id = !f.bare ? 0 : f.toRoom ? in[f.other] : out;
        if (!id) continue;
        if (g_dressed.size() >= kG2MaxInstances) break;
        const float d[3] = {f.world[12] - cam[0], f.world[13] - cam[1], f.world[14] - cam[2]}, away = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float ahead = d[0] * p.view[2] + d[1] * p.view[6] + d[2] * p.view[10], back = -(d[0] * f.world[8] + d[1] * f.world[9] + d[2] * f.world[10]);   // back: so far behind its wall is the camera
        const bool seen = (away < 500 || ahead > -300) && (back < 0 || away < 6000);
        if (!seen && away > 6000) continue;
        VobInstance x = {};
        x.meshId = id;                                   // key 0: it never moves
        x.flags = G2VobPose(p.windowClosed[f.index] / 255.0f) | (seen ? 0u : (uint32_t)VOB_RAYS_ONLY);
        x.ambient = WindowAmbient(f.light, f.toRoom, p.lightLut[0]);
        memcpy(x.world, f.world, sizeof(x.world));
        g_dressed.push_back(x);
    }
    *count = (uint32_t)g_dressed.size();
    return g_dressed.data();
}
void HdFrame(bool on);
void DrawFirs(ID3D12GraphicsCommandList* cl, const FramePacket& p, Constants c, const float* cam);
static bool RenderDressed(const FramePacket& p, const VobInstance* instances, const uint8_t* modelSlot, const PreviewInstance* previews, const uint8_t* effectSlot);
bool RenderFrame(const FramePacket& p, const VobInstance* instances, const uint8_t* modelSlot, const PreviewInstance* previews,
                 const uint8_t* effectSlot) {
    uint32_t count = p.instanceCount;
    const VobInstance* dressed = DressWindows(p, instances, &count);
    const bool warm = AirIsWarm(p);
    g_under = p.water && WaterVertices().SizeInBytes && AirUnderWater(p.sky);
    if (dressed == instances && !warm && !g_under) return RenderDressed(p, instances, modelSlot, previews, effectSlot);
    static FramePacket q;
    q = p;
    q.instanceCount = count;
    if (warm) q.fog.color = AirWarm(p.fog.color, p.air, p.sky.rain);
    if (g_under) {                    // the sky is there above the water; WaterUnder draws the haze in place of the game's fog
        float most = 1;
        for (int i = 0; i < 3; ++i) { g_underHue[i] = (float)(p.fog.color >> (16 - 8 * i) & 255); most = (std::max)(most, g_underHue[i]); }
        const float sea[3] = {0.30f, 0.86f, 1.0f};   // the game's own colour, never far from that of water
        for (int i = 0; i < 3; ++i) g_underHue[i] = p.fog.enabled ? 0.5f * (g_underHue[i] / most + sea[i]) : sea[i];
        q.sky.on = 1; q.fog.enabled = 0; q.air = 0;
    }
    return RenderDressed(q, dressed, modelSlot, previews, effectSlot);
}
static bool RenderDressed(const FramePacket& p, const VobInstance* instances, const uint8_t* modelSlot, const PreviewInstance* previews,
                 const uint8_t* effectSlot) {
    if (!Setup()) return false;
    g_now = WindClock();
    // may wait for the graphics card: before Begin
    const uint32_t quality = p.upscale >> 8 & 255, preset = p.upscale >> 16 & 255;
    UpscaleMode mode = (UpscaleMode)(p.upscale & 255);
    if (!(UpscaleAvailable() & (uint32_t)mode) || (uint32_t)mode > 2 || !g_color || !UpscaledTarget()) mode = UpscaleMode::Off;   // then the plain picture
    const float scale = mode == UpscaleMode::Off ? p.renderScale : 1 / UpscaleRatio(quality);
    const bool targets = g_color && g_depthRT && SizeTargets(Scaled(g_w, scale), Scaled(g_h, scale));
    if (targets && UpscaleNeedsIdle(mode, quality, preset, g_rw, g_rh, g_w, g_h)) { WaitIdle(); UpscaleRelease(); }
    if (mode != UpscaleMode::Off) {   // the pattern is longer the more output pixels a drawn one stands for
        const float ratio = UpscaleRatio(quality);
        Halton(++g_jitterFrame % (uint32_t)ceilf(8 * ratio * ratio), g_jitter);
    } else if (g_jitterFrame) { g_jitter[0] = g_jitter[1] = 0; g_jitterFrame = 0; }
    const bool wantMotion = g_motion || mode != UpscaleMode::Off || p.frameGen;
    ++g_sinceBetween;
    g_cut = true;
    bool upscaled = false;
    static double hdClock = 0;
    const double hdStep = g_now - hdClock;
    hdClock = g_now;
    ++g_frameNo;
    HdFrame(p.highDetail != 0);
    if (const bool want = !g_cutGroups.empty() && (p.highDetail != 0 || g_firs.share > 0 || (g_roundTowers && g_land.share > 0)); want != g_cutNow) {   // the detailed firs are drawn from the cut level's indices
        WaitIdle();
        g_cutNow = want;
        RtNewLevel();
    }
    RoundFrame(p.highDetail != 0, (float)(std::max)(0.0, hdStep));
    g_landStep = (float)(std::max)(0.0, hdStep);
    ID3D12GraphicsCommandList* cl = Begin();
    HdTexFrame(cl, p.highDetail != 0, (float)hdStep, {[]() -> UINT { if (g_nextSlot + 2 > kSrvSlots - 6) return 0; g_nextSlot += 2; return g_nextSlot - 2; }, SrvCpu});
    GpuTimerBegin(cl);
    if (targets) {
        float cam[3];
        CameraOf(p, cam);
        if (g_worldSeq && p.worldSeq == g_worldSeq && g_vb) RainMap(cl, p, cam, {g_vbv, g_ibv, g_ownIndices, g_worldSeq, WaterVertices(), WaterIndices(), WaterIndices().SizeInBytes / 4});
        const float clear[4] = {((p.clearColor >> 16) & 255) / 255.0f, ((p.clearColor >> 8) & 255) / 255.0f, (p.clearColor & 255) / 255.0f,
                                (p.clearColor >> 24) / 255.0f};
        const float one[4] = {1, 1, 1, 1};
        D3D12_CPU_DESCRIPTOR_HANDLE rtv[3] = {Rtv(2), Rtv(1), Rtv(6)}, dsv = g_dsvHeap->GetCPUDescriptorHandleForHeapStart();
        cl->ClearRenderTargetView(rtv[0], clear, 0, nullptr);
        cl->ClearRenderTargetView(rtv[1], one, 0, nullptr);
        const float none[4] = {kNoMotion, kNoMotion, kNoMotion, kNoMotion}, zero[4] = {};
        cl->ClearRenderTargetView(rtv[2], none, 0, nullptr);
        cl->ClearRenderTargetView(Rtv(7), zero, 0, nullptr);
        if (g_hist.valid && HistoryCut(g_hist.packet, p)) g_hist.valid = false;
        if (!g_hist.valid) { g_hist.vobs.clear(); g_hist.models.clear(); }
        g_histNext.vobs.clear(); g_histNext.models.clear();
        g_histNext.valid = false;
        cl->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        float glow = 0;
        if (g_worldSeq && p.worldSeq == g_worldSeq && !g_groups.empty()) {
            g_models.in.clear();
            if (modelSlot && p.modelCount) CopyModels(p, modelSlot);
            g_mirrors = p.rays >= RAYS_VERY_HIGH;
            g_gbuffer = (g_rays || p.rays) && g_gAlbedo && GatherRays(cl, p, instances, modelSlot, cam);
            GpuStepDone(cl, STEP_RAYSCENE);
            if (g_gbuffer) {
                const D3D12_CPU_DESCRIPTOR_HANDLE all[6] = {rtv[0], rtv[1], rtv[2], Rtv(9), Rtv(10), Rtv(11)};
                cl->ClearRenderTargetView(all[3], zero, 0, nullptr);
                cl->ClearRenderTargetView(all[4], zero, 0, nullptr);
                cl->ClearRenderTargetView(all[5], zero, 0, nullptr);
                cl->OMSetRenderTargets(6, all, FALSE, &dsv);
            } else {
                RtNone();
                RtLightSkipped();
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
            }
            const float sx = (float)g_rw / g_w, sy = (float)g_rh / g_h;
            D3D12_VIEWPORT vp = {p.viewport[0] * sx, p.viewport[1] * sy, p.viewport[2] * sx, p.viewport[3] * sy, 0, 1};
            if (vp.Width <= 0 || vp.Height <= 0) vp = {0, 0, (float)g_rw, (float)g_rh, 0, 1};
            D3D12_RECT sc = {0, 0, (LONG)g_rw, (LONG)g_rh};
            cl->RSSetViewports(1, &vp);
            cl->RSSetScissorRects(1, &sc);
            ID3D12DescriptorHeap* heaps[] = {g_srvHeap.Get()};
            cl->SetDescriptorHeaps(1, heaps);
            cl->SetGraphicsRootSignature(g_root.Get());
            cl->SetPipelineState((g_gbuffer ? g_psoG : g_pso).Get());
            cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            cl->IASetVertexBuffers(0, 1, &g_vbv);
            cl->IASetIndexBuffer(&g_ibv);
            Constants c = {};
            MotionConstants mc = {};
            ViewProj(p, c.viewProj);
            memcpy(g_histNext.viewProj, c.viewProj, sizeof(c.viewProj));   // without jitter
            memcpy(mc.prevViewProj, g_hist.valid ? g_hist.viewProj : c.viewProj, sizeof(mc.prevViewProj));
            mc.viewport[0] = vp.TopLeftX; mc.viewport[1] = vp.TopLeftY; mc.viewport[2] = vp.Width; mc.viewport[3] = vp.Height;
            memcpy(mc.jitter, g_jitter, sizeof(mc.jitter));
            mc.prevTime = (float)(g_hist.valid ? g_hist.time : g_now);
            mc.treeWind = p.treeWind;
            mc.dots[0] = mode == UpscaleMode::Off ? 0.0f : fmodf((g_jitterFrame & 1023) * 0.61803399f, 1);
            g_rockShare = p.highDetail ? (std::min)(1.0f, g_rockShare + g_landStep) : (std::max)(0.0f, g_rockShare - g_landStep);
            mc.dots[1] = g_rockShare;
            LandFrame(cl, p.highDetail != 0, g_landStep);
            memcpy(mc.landEye, cam, 12);
            mc.landEye[3] = g_land.share;
            mc.cutoutBias = log2f((float)g_rw / g_w);
            mc.mipBias = mc.cutoutBias - (mode == UpscaleMode::Off ? 0 : 0.5f);
            const float jitterNdc[2] = {2 * g_jitter[0] / vp.Width, -2 * g_jitter[1] / vp.Height};
            for (int r = 0; r < 4; ++r) for (int k = 0; k < 2; ++k) c.viewProj[r * 4 + k] += jitterNdc[k] * c.viewProj[r * 4 + 3];
            for (int r = 0; r < 4; ++r) c.viewZ[r] = p.view[r * 4 + 2];
            c.fogColor[0] = ((p.fog.color >> 16) & 255) / 255.0f;
            c.fogColor[1] = ((p.fog.color >> 8) & 255) / 255.0f;
            c.fogColor[2] = (p.fog.color & 255) / 255.0f;
            c.fogColor[3] = p.fog.enabled ? 1.0f : 0.0f;
            c.fogRange[0] = p.fog.start; c.fogRange[1] = p.fog.end;
            uint8_t* lc = g_lightCpu + (size_t)g_fi * kLightCB;   // this frame's slot (its allocator was waited for)
            memcpy(lc, p.lightLut, sizeof(p.lightLut));
            KeyLight(p.sky, mc.keyLight);
            memcpy(lc + kMotionAt, &mc, sizeof(mc));
            MotionConstants plain = mc;
            const float over[4] = {-0.40f, 0.59f, -0.70f, 0.8f};   // over the shoulder: camera space
            memcpy(plain.keyLight, over, sizeof(over));
            plain.mipBias = plain.cutoutBias = 0;
            memcpy(lc + kMotionAt + 256, &plain, sizeof(plain));   // the previews are not scaled up
            const D3D12_GPU_VIRTUAL_ADDRESS motionCB = g_lightCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kLightCB + kMotionAt;
            cl->SetGraphicsRootConstantBufferView(8, motionCB);
            const uint32_t ops[12] = {p.texOp[0][0], p.texOp[0][1], p.texOp[1][0], p.texOp[1][1],
                                      p.texSrc[0][0], p.texSrc[0][1], p.texSrc[1][0], p.texSrc[1][1], p.alphaRef, 0, g_treeCount, 0};
            const float windTime = (float)g_now, roomFog = p.darkRooms ? 0 : p.rays && RtAvailable() ? 1 : p.sky.on ? 0.3f + 0.55f * p.sky.rain : 0.3f;
            memcpy(lc + sizeof(p.lightLut), ops, sizeof(ops));
            memcpy(lc + sizeof(p.lightLut) + 9 * 4, &windTime, 4);
            memcpy(lc + sizeof(p.lightLut) + 11 * 4, &roomFog, 4);
            cl->SetGraphicsRootShaderResourceView(4, g_trees->GetGPUVirtualAddress());
            cl->SetGraphicsRootConstantBufferView(3, g_lightCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kLightCB);
            {   // built in ordinary memory: the upload heap is slow to read back
                static std::vector<uint32_t> grid(kLightWords);
                const WorldLight* pl = effectSlot ? (const WorldLight*)G2SlotLights((uint8_t*)effectSlot) : nullptr;
                const uint32_t used = BuildLightGrid(pl, pl ? p.lightCount : 0, cam, grid.data());
                memcpy(g_pointCpu + (size_t)g_fi * kLightWords, grid.data(), used * 4ull);
                cl->SetGraphicsRootShaderResourceView(7, g_pointLights->GetGPUVirtualAddress() + 4ull * kLightWords * g_fi);
            }
            const bool firs = g_firs.ib && g_firs.share > 0;
            if (firs) cl->IASetIndexBuffer(&g_firs.ibv);
            const bool ownFalls = p.water && WaterHasFalls();
            for (size_t gi = 0; gi < g_groups.size(); ++gi) {
                const WorldGroup& g = LevelNow()[gi];
                const WorldMaterial& m = g_mats[g.matIndex];
                if (m.fall && ownFalls) continue;
                c.alphaTest = m.alphaMode == WORLD_ALPHA_TEST || TexCutout(m.texId) ? 1 : 0;
                c.hasLightmap = g.lmTexId && SlotOf(g.lmTexId) ? 1 : 0;
                const HdTexDraw td = DrawTex(m.texId, GroupAway(gi, cam));
                const UINT slot = td.slot;
                c.alphaTest |= td.bits | (m.rock == 1 && g_rockShare > 0 ? 1u << 8 : 0);
                cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
                if (m.texId && !slot) NoteMissing(m.texId, "world material");
                cl->SetGraphicsRootDescriptorTable(1, SrvGpu(slot));
                cl->SetGraphicsRootDescriptorTable(2, SrvGpu(SlotOf(g.lmTexId)));
                const uint32_t kept = firs ? g_firs.kept[gi] : g.indexCount;
                if (gi < g_land.at.size() && g_land.at[gi].second > g_land.at[gi].first && g_land.share > 0 && kept == g.indexCount && g_landPso[g_gbuffer]) {
                    cl->IASetIndexBuffer(&g_land.ibv);
                    static std::vector<const LandCell*> bent;
                    bent.clear();
                    uint32_t from = 0, n = 0;                // neighbours that are drawn plain go together
                    auto plain = [&](uint32_t at, uint32_t many) {
                        if (n && from + n == at) { n += many; return; }
                        if (n) cl->DrawIndexedInstanced(n, 1, from, 0, 0);
                        from = at; n = many;
                    };
                    for (uint32_t ci = g_land.at[gi].first; ci < g_land.at[gi].second; ++ci) {
                        const LandCell& cell = g_land.cells[ci];
                        if (!LandSeen(cell, c.viewProj)) continue;
                        const float d[3] = {cell.at[0] - cam[0], cell.at[1] - cam[1], cell.at[2] - cam[2]};
                        const bool round = cell.bent && sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - cell.radius < kLandRounded;
                        if (round) bent.push_back(&cell);
                        const uint32_t skip = round ? cell.bent * 3 : 0;
                        if (const uint32_t many = (cell.bent + cell.plain) * 3 - skip) plain(cell.firstIndex + skip, many);
                    }
                    plain(~0u, 0);
                    if (!bent.empty()) {
                        cl->SetPipelineState(g_landPso[g_gbuffer].Get());
                        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
                        for (const LandCell* cell : bent) {
                            cl->SetGraphicsRootShaderResourceView(9, g_land.buf->GetGPUVirtualAddress() + (uint64_t)cell->firstTri * sizeof(LandTri));
                            cl->DrawIndexedInstanced(cell->bent * 3, 1, cell->firstIndex, 0, 0);
                        }
                        cl->SetPipelineState((g_gbuffer ? g_psoG : g_pso).Get());
                        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                    }
                    cl->IASetIndexBuffer(firs ? &g_firs.ibv : &g_ibv);
                } else if (kept) cl->DrawIndexedInstanced(kept, 1, g.firstIndex, 0, 0);
                if (kept < g.indexCount && g_firs.share < 1) {   // the firs of the level itself, going or coming back
                    c.alphaTest |= HdDither(g_firs.share, true);
                    cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
                    cl->DrawIndexedInstanced(g.indexCount - kept, 1, g.firstIndex + kept, 0, 0);
                }
            }
            DrawFirs(cl, p, c, cam);
            DrawClutter(cl, p, c);
            DrawFloor(cl, p, c, cam);
            g_seeThrough.clear(); g_posed.clear(); g_poseUsed = 0; g_vobsDrawn = 0;
            if (instances && p.instanceCount) DrawVobs(cl, p, instances, c);
            if (!g_models.in.empty()) DrawModels(cl, p, c);
            GpuStepDone(cl, STEP_SOLID);
            if (g_gbuffer) {   // Phase 3: the light by rays, then the picture
                const D3D12_RESOURCE_STATES rt = D3D12_RESOURCE_STATE_RENDER_TARGET, sr = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
                ID3D12Resource* const in[5] = {g_sceneZ.Get(), g_gAlbedo.Get(), g_gNormal.Get(), g_solidMotion.Get(), g_gBump.Get()};
                for (ID3D12Resource* r : in) Barrier(r, rt, sr);
                RtFrame rf = {&p, g_pointLights->GetGPUVirtualAddress() + 4ull * kLightWords * g_fi, vp, {jitterNdc[0], jitterNdc[1]}, {}, roomFog, rtv[0], g_fi};
                memcpy(rf.fogColor, c.fogColor, sizeof(rf.fogColor));
                memcpy(rf.viewZ, c.viewZ, sizeof(rf.viewZ));
                rf.follows = g_hist.valid;
                memcpy(rf.prevViewProj, mc.prevViewProj, sizeof(rf.prevViewProj));
                rf.time = g_now;
                rf.water = p.water && WaterVertices().SizeInBytes;
                RtLightDraw(cl, rf);
                for (ID3D12Resource* r : in) Barrier(r, sr, rt);
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
            }
            if (p.sky.on) {
                DrawSky(cl, p, c, jitterNdc);
            }
            WaterFrame wf = {};
            if (p.water && WaterVertices().SizeInBytes) {   // Phase 1F: over everything solid; effects come on top
                if (p.sky.on) DrawSkyMap(cl, p, c);
                Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                wf = {g_srvHeap.Get(), SrvGpu(kSrvSlots - 4), g_scene.Get(), rtv[0], Rtv(7), dsv, EffectTexture, c.viewProj, c.viewZ, c.fogColor, cam,
                                 g_lightCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kLightCB, g_pointLights->GetGPUVirtualAddress() + 4ull * kLightWords * g_fi, vp};
                const uint32_t bright = p.lightLut[0][170];   // open ground
                for (int i = 0; i < 3; ++i) wf.sprayLight[i] = bright >> 24 ? ((bright >> (16 - 8 * i)) & 255) / 255.0f : 0.6f;
                wf.time = g_now;
                wf.slot = g_fi;
                wf.under = g_under;
                cl->RSSetViewports(1, &vp);
                cl->RSSetScissorRects(1, &sc);
                const bool water = WaterDraw(cl, p, wf);
                Barrier(g_dsv.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
                Barrier(g_waterZ.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
                cl->CopyResource(g_waterZ.Get(), g_dsv.Get());
                Barrier(g_dsv.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
                Barrier(g_waterZ.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                g_waterDrawn = water;
                Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
            }
            if (!g_seeThrough.empty()) {         // after the water: a fading object's depth would cut a hole in it
                cl->SetGraphicsRootSignature((RtLit() ? g_rayRoot : g_root).Get());   // the see-through objects' bindings again
                if (RtLit()) RtBindDraw(cl, 9);
                cl->SetGraphicsRootShaderResourceView(4, g_trees->GetGPUVirtualAddress());
                cl->SetGraphicsRootConstantBufferView(3, g_lightCB->GetGPUVirtualAddress() + (uint64_t)g_fi * kLightCB);
                cl->SetGraphicsRootDescriptorTable(2, SrvGpu(0));
                cl->SetGraphicsRootConstantBufferView(8, motionCB);
                DrawSeeThrough(cl, c);
            }
            if (g_under && g_waterDrawn) {
                const D3D12_RESOURCE_STATES rt = D3D12_RESOURCE_STATE_RENDER_TARGET, sr = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                Barrier(g_sceneZ.Get(), rt, sr);
                cl->RSSetViewports(1, &vp);
                cl->RSSetScissorRects(1, &sc);
                WaterUnder(cl, p, wf, SrvGpu(kSrvSlots - 6), g_underHue);
                Barrier(g_sceneZ.Get(), sr, rt);
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
            }
            if (p.air > 0 && RtLit()) {        // haze and mist over it all; flames and smoke come on top
                const D3D12_RESOURCE_STATES rt = D3D12_RESOURCE_STATE_RENDER_TARGET, sr = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                Barrier(g_sceneZ.Get(), rt, sr);
                cl->RSSetViewports(1, &vp);
                cl->RSSetScissorRects(1, &sc);
                RtAirDraw(cl, rtv[0]);
                Barrier(g_sceneZ.Get(), sr, rt);
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
            }
            if (effectSlot && p.effectDraws) {   // Phase 1H: over everything solid, the depth readable meanwhile
                Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                const EffectsFrame ef = {g_srvHeap.Get(), SrvGpu(kSrvSlots - (g_waterDrawn ? 6 : 1)), rtv[0], Rtv(7), dsv, EffectTexture, EffectWeb, c.viewProj, c.fogColor, cam, g_fi, g_gbuffer};
                if (EffectsDraw(cl, p, effectSlot, ef)) glow = p.glow * 2.0f;
                Barrier(g_sceneZ.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
                cl->OMSetRenderTargets(3, rtv, FALSE, &dsv);
                cl->RSSetViewports(1, &vp);
                cl->RSSetScissorRects(1, &sc);
            }
            const D3D12_CPU_DESCRIPTOR_HANDLE rainRtv[2] = {rtv[0], Rtv(7)};
            cl->OMSetRenderTargets(2, rainRtv, FALSE, &dsv);
            FliesDraw(cl, p, cam, c.viewProj, vp.Height, g_fliesAt, g_fliesSeen);
            if (!g_under) RainDraw(cl, p, cam, c.viewProj, c.fogColor, vp.Height);
            float back[16];
            if (wantMotion && Reprojection(g_histNext.viewProj, mc.prevViewProj, back)) {
                memcpy(g_betweenBack, back, sizeof(back));
                const D3D12_RESOURCE_STATES rt = D3D12_RESOURCE_STATE_RENDER_TARGET, sr = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, dw = D3D12_RESOURCE_STATE_DEPTH_WRITE;
                Barrier(g_solidMotion.Get(), rt, sr); Barrier(g_sceneZ.Get(), rt, sr); Barrier(g_dsv.Get(), dw, sr); Barrier(g_motionRT.Get(), sr, rt);
                MotionFill(cl, Rtv(8), g_rw, g_rh, back, mc.viewport, g_jitter, p.proj[10]);
                Barrier(g_solidMotion.Get(), sr, rt); Barrier(g_sceneZ.Get(), sr, rt); Barrier(g_dsv.Get(), sr, dw); Barrier(g_motionRT.Get(), rt, sr);
            }
            const double dt = g_hist.valid ? (g_now - g_hist.time) * 1000 : 0;
            g_betweenDt = (float)(dt > 0.1 && dt < 200 ? dt : 16.7);
            if (mode != UpscaleMode::Off) upscaled = Upscale(cl, p, mode, !g_hist.valid, g_betweenDt);
            g_cut = !g_hist.valid || !wantMotion;
            g_histNext.valid = true;
            g_histNext.packet = p;
            g_histNext.time = g_now;
            g_histNext.slot = g_fi;
        }
        std::swap(g_hist, g_histNext);
        RtLightOver();
        PostTonemap(cl, p, glow, upscaled);
        if (previews && p.previewCount && g_worldSeq && p.worldSeq == g_worldSeq) RenderPreviews(cl, p, previews, p.previewCount);
    }
    GpuTimerEnd(cl);
    if (g_shared && p.fenceWait) Queue()->Wait(g_shared.Get(), p.fenceWait);
    Submit();
    if (g_shared && p.fenceSignal) {
        const HRESULT hr = Queue()->Signal(g_shared.Get(), p.fenceSignal);
        if (FAILED(hr)) RLog("frame %u: shared fence Signal(%llu) failed %08lX", p.frameSeq, (unsigned long long)p.fenceSignal, (unsigned long)hr);
        g_lastSignal = p.fenceSignal;
    }
    return targets;
}

bool RenderBetween(uint32_t mode, uint64_t fenceWait, uint64_t fenceSignal) {
    const bool follows = g_sinceBetween == 1 && g_betweenMode == mode && !g_cut;   // it has seen the frame before
    const bool can = Device() && (FrameGenAvailable() & mode) && mode <= 2 && g_final && g_between && g_hist.valid && g_motionRT && g_sceneZ;
    g_sinceBetween = 0;
    g_betweenMode = can ? mode : 0;
    if (!Device()) return false;
    if (can && FrameGenNeedsIdle(mode, g_rw, g_rh, g_w, g_h)) { WaitIdle(); FrameGenRelease(); }
    ID3D12GraphicsCommandList* cl = Begin();
    bool made = false;
    if (can) {
        const FramePacket& p = g_hist.packet;
        const D3D12_RESOURCE_STATES co = D3D12_RESOURCE_STATE_COMMON, ps = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                    all = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        struct { ID3D12Resource* r; D3D12_RESOURCE_STATES from, to; } b[5] = {{g_final.Get(), co, all}, {g_color.Get(), co, all}, {g_motionRT.Get(), ps, all},
            {g_sceneZ.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, all}, {g_between.Get(), co, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
        for (auto& x : b) Barrier(x.r, x.from, x.to);
        BetweenInputs in = {g_final.Get(), g_color.Get(), g_motionRT.Get(), g_sceneZ.Get(), g_between.Get(), g_rw, g_rh, g_w, g_h};
        memcpy(in.viewToClip, p.proj, sizeof(in.viewToClip));
        const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (!Reprojection(p.proj, identity, in.clipToView)) memcpy(in.clipToView, identity, sizeof(identity));
        memcpy(in.clipToPrevClip, g_betweenBack, sizeof(g_betweenBack));
        if (!Reprojection(g_betweenBack, identity, in.prevClipToClip)) memcpy(in.prevClipToClip, identity, sizeof(identity));
        in.jitter[0] = g_jitter[0]; in.jitter[1] = g_jitter[1];
        in.dtMs = g_betweenDt;
        in.nearZ = p.proj[10] > 1 ? -p.proj[14] / p.proj[10] : 1;
        in.farZ = p.proj[10] > 1 ? -p.proj[14] / (p.proj[10] - 1) : 100000;
        in.fovY = 2 * atanf(1 / (p.proj[5] > 0.01f ? p.proj[5] : 1));
        in.reset = !follows;
        static uint64_t id = 0;
        in.frameId = ++id;
        made = FrameGenRecord(cl, mode, in) && follows;
        for (auto& x : b) Barrier(x.r, x.to, x.from);
    }
    if (g_shared && fenceWait) Queue()->Wait(g_shared.Get(), fenceWait);
    Submit();
    if (g_shared && fenceSignal) { Queue()->Signal(g_shared.Get(), fenceSignal); g_lastSignal = fenceSignal; }
    return made;
}

static float Half(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e ? ldexpf((float)(1024 + m), e - 25) : ldexpf((float)m, -24);
    return h & 0x8000 ? -v : v;
}
bool ReadBackLight(uint32_t x, uint32_t y, float rgb[3], bool smooth) {
    ID3D12Resource* const src = smooth ? RtSmoothLight() : RtDirectLight();
    if (!g_gbuffer || !src || x >= g_rw || y >= g_rh) return false;
    auto rb = Buffer(D3D12_HEAP_TYPE_READBACK, 256, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!rb) return false;
    ID3D12GraphicsCommandList* cl = Begin();
    const D3D12_RESOURCE_STATES sr = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    Barrier(src, sr, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION s = {src, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, d = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    d.PlacedFootprint.Footprint = {DXGI_FORMAT_R16G16B16A16_FLOAT, 1, 1, 1, 256};
    const D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
    cl->CopyTextureRegion(&d, 0, 0, 0, &s, &box);
    Barrier(src, D3D12_RESOURCE_STATE_COPY_SOURCE, sr);
    Submit();
    WaitIdle();
    uint16_t* q = nullptr;
    rb->Map(0, nullptr, (void**)&q);
    for (int i = 0; i < 3; ++i) rgb[i] = Half(q[i]);
    rb->Unmap(0, nullptr);
    return true;
}
void GpuStepDone(ID3D12GraphicsCommandList* cl, GpuStep step) { Stamp(cl, step + 2); }
bool ReadBackGBuffer(uint32_t x, uint32_t y, uint32_t* albedo, float normal[3]) {
    if (!g_gbuffer || !g_gAlbedo || x >= g_rw || y >= g_rh) return false;
    auto rb = Buffer(D3D12_HEAP_TYPE_READBACK, 1024, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!rb) return false;
    ID3D12GraphicsCommandList* cl = Begin();
    ID3D12Resource* src[2] = {g_gAlbedo.Get(), g_gNormal.Get()};
    for (int i = 0; i < 2; ++i) {
        Barrier(src[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION s = {src[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, d = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        d.PlacedFootprint.Offset = (UINT64)i * 512;
        d.PlacedFootprint.Footprint = {i ? kNormalFormat : kAlbedoFormat, 1, 1, 1, 256};
        const D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
        cl->CopyTextureRegion(&d, 0, 0, 0, &s, &box);
        Barrier(src[i], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    Submit();
    WaitIdle();
    uint8_t* q = nullptr;
    uint32_t n = 0;
    rb->Map(0, nullptr, (void**)&q);
    memcpy(albedo, q, 4);
    memcpy(&n, q + 512, 4);
    rb->Unmap(0, nullptr);
    for (int i = 0; i < 3; ++i) normal[i] = (n >> (10 * i) & 1023) / 1023.0f * 2 - 1;
    return true;
}
bool ReadBackMotion(uint32_t x, uint32_t y, float motion[2], float* reactive) {
    if (!g_motionRT || x >= g_rw || y >= g_rh) return false;
    auto rb = Buffer(D3D12_HEAP_TYPE_READBACK, 512, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!rb) return false;
    ID3D12GraphicsCommandList* cl = Begin();
    ID3D12Resource* src[2] = {g_motionRT.Get(), g_reactive.Get()};
    const D3D12_RESOURCE_STATES state[2] = {D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
    const DXGI_FORMAT fmt[2] = {kMotionFormat, kReactiveFormat};
    for (int i = 0; i < 2; ++i) {
        Barrier(src[i], state[i], D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION s = {src[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, d = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        d.PlacedFootprint.Offset = (UINT64)i * 256;
        d.PlacedFootprint.Footprint = {fmt[i], 1, 1, 1, 256};
        const D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
        cl->CopyTextureRegion(&d, 0, 0, 0, &s, &box);
        Barrier(src[i], D3D12_RESOURCE_STATE_COPY_SOURCE, state[i]);
    }
    Submit();
    WaitIdle();
    uint8_t* p = nullptr;
    rb->Map(0, nullptr, (void**)&p);
    uint16_t h[2];
    memcpy(h, p, 4);
    motion[0] = Half(h[0]); motion[1] = Half(h[1]);
    *reactive = p[256] / 255.0f;
    rb->Unmap(0, nullptr);
    return true;
}
void WantRays(bool on) { g_rays = on; }
void SetJitter(float x, float y) { g_jitter[0] = x; g_jitter[1] = y; }
void SetClock(double seconds) { g_testClock = seconds; }
void WantMotion(bool on) { g_motion = on; }

bool ReadBack(uint32_t x, uint32_t y, uint32_t* rgba, float* depth) {
    if (!g_color || x >= g_w || y >= g_h) return false;
    auto rb = Buffer(D3D12_HEAP_TYPE_READBACK, 512, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!rb) return false;
    ID3D12GraphicsCommandList* cl = Begin();
    ID3D12Resource* src[2] = {g_color.Get(), g_depthRT.Get()};
    const DXGI_FORMAT fmt[2] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT};
    for (int i = 0; i < 2; ++i) {
        Barrier(src[i], D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION s = {src[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, d = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        d.PlacedFootprint.Offset = (UINT64)i * 256;
        d.PlacedFootprint.Footprint = {fmt[i], 1, 1, 1, 256};
        D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
        cl->CopyTextureRegion(&d, 0, 0, 0, &s, &box);
        Barrier(src[i], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    }
    Submit();
    WaitIdle();
    uint8_t* p = nullptr;
    rb->Map(0, nullptr, (void**)&p);
    memcpy(rgba, p, 4);
    memcpy(depth, p + 256, 4);
    rb->Unmap(0, nullptr);
    return true;
}

bool HasPreviewAtlas() { return g_preview != nullptr; }
bool ReadBackPreview(uint32_t x, uint32_t y, uint32_t* rgba) {
    if (!g_preview || x >= kG2PreviewAtlas || y >= kG2PreviewAtlas) return false;
    auto rb = Buffer(D3D12_HEAP_TYPE_READBACK, 256, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!rb) return false;
    ID3D12GraphicsCommandList* cl = Begin();
    Barrier(g_preview.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION s = {g_preview.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, d = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    d.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 256};
    D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
    cl->CopyTextureRegion(&d, 0, 0, 0, &s, &box);
    Barrier(g_preview.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    Submit();
    WaitIdle();
    uint8_t* q = nullptr;
    rb->Map(0, nullptr, (void**)&q);
    memcpy(rgba, q, 4);
    rb->Unmap(0, nullptr);
    return true;
}

GpuStats GpuFrameStats(bool reset) {
    const GpuStats s = g_gpu;
    if (reset) g_gpu = {};
    return s;
}
double LastGpuFrameMs() { return g_lastGpuMs; }

void ShutdownWorld() {
    HdClose();
    if (Device()) WaitIdle();
    HdTexClose(); HdTexForgetSlots();
    FirsStop();
    g_hd.clear(); g_hdNext = {}; g_hair = {};
    g_tsHeap.Reset(); g_tsRead.Reset();
    for (bool& b : g_tsPending) b = false;
    g_tex.clear();
    g_vb.Reset(); g_ib.Reset(); g_mats.clear(); g_groups.clear(); g_cutGroups.clear(); g_rayGroups.clear(); g_openings.clear(); g_windowPlaces.clear(); g_cutNow = false; g_worldSeq = 0;
    g_meshes.clear();
    WaterReset();
    RtLightReset();
    RtReset();
    FrameGenRelease(); UpscaleShutdown(); g_upscaled.Reset(); g_final.Reset(); g_between.Reset(); MotionReset(); g_hist = {}; g_histNext = {};
    g_skyMap.Reset(); g_skyMapPso.Reset();
    g_color.Reset(); g_depthRT.Reset(); g_dsv.Reset(); g_shared.Reset(); g_scene.Reset(); g_sceneZ.Reset(); g_waterZ.Reset(); g_solidMotion.Reset(); g_reactive.Reset(); g_motionRT.Reset(); g_rw = g_rh = 0;
    g_postPso.Reset(); g_postRoot.Reset(); g_skyPso.Reset(); g_skyRoot.Reset(); RainReset(); FliesReset(); EffectsReset(); g_postHeap.Reset();
    g_white.Reset(); g_cl.Reset();
    if (g_pointLights) { g_pointLights->Unmap(0, nullptr); g_pointCpu = nullptr; g_pointLights.Reset(); }
    if (g_lightCB) { g_lightCB->Unmap(0, nullptr); g_lightCpu = nullptr; g_lightCB.Reset(); }
    if (g_vobCB) { g_vobCB->Unmap(0, nullptr); g_vobCpu = nullptr; g_vobCB.Reset(); }
    g_vobDepthPso.Reset(); g_vobFadePso.Reset(); g_vobFaintPso.Reset(); g_vobGlassPso.Reset(); g_seeThrough.clear();
    g_rayRoot.Reset(); for (auto& q : g_vobRayPso) q.Reset();
    if (g_roundWork.valid()) g_roundWork.get();
    g_roundWaiting.clear();
    for (auto& g : g_roundPso) for (auto& q : g) q.Reset();
    if (g_land.work.valid()) g_land.work.wait();
    g_land = {};
    for (auto& q : g_landPso) q.Reset();
    g_vobPso.Reset(); g_previewPso.Reset(); g_previewSolidPso.Reset(); g_averagePso.Reset(); g_preview.Reset(); g_previewFine.Reset(); g_previewDsv.Reset();
    if (g_previewCB) { g_previewCB->Unmap(0, nullptr); g_previewCpu = nullptr; g_previewCB.Reset(); }
    if (g_modelCB) { g_modelCB->Unmap(0, nullptr); g_modelCpu = nullptr; g_modelCB.Reset(); }
    if (g_poseBuf) { g_poseBuf->Unmap(0, nullptr); g_poseCpu = nullptr; g_poseBuf.Reset(); }
    g_posed.clear(); g_poseUsed = 0;
    if (g_nodeBuf) { g_nodeBuf->Unmap(0, nullptr); g_nodeCpu = nullptr; g_nodeBuf.Reset(); }
    if (g_morphBuf) { g_morphBuf->Unmap(0, nullptr); g_morphCpu = nullptr; g_morphBuf.Reset(); }
    g_skinPso.Reset(); g_rigidPso.Reset(); g_boundPso[0].Reset(); g_boundPso[1].Reset(); g_furPso[0].Reset(); g_furPso[1].Reset(); g_hairPso[0].Reset(); g_hairPso[1].Reset(); g_furIb.Reset();
    if (g_floorJob.valid()) g_floorJob.get();
    g_floor = {}; g_floorPso.Reset(); g_floorPsoG.Reset(); g_floorBuf.Reset(); g_floorCB.Reset(); g_floorMesh.Reset();
    g_psoG.Reset(); g_clutterPsoG.Reset(); g_vobPsoG.Reset(); g_rigidPsoG.Reset(); g_skinPsoG.Reset(); g_gAlbedo.Reset(); g_gNormal.Reset(); g_gBump.Reset();
    for (auto& a : g_alloc) a.Reset();
    g_srvHeap.Reset(); g_rtvHeap.Reset(); g_dsvHeap.Reset(); g_pso.Reset(); g_root.Reset();
    g_ready = false;
    g_nextSlot = 1;
    g_freeSlots.clear();
}
// Some textures and models a frame go to the graphics card; and the shares move on. Not inside Begin .. Submit.
bool FurIndices() {
    if (g_furIb) return true;
    const uint64_t size = (uint64_t)kHdMostBlades * 36;
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, size, D3D12_RESOURCE_STATE_GENERIC_READ), vram = Buffer(D3D12_HEAP_TYPE_DEFAULT, size, D3D12_RESOURCE_STATE_COMMON);
    uint32_t* p = nullptr;
    if (!up || !vram || FAILED(up->Map(0, nullptr, (void**)&p))) return false;
    for (uint32_t b = 0; b < kHdMostBlades; ++b) for (uint32_t k : {0u, 1u, 3u, 0u, 3u, 2u, 2u, 3u, 4u}) *p++ = b * 5 + k;
    up->Unmap(0, nullptr);
    Begin();
    g_cl->CopyBufferRegion(vram.Get(), 0, up.Get(), 0, size);
    Submit();
    WaitIdle();
    g_furIb = vram;
    return true;
}
bool HdUploadFur(HdModel& m) {
    constexpr uint64_t kBones = 256 * 48;
    const uint64_t blades = m.fur.blades.size() * sizeof(HdBlade), all = kBones + blades;
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, all, D3D12_RESOURCE_STATE_GENERIC_READ), vram = Buffer(D3D12_HEAP_TYPE_DEFAULT, all, D3D12_RESOURCE_STATE_COMMON);
    uint8_t* p = nullptr;
    if (!up || !vram || !FurIndices() || FAILED(up->Map(0, nullptr, (void**)&p))) { RLog("high detail: no memory for %s", m.name.c_str()); return false; }
    memset(p, 0, (size_t)kBones);
    memcpy(p, m.fur.bones.data(), m.fur.bones.size() * 4);
    memcpy(p + kBones, m.fur.blades.data(), (size_t)blades);
    up->Unmap(0, nullptr);
    Begin();
    g_cl->CopyBufferRegion(vram.Get(), 0, up.Get(), 0, all);
    Submit();
    WaitIdle();
    RLog("high detail: %s: %zu blades, %llu KB", m.name.c_str(), m.fur.blades.size(), (unsigned long long)(all >> 10));
    HdGpu g;
    g.fur = vram;
    m.fur.blades = {}; m.fur.bones = {};
    g.info = std::move(m);
    const std::string name = g.info.name;
    g_hd.emplace(name, std::move(g));
    return true;
}
ComPtr<ID3D12Resource> HdBuffer(const void* data, uint64_t size) {
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, size, D3D12_RESOURCE_STATE_GENERIC_READ), vram = Buffer(D3D12_HEAP_TYPE_DEFAULT, size, D3D12_RESOURCE_STATE_COMMON);
    uint8_t* p = nullptr;
    if (!up || !vram || FAILED(up->Map(0, nullptr, (void**)&p))) return nullptr;
    memcpy(p, data, (size_t)size);
    up->Unmap(0, nullptr);
    Begin();
    g_cl->CopyBufferRegion(vram.Get(), 0, up.Get(), 0, size);
    Submit();
    WaitIdle();
    return vram;
}
bool HdUploadHair(HdModel& m) {
    const bool maps = !m.hair.maps.empty();
    auto vram = maps ? HdBuffer(m.hair.maps.data(), m.hair.maps.size()) : FurIndices() ? HdBuffer(m.hair.strands.data(), m.hair.strands.size() * sizeof(HdStrand)) : nullptr;
    if (!vram) { RLog("high detail: no memory for %s", m.name.c_str()); return false; }
    if (maps) {
        g_hair.maps = vram; g_hair.faces.clear();
        for (uint32_t i = 0; i < m.hair.faces.size(); ++i) g_hair.faces[HdTexId(m.hair.faces[i].c_str())] = (int)i;
        for (auto& t : g_tex) t.second.face = FaceOf(t.second.nameId);
        RLog("high detail: hair for %zu faces", m.hair.faces.size());
        return true;
    }
    HdGpu g;
    g.fur = vram;
    g.strands = (uint32_t)m.hair.strands.size();
    RLog("high detail: %s: %u strands", m.name.c_str(), g.strands);
    m.hair.strands = {};
    g.info = std::move(m);
    const std::string name = g.info.name;
    g_hd.emplace(name, std::move(g));
    return true;
}
bool HdUpload(HdModel& m) {
    if (!m.fur.blades.empty()) return HdUploadFur(m);
    if (!m.hair.strands.empty() || !m.hair.maps.empty()) return HdUploadHair(m);
    HdGpu g;
    uint64_t all = 0;
    for (const HdLod& l : m.lods) all += l.v.size() * sizeof(MeshVertex) + l.i.size() * 4 + l.bind.size() * sizeof(HdBind);
    for (const HdLod& l : m.lods) for (const MeshVertex& v : l.v) g.reach = (std::max)(g.reach, hypotf(v.pos[0], v.pos[2]));
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, all, D3D12_RESOURCE_STATE_GENERIC_READ), vram = Buffer(D3D12_HEAP_TYPE_DEFAULT, all, D3D12_RESOURCE_STATE_COMMON);
    if (!all || !up || !vram) { RLog("high detail: no memory for %s", m.name.c_str()); return false; }
    uint8_t* p = nullptr;
    up->Map(0, nullptr, (void**)&p);
    uint64_t at = 0;
    for (HdLod& l : m.lods) {
        const uint64_t vb = l.v.size() * sizeof(MeshVertex), ib = l.i.size() * 4, bb = l.bind.size() * sizeof(HdBind);
        memcpy(p + at, l.v.data(), (size_t)vb);
        memcpy(p + at + vb, l.i.data(), (size_t)ib);
        Mesh k = {};
        k.kind = MESH_STATIC;
        k.buf = vram;
        k.vbv = {vram->GetGPUVirtualAddress() + at, (UINT)vb, sizeof(MeshVertex)};
        k.ibv = {vram->GetGPUVirtualAddress() + at + vb, (UINT)ib, DXGI_FORMAT_R32_UINT};
        if (bb) { memcpy(p + at + vb + ib, l.bind.data(), (size_t)bb); k.bind = {vram->GetGPUVirtualAddress() + at + vb + ib, (UINT)bb, sizeof(HdBind)}; }
        k.subs = l.subs;
        g.game.push_back(l.game);
        g.hinges.push_back(l.hinges);
        g.lods.push_back(std::move(k));
        g.until.push_back((std::max)(HdReach(l.until, l.i.size() / 3), g.until.empty() ? 0.0f : g.until.back()));
        g.whole.push_back(l.until);
        at += vb + ib + bb;
    }
    up->Unmap(0, nullptr);
    Begin();
    g_cl->CopyBufferRegion(vram.Get(), 0, up.Get(), 0, all);
    Submit();
    WaitIdle();
    RLog("high detail: %s: %zu distance versions, %llu KB", m.name.c_str(), g.lods.size(), (unsigned long long)(all >> 10));
    if (std::all_of(g.game.begin(), g.game.end(), [](const std::vector<uint32_t>& l) { return std::all_of(l.begin(), l.end(), [](uint32_t part) { return part != 0; }); })) g.bits = HdInside(m.inside);
    if (IsWindow(m.name)) for (HdLod& l : m.lods) g.corners.push_back(std::move(l.v));
    m.lods.clear();
    g.info = std::move(m);
    const std::string name = g.info.name;
    g_hd.emplace(name, std::move(g));
    return true;
}
void FirsReady() {                        // the worker is done: a second index buffer, room for the instances
    LevelFirs& f = g_firs;
    const TreeMatch m = f.job.get();
    std::vector<uint8_t> at(f.idx.size(), 0);   // by a triangle's first index: replaced
    size_t n = 0, exact = 0;
    for (size_t i = 0; i < m.gone.size(); ++i) if (m.gone[i]) { at[f.tris[i].first] = 1; ++n; }
    size_t kind[8][4] = {};              // by what they carry: found, by the size, triangles replaced, all
    for (const FoundTree& t : m.trees) { exact += t.exact; ++kind[f.models[t.model]->info.foliage & 7][t.exact ? 0 : 1]; }
    for (size_t i = 0; i < m.gone.size(); ++i) { ++kind[f.tris[i].part & 7][3]; kind[f.tris[i].part & 7][2] += m.gone[i]; }
    RLog("high detail: %zu of the level's trees found, %zu replaced by the size (%zu of %zu tree triangles)", exact, m.trees.size() - exact, n, f.tris.size());
    for (uint32_t k : {WORLD_NEEDLES, WORLD_CROWN, WORLD_CROWN_SUNNY}) if (kind[k][3])
        RLog("high detail:   %s: %zu found, %zu by the size, %zu of %zu triangles", k == WORLD_NEEDLES ? "firs" : k == WORLD_CROWN ? "dark crowns" : "light crowns", kind[k][0], kind[k][1], kind[k][2], kind[k][3]);
    std::vector<uint32_t> to = f.idx;
    f.kept.clear();
    for (const WorldGroup& g : CutGroups()) {
        uint32_t w = g.firstIndex;
        for (int pass = 0; pass < 2; ++pass) {
            for (uint32_t i = g.firstIndex; i + 3 <= g.firstIndex + g.indexCount; i += 3)
                if (at[i] == pass) { memcpy(&to[w], &f.idx[i], 12); w += 3; }
            if (!pass) f.kept.push_back(w - g.firstIndex);
        }
    }
    f.found = m.trees;
    f.idx.clear(); f.idx.shrink_to_fit(); f.tris.clear(); f.tris.shrink_to_fit();
    if (f.found.empty()) return;
    const uint64_t bytes = to.size() * 4;
    auto up = Buffer(D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_STATE_GENERIC_READ), ib = Buffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON);
    f.inst = Buffer(D3D12_HEAP_TYPE_UPLOAD, f.found.size() * 2 * sizeof(FirInstance) * kFrames, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* p = nullptr;
    if (!up || !ib || !f.inst || FAILED(up->Map(0, nullptr, &p)) || FAILED(f.inst->Map(0, nullptr, (void**)&f.cpu))) { RLog("high detail: no memory for the level's firs"); f.found.clear(); return; }
    memcpy(p, to.data(), (size_t)bytes);
    up->Unmap(0, nullptr);
    Begin();
    g_cl->CopyBufferRegion(ib.Get(), 0, up.Get(), 0, bytes);
    Submit();
    WaitIdle();
    f.ib = ib;
    f.ibv = {ib->GetGPUVirtualAddress(), (UINT)bytes, DXGI_FORMAT_R32_UINT};
}
void FirsFrame() {                        // once a frame while the switch is on
    LevelFirs& f = g_firs;
    if (f.job.valid()) { if (f.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) FirsReady(); return; }
    if (f.tris.empty()) return;
    if (!f.asked) { f.asked = true; HdWantAll(); }
    if ((g_hdNext.has && g_hdNext.m.trees) || HdTreesBusy()) return;
    std::vector<const HdModel*> models;
    for (auto& kv : g_hd) if (kv.second.info.trees) { f.models.push_back(&kv.second); models.push_back(&kv.second.info); }
    if (models.empty()) { f.tris.clear(); f.idx.clear(); return; }
    f.job = std::async(std::launch::async, [models] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const ULONGLONG t0 = GetTickCount64();
        TreeMatch m = MatchTrees(g_firs.tris, models, g_firs.stop);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);   // it goes back to a pool
        RLog("high detail: looked for firs among %zu triangles, %llu ms", g_firs.tris.size(), GetTickCount64() - t0);
        return m;
    });
}
void DrawFirs(ID3D12GraphicsCommandList* cl, const FramePacket& p, Constants c, const float* cam) {
    LevelFirs& f = g_firs;
    if (!f.ib || f.share <= 0) return;
    static std::map<const Mesh*, std::vector<FirInstance>> parts;
    for (auto& kv : parts) kv.second.clear();
    const float sx = sqrtf(p.proj[0] * p.proj[0] + 1), sy = sqrtf(p.proj[5] * p.proj[5] + 1);
    for (const FoundTree& t : f.found) {
        const HdGpu& h = *f.models[t.model];
        const float* w = t.world;
        const float up = sqrtf(w[4] * w[4] + w[5] * w[5] + w[6] * w[6]), size = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        const float mid = (t.minY + t.maxY) / 2, r = (std::max)((t.maxY - t.minY) / 2 * up, h.reach * size) * 1.25f + 100;   // the wind, looser branches
        const float at[3] = {w[12] + w[4] * mid, w[13] + w[5] * mid, w[14] + w[6] * mid};
        float v[3];
        for (int k = 0; k < 3; ++k) v[k] = at[0] * p.view[k] + at[1] * p.view[4 + k] + at[2] * p.view[8 + k] + p.view[12 + k];
        if (v[2] < -r || fabsf(v[0]) * p.proj[0] - v[2] > r * sx || fabsf(v[1]) * p.proj[5] - v[2] > r * sy) continue;
        const float d[3] = {w[12] - cam[0], w[13] - cam[1], w[14] - cam[2]};
        const HdPick k = HdPickLod(h.until, sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) / (size > 1e-3f ? size : 1));
        FirInstance i;
        memcpy(i.world, w, sizeof(i.world));
        i.tree = t.tree; i.color = t.color; i.unused = 0;
        if (f.share < 1) {
            i.bits = HdDither(f.share, false) | kHdDetailed;
            parts[&h.lods[k.other >= 0 && k.in < 0.5f ? k.other : k.lod]].push_back(i);
            continue;
        }
        i.bits = k.other < 0 ? kHdDetailed : HdDither(k.in, false) | kHdDetailed;
        parts[&h.lods[k.lod]].push_back(i);
        if (k.other >= 0) { i.bits = HdDither(k.in, true) | kHdDetailed; parts[&h.lods[k.other]].push_back(i); }
    }
    cl->SetPipelineState((g_gbuffer ? g_firPsoG : g_firPso).Get());
    const uint64_t slot = (uint64_t)g_fi * f.found.size() * 2;
    size_t at = 0;
    c.hasLightmap = 0;
    for (auto& kv : parts) {
        if (kv.second.empty()) continue;
        const Mesh& m = *kv.first;
        memcpy(f.cpu + (slot + at) * sizeof(FirInstance), kv.second.data(), kv.second.size() * sizeof(FirInstance));
        cl->SetGraphicsRootShaderResourceView(5, f.inst->GetGPUVirtualAddress() + (slot + at) * sizeof(FirInstance));
        cl->IASetVertexBuffers(0, 1, &m.vbv);
        cl->IASetIndexBuffer(&m.ibv);
        for (const MeshSub& sb : m.subs) {
            c.alphaTest = sb.alphaMode == WORLD_ALPHA_TEST || TexCutout(sb.texId) ? 1 : 0;
            cl->SetGraphicsRoot32BitConstants(0, kConstants, &c, 0);
            const UINT tex = SlotOf(sb.texId);
            if (sb.texId && !tex) { NoteMissing(sb.texId, "detailed fir"); continue; }
            cl->SetGraphicsRootDescriptorTable(1, SrvGpu(tex));
            cl->DrawIndexedInstanced(sb.indexCount, (UINT)kv.second.size(), sb.firstIndex, 0, 0);
        }
        at += kv.second.size();
    }
}
uint32_t DoorModels() { return g_doorModels; }
void WindowsBoth(uint8_t* bits) {
    memset(bits, 0, kG2MaxWindows / 8);
    for (const WindowPlace& f : g_windowPlaces) if (f.bare) bits[f.index / 8] |= 1u << (f.index % 8);
}
uint32_t OpeningsNow() { return g_cutNow ? (uint32_t)g_openings.size() : 0; }
bool HdNext();
void HdFrame(bool on) {
    const double dt = g_now - g_hdNext.clock;
    g_hdNext.clock = g_now;
    for (auto& kv : g_hd) {
        const float step = dt > 0 ? (float)dt / kHdFadeTime : 0;
        kv.second.share = on ? (std::min)(1.0f, kv.second.share + step) : (std::max)(0.0f, kv.second.share - step);
    }
    const float fs = dt > 0 ? (float)dt / kHdFadeTime : 0;
    g_firs.share = on && g_firs.ib ? (std::min)(1.0f, g_firs.share + fs) : (std::max)(0.0f, g_firs.share - fs);
    if (!on) return;
    FirsFrame();
    // the graphics card is idle after the first: a few more cost little
    for (const auto t0 = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(6) && HdNext();) {}
}
bool HdNext() {                           // one texture or model
    if (!g_hdNext.has) g_hdNext.has = HdTake(&g_hdNext.m, &g_hdNext.tex);
    if (!g_hdNext.has) return false;
    if (!g_hdNext.tex.empty()) {
        HdTexture t = std::move(g_hdNext.tex.back());
        g_hdNext.tex.pop_back();
        std::vector<ComPtr<ID3D12Resource>> keep;
        Begin();
        if (!AddTexture(t.r, t.bytes.data(), keep)) RLog("high detail: texture %s refused", t.r.name);
        Submit();
        WaitIdle();
        return true;
    }
    HdModel& m = g_hdNext.m;
    if (!std::all_of(m.tex.begin(), m.tex.end(), [](const std::string& t) { return HasTexture(HdTexId(t.c_str())); })) RLog("high detail: %s stays as the game has it: a texture is missing", m.name.c_str());
    else if (!g_hd.count(m.name)) HdUpload(m);
    g_hdNext.has = false;
    return true;
}

void ConsumeMeshes(uint8_t* region) {
    if (!Setup()) return;
    TexRingHeader* rh = (TexRingHeader*)region;
    const uint8_t* data = region + sizeof(TexRingHeader);
    const uint64_t cap = rh->cap;
    if (!cap) return;
    bool replaced = false;
    std::vector<ComPtr<ID3D12Resource>> old;   // replaced buffers live until the GPU is idle
    uint32_t added = 0;
    for (;;) {
        const uint64_t writePos = *(volatile uint64_t*)&rh->writePos;
        MemoryBarrier();
        const uint64_t readPos = rh->readPos;
        if (readPos >= writePos) break;
        const uint64_t off = readPos % cap;
        if (cap - off < sizeof(MeshRecord)) { rh->readPos = readPos + (cap - off); continue; }
        MeshRecord r;
        memcpy(&r, data + off, sizeof(r));
        if (r.meshId == 0) { rh->readPos = readPos + (cap - off); continue; }
        const uint64_t size = G2MeshRecordSize(r.bytes);
        const uint32_t stride = r.kind == MESH_SKINNED ? (uint32_t)sizeof(SkinVertex) : (uint32_t)sizeof(MeshVertex);
        const uint64_t vb = (uint64_t)r.vtxCount * stride, ib = (uint64_t)r.idxCount * 4;
        if (size > cap - off || r.kind > MESH_MORPH_BASE || vb + ib + (uint64_t)r.subCount * sizeof(MeshSub) != r.bytes) {
            RLog("mesh ring: bad record - ring reset");
            rh->readPos = writePos;
            break;
        }
        const uint8_t* pay = data + off + sizeof(r);
        Mesh m;
        m.worldSeq = r.worldSeq;
        m.kind = r.kind;
        m.buf = Buffer(D3D12_HEAP_TYPE_UPLOAD, vb + ib, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (m.buf) {
            uint8_t* p = nullptr;
            m.buf->Map(0, nullptr, (void**)&p);
            memcpy(p, pay, (size_t)(vb + ib));
            m.buf->Unmap(0, nullptr);
            const D3D12_GPU_VIRTUAL_ADDRESS va = m.buf->GetGPUVirtualAddress();
            m.vbv = {va, (UINT)vb, stride};
            m.ibv = {va + vb, (UINT)ib, DXGI_FORMAT_R32_UINT};
            m.subs.assign((const MeshSub*)(pay + vb + ib), (const MeshSub*)(pay + vb + ib) + r.subCount);
            m.vtxCount = r.vtxCount; m.idxCount = r.idxCount;
            if (r.kind != MESH_SKINNED) m.name.assign(r.name, strnlen(r.name, sizeof(r.name))); else m.name = HdFurName((const SkinVertex*)pay, r.vtxCount);
            if (r.kind == MESH_MORPH_BASE && (!m.name.compare(0, 9, "HUM_HEAD_") || !m.name.compare(0, 8, "ORC_HEAD"))) m.name = "HAIR_" + m.name;   // the pack has nothing else for them
            if (r.kind == MESH_STATIC && r.vtxCount) {
                const MeshVertex* mv = (const MeshVertex*)pay;
                if (m.name.empty()) m.name = HdPartName(mv, r.vtxCount);
                if (HasBroth(m.name, m.subs.size())) { MeshSub& b = m.subs.back(); b.alphaMode = WORLD_BLEND; b.opacity = m.subs.size() == 3 ? kBroth : kWater; b.shine = 0.45f; }
                m.minY = m.maxY = mv[0].pos[1];
                for (uint32_t k = 1; k < r.vtxCount; ++k) {
                    m.minY = mv[k].pos[1] < m.minY ? mv[k].pos[1] : m.minY;
                    m.maxY = mv[k].pos[1] > m.maxY ? mv[k].pos[1] : m.maxY;
                }
            }
            {
                if (r.kind == MESH_SKINNED) {                 // a head's bone lies at the neck, its x goes up; collars reach 6.5 cm, helmets at least 25
                    uint32_t high[256] = {};
                    for (uint32_t k = 0; k < r.vtxCount; ++k) {
                        const SkinVertex& v = ((const SkinVertex*)pay)[k];
                        int b = 0;
                        for (int x = 1; x < 4; ++x) if (v.weight[x] > v.weight[b]) b = x;
                        if (v.local[b][0] > 12 && ++high[v.node[b]] == 10) m.covers[v.node[b] >> 5] |= 1u << (v.node[b] & 31);
                    }
                }
                RoundJob j = {r.meshId, ++g_roundJobs, r.kind};
                j.v.assign(pay, pay + vb);
                j.ix.assign((const uint32_t*)(pay + vb), (const uint32_t*)(pay + vb) + r.idxCount);
                j.subs.assign(m.subs.begin(), m.subs.end());
                m.roundJob = j.job;
                for (uint32_t k = 0; k < r.vtxCount && r.kind != MESH_SKINNED; ++k) {
                    const float* q = ((const MeshVertex*)pay)[k].pos;
                    m.roundSize = (std::max)(m.roundSize, sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]));
                }
                if (r.kind != MESH_STATIC) m.roundSize = 100;
                g_roundWaiting.push_back(std::move(j));
                g_roundNext = g_frameNo;
            }
            auto it = g_meshes.find(r.meshId);
            if (it != g_meshes.end()) { if (it->second.round) old.push_back(it->second.round); RtForgetMesh(r.meshId, it->second.buf.Get()); old.push_back(it->second.buf); replaced = true; }
            g_meshes[r.meshId] = std::move(m);
            ++added;
        } else RLog("mesh %08X: buffer creation failed", r.meshId);
        MemoryBarrier();
        rh->readPos = readPos + size;
    }
    if (replaced) WaitIdle();
    if (added) RLog("meshes: %u added, %zu total", added, g_meshes.size());
}

bool HasMesh(uint32_t id) { return g_meshes.count(id) != 0; }
}  // namespace g2r
