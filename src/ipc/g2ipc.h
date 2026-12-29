// Shared memory layout between ddraw.dll (x86) and g2render.exe (x64). POD only, fixed-width types, identical
// layout in both builds. Section "Local\g2r_<pid>_map" (pid = Gothic2.exe), events "Local\g2r_<pid>_req" / "_ack".
// Layout: [0, 4 KB) ControlBlock; then kG2FramePackets packets of kG2PacketStride bytes; the static blob
// (world mesh, materials, textures) starts at kG2BlobOffset and is [World] BlobMB long.
#pragma once
#include <stdint.h>
#include <stddef.h>

#define G2IPC_MAGIC 0x49523247u   // bytes "G2RI"
#define G2IPC_VERSION 37u   // 2: mesh ring (Phase 1C); 3: water region in the world blob (Phase 1F); 4: skinned meshes (1D);
                           // 5: per-model texture swaps (1D); 6: VobInstance.wind (1E); 7: inventory previews (1E);
                           // 8: extra morph meshes per model (1E); 9: swaying level-mesh trees (1E); 10: grass clutter (1E);
                           // 11: see-through objects: MeshSub.opacity, VobInstance.transparency (1E); 12: SkyState (1G); 14: effects (1H)

#pragma pack(push, 8)

constexpr uint32_t kG2MaxWindows = 1024;
struct ControlBlock {
    uint32_t magic;
    uint32_t version;
    uint32_t parentPid;
    uint32_t gen;                 // bumped when the shared targets are recreated (resize)
    uint32_t adapterLuidLo;
    int32_t adapterLuidHi;
    uint32_t rtW, rtH;
    uint32_t worldSeq;            // bumped when a new static blob is complete
    uint32_t frameSeq;            // last frame sent by ddraw.dll
    int32_t rendererState;        // 0 starting, 1 running, -1 refused/failed (see message)
    uint32_t rendererFrameDone;   // last frameSeq g2render finished
    uint32_t rendererWorldSeq;    // the world drawn in that frame (0: none - targets cleared only)
    uint64_t blobSize;            // bytes of the blob region
    char message[256];            // renderer's last error, NUL-terminated
    uint32_t upscalers;           // Phase 2: bit 0 DLSS, bit 1 FSR can be used, bits 2 and 3 their frame generation, bit 4 ray tracing, bit 5 these are known, bit 6 there is a high-detail pack
    char fsrName[36];             // with its version
    // Phase 2, frame generation: ddraw.dll's finished picture lies in the "final" target; g2render makes the one before it.
    // A request of its own beside the frame packets, by the same events.
    uint32_t betweenSeq, betweenDone;   // asked for, answered
    uint32_t betweenMode;               // 1 DLSS, 2 FSR
    uint32_t betweenMade;               // the answer: 1 = the "between" target holds a picture (once betweenSignal is reached)
    uint64_t betweenWait, betweenSignal;
    char frameGenNote[96];              // why DLSS frame generation is missing
    uint32_t doorModels;                // g2render has these of kG2DoorModels in detail, with doors to open (a bit each)
    uint32_t doorPad;
    uint8_t windowBoth[kG2MaxWindows / 8];   // of the level g2render has: the windows (by their place in the level's table) that got another one on the wall's other side
};

// Furniture with doors, as the pack names it
constexpr const char* kG2DoorModels[5] = {"NW_CITY_CUPBOARD_RICH_01", "NW_CITY_CUPBOARD_RICH_02", "NW_CITY_CUPBOARD_POOR_01", "NW_CITY_CUPBOARD_POOR_02", "PART_58D01868"};
// mode: 0 off, 1 DLSS, 2 FSR; quality: 0 native, 1 quality, 2 balanced, 3 performance, 4 ultra performance;
// preset: DLSS's model as NVIDIA numbers them, 0: its own choice
inline uint32_t G2Upscale(uint32_t mode, uint32_t quality, uint32_t preset) { return mode | quality << 8 | preset << 16; }

struct FogParams {
    uint32_t enabled;
    uint32_t color;               // ARGB
    float start, end;
};

struct SkyState {                 // Phase 1G: the outdoor sky, from the game's sky controller
    uint32_t on;                  // 0: no sky is drawn: pixels without geometry stay empty. Under water the directions still tell the light
    float time;                   // of day: 0 noon, 0.5 midnight
    float cloudTime;              // seconds, for the clouds' drift
    float rain;                   // 0..1
    float sunDir[3];              // world space, towards the sun; below the horizon at night
    float snow;                   // 1: what falls is snow, 0: rain
    float moonDir[3];
    float clouds;                 // 0 none, 1 the usual amount
};

enum RayQuality : uint32_t { RAYS_OFF = 0, RAYS_LOW = 1, RAYS_MEDIUM = 2, RAYS_HIGH = 3, RAYS_VERY_HIGH = 4, RAYS_ULTRA = 5 };
struct FramePacket {
    uint32_t frameSeq;
    uint32_t worldSeq;
    float view[16];               // row-major, D3D convention (row vector * matrix)
    float proj[16];
    float viewport[4];            // x, y, w, h in render-target pixels
    FogParams fog;
    float farPlane;
    uint32_t clearColor;          // ARGB the colour target is cleared to (alpha 0 = no world there)
    uint64_t fenceWait;           // g2render waits for this value before drawing
    uint64_t fenceSignal;         // and signals this when done
    // Static vertex light: lightStat intensity (0..255) -> the colour the engine draws it with this frame (D3DCOLOR),
    // [0] vertex-lit polygons, [1] lightmapped ones. Alpha 0 = unknown: use lightStat as it is.
    uint32_t lightLut[2][256];
    uint32_t texOp[2][2];         // D3DTOP of stage 0 / 1 for [0] vertex-lit / [1] lightmapped world draws; 0 = MODULATE
    uint32_t texSrc[2][2];        // what each stage samples: 1 material texture (coords 0), 2 lightmap (coords 1);
                                  // 0 = default (stage 0 material, stage 1 lightmap)
    uint32_t alphaRef;            // alpha-tested world texels below this (0..255) are cut; 0 = 128
    uint32_t instanceCount;       // vob instances in slot frameSeq % kG2FramePackets of the instance region (Phase 1C)
    uint32_t look;                // Phase 1F: bit 0 = filmic tonemap ([Look] Tonemap=filmic); 0 = clamp only
    float exposure;               // [Look] Exposure, multiplies the HDR scene before the tone curve (0 = 1.0)
    uint32_t modelCount;          // Phase 1D: model instances in slot frameSeq % kG2FramePackets of the model region
    uint32_t previewCount;        // Phase 1E: PreviewInstances in slot frameSeq % kG2FramePackets of the preview region
    float clutterDensity;         // Phase 1E: grass per square metre around the camera (0: none)
    float clutterRadius;          // cm
    uint32_t clutterMesh[4];      // its meshes (MESH_STATIC ids, 0 = unused)
    SkyState sky;
    uint32_t effectDraws, effectVerts;   // Phase 1H: in slot frameSeq % kG2FramePackets of the effect region
    float glow;                   // [Effects] Glow: strength of the light around bright effects (0: none)
    uint32_t lightCount;          // Phase 1H: WorldLights behind the effects in the same slot (G2SlotLights)
    uint32_t water;               // Phase 1F: 1 = g2render draws the level's water
    uint32_t darkRooms;           // 1 = lightmapped polygons fade to black: the camera is in a room (their fog is black then)
    // Phase 2: g2render draws at renderScale times the output size (1/3..1; 0 = 1) and scales the picture up
    float renderScale;
    uint32_t upscale;             // G2Upscale(): DLSS or FSR; its quality then sets the size, renderScale is not used
    uint32_t frameGen;            // 1: RenderBetween may follow, the motion is needed
    float treeWind;               // [Wind] Amplitude for the WorldTree table (0: still)
    uint32_t rays;                // Phase 3: RayQuality: ray-traced light instead of the baked one, where the card can (0: the present light)
    uint32_t highDetail;          // Phase 4B: 1: detailed models from the pack where there are some
    float air;                    // [Air] Mist: how thick haze and mist are, 1 the usual amount, 0 none; only with rays
    float floor;                  // [Floor] Plants: how much grows and lies on the forest floor, 1 the usual amount, 0 nothing
    uint32_t pureRays;            // [RayTracing] Full: 1: no light is added that no ray found
    float waterClear;             // [Water] Clarity: how far one sees in water, 1 the usual (0 = 1)
    uint8_t windowClosed[kG2MaxWindows];   // 0 open .. 255 closed, by the windows' places in the level's table
};

// ---- static blob. The first G2TexRingRegion(blobSize) bytes are the texture ring (TexRingHeader + data), the next
// G2MeshRingRegion(blobSize) the mesh ring (same header and record rules); the world region
// (G2WorldRegionOffset) follows: WorldHeader at its start, then vertices, indices, materials, groups (offsets from the region start).
// While a world is (re)written its header's worldSeq is 0; readers copy, then re-check worldSeq.
#define G2WORLD_MAGIC 0x42573247u   // bytes "G2WB"

struct WorldHeader {
    uint32_t magic;
    uint32_t worldSeq;            // 0 while being written
    uint32_t vtxCount, idxCount, matCount, groupCount;
    uint64_t vtxOffset, idxOffset, matOffset, groupOffset;
    float boundsMin[3], boundsMax[3];
    // Phase 1F: water (matGroup 5 materials), drawn by g2render's water pass, not the world pass
    uint32_t waterVtxCount, waterIdxCount, waterBodyCount;
    uint32_t treeCount;           // Phase 1E: entries of the WorldTree table (0: none; entry 0 is "does not move")
    uint64_t waterVtxOffset, waterIdxOffset, waterBodyOffset;
    uint64_t treeOffset;
};

struct WaterVertex {
    float pos[3];
    float uv[2];
    uint32_t color;               // static vertex light (lightStat, D3DCOLOR)
};
enum : uint32_t { WATER_SEA = 0, WATER_LAKE = 1, WATER_RIVER = 2, WATER_POND = 3,
                  WATER_FALL = 4, WATER_SPLASH = 5 };   // the sheets of a waterfall and the foam at its foot, not surfaces to look into
struct WaterBody {                // one connected surface of one material
    uint32_t texId, firstIndex, indexCount, kind;
    float flow[2];                // texture flow (uv per ms), 0 when none
    float waveSpeed, waveAmp, waveGrid;   // material wave fields (amp and grid in cm)
    float level;                  // mean surface height (cm)
    float boundsMin[3], boundsMax[3];
};

// A tree of the level mesh: it bends from minY (still) to maxY (most), see g2render/wind.h.
struct WorldTree { float minY, maxY, wind, phase; };
// The level's window models, stuck onto closed walls (docs/2026-12-24-windows-design.md): WorldWindowTable, then `count` WorldWindows,
// behind the WorldTree table at G2WindowsOffset. Always written: what an earlier level left there must not be read.
#define G2WINDOWS_MAGIC 0x4E495747u   // bytes "GWIN"
enum WorldWindowKind : uint32_t { WINDOW_STONE_OUT = 1, WINDOW_WOOD_OUT = 2, WINDOW_IN_1 = 3, WINDOW_IN_2 = 4,        // these two have curtains
                                  WINDOW_PAINTED_RICH = 5, WINDOW_PAINTED_SHUT = 6, WINDOW_ROOM = 16,
                                  WINDOW_INDOORS = 8 };   // only in g2render: a painted one that is in a room, and so has no shutters. The first six: `kind & 7`   // painted on a wall: one shutter, two; + 16: nothing behind, it brings a small room
constexpr uint32_t kG2PaintedMesh = 0x57494E01u;         // VobInstance::meshId of a painted window: this + 2 * its kind
constexpr float G2PaintedHalf(uint32_t kind, int axis) { return (kind & 15) == WINDOW_PAINTED_RICH ? (axis ? 49.0f : 27.0f) : 45.0f; }   // cm: half its pane in the model
struct WorldWindowTable { uint32_t magic, count, picture[2]; };   // picture: the wall's texture of WINDOW_PAINTED_RICH and _SHUT, 0: none
struct WorldWindow { uint32_t kind, id; float world[12]; uint32_t light, pad; };   // light: the wall's lightStat (painted ones)
                                     // id: zCVob*; world: its x, y, z directions and place, three numbers each. z points into the wall
constexpr uint64_t G2WindowsOffset(const WorldHeader& h) { return (h.treeOffset + (uint64_t)h.treeCount * sizeof(WorldTree) + 15) / 16 * 16; }

struct WorldVertex {
    float pos[3];                 // world space (engine units, cm)
    float nrm[3];
    float uv[2];
    float lmuv[2];                // lightmap uv (0 without lightmap)
    uint32_t color;               // static vertex light (zCVertFeature lightStat, D3DCOLOR); alpha 0: constant light, no day table
    uint32_t tree;                // index in the WorldTree table, 0 = does not move
};


enum WorldTreePart : uint32_t { WORLD_NO_TREE = 0, WORLD_NEEDLES = 1, WORLD_BARK = 2, WORLD_LEAVES = 3,
                                WORLD_CROWN = 4, WORLD_CROWN_SUNNY = 5 };   // 4E: of the big broad-leaved trees, dark and light

enum WorldAlphaMode : uint32_t { WORLD_OPAQUE = 0, WORLD_ALPHA_TEST = 1, WORLD_BLEND = 2 };

struct WorldMaterial {
    uint32_t texId;               // zCTexture*, 0 = untextured
    uint32_t alphaMode;           // WorldAlphaMode
    uint32_t flags;               // zCMaterial flags as stored
    uint32_t color;               // zCMaterial colour (D3DCOLOR)
    uint32_t clutter;             // Phase 1E: 1 = ground that grass grows on; 2 = dark forest soil (floor.h)
    uint32_t treePart;            // Phase 4B: WorldTreePart
    uint32_t land;                // 1: natural ground or rock, which g2render may round (land.h); 2: other nature (moss, crystal, roots); 0: built by people
    uint32_t rock;                // 1: rock, which gets ledges and grain (rock.hlsli)
    uint32_t fall;                // 1: a waterfall's solid sheet: also a WaterBody, drawn with the level only where g2render draws no water
};

struct WorldGroup {               // one draw: indices [firstIndex, firstIndex + indexCount) of one material + lightmap
    uint32_t matIndex;
    uint32_t lmTexId;
    uint32_t firstIndex, indexCount;
};

// ---- texture ring: positions are monotonic byte counts (offset = pos % cap); a record never wraps: when fewer
// than sizeof(TexRecord) bytes remain before the end the reader skips them, and a record with id 0 means
// "skip to the ring start".
struct TexRingHeader {
    uint64_t writePos;            // written by ddraw.dll after the record is complete
    uint64_t readPos;             // written by g2render
    uint64_t cap;                 // bytes of ring data after this header (multiple of 16)
    uint64_t pad;
};

enum G2TexFmt : uint32_t { G2TEX_BGRA8 = 0, G2TEX_BC1 = 1, G2TEX_BC2 = 2, G2TEX_BC3 = 3,
                           G2TEX_BC5 = 4, G2TEX_BC7 = 5 };   // these two only in the high-detail pack

struct TexRecord {
    uint32_t id;                  // zCTexture*
    uint32_t w, h, levels;
    uint32_t fmt;                 // G2TexFmt; levels packed tightly, largest first (BC: 4x4 blocks)
    uint32_t bytes;               // payload size
    uint32_t pad[2];
    char name[64];                // the texture's, as MeshRecord::name
};

// ---- mesh ring (static-mesh vob visuals, Phase 1C). Same rules as the texture ring; a record with meshId 0 means
// "skip to the ring start". Payload: MeshVertex[vtxCount], uint32_t indices[idxCount], MeshSub[subCount].
struct MeshRecord {
    uint32_t meshId;              // zCProgMeshProto*
    uint32_t worldSeq;            // the world this mesh was sent for (dropped by g2render when another world loads)
    uint32_t vtxCount, idxCount, subCount;
    uint32_t bytes;               // payload size
    uint32_t kind;                // MeshKind
    uint32_t pad;
    char name[64];                // the visual's, upper case without extension; empty: unknown (Phase 4B)
};
// MESH_STATIC: MeshVertex[]; MESH_SKINNED: SkinVertex[] (zCMeshSoftSkin); MESH_MORPH_BASE: MeshVertex[] whose positions
// are replaced per frame (zCMorphMesh head). Then indices and MeshSub[] as for static meshes.
enum MeshKind : uint32_t { MESH_STATIC = 0, MESH_SKINNED = 1, MESH_MORPH_BASE = 2 };

// One vertex of a soft-skinned mesh: up to 4 bone weights, largest first, summing to 1 (unused: weight 0).
// Position = sum weight[k] * Node[node[k]] * local[k]; normal = normalize(sum weight[k] * rot(Node[node[k]]) * localNrm[k]).
// node[k] indexes the zCModel node list.
struct SkinVertex {
    float local[4][3];            // the vertex in each bone's space (the engine's weight stream)
    float localNrm[4][3];         // the bind normal in each bone's space (zero when that bone's bind pose is unknown)
    float weight[4];
    uint8_t node[4];
    float uv[2];
};

struct MeshVertex {
    float pos[3];                 // object space
    float nrm[3];
    float uv[2];
};

struct MeshSub {                  // one draw of the mesh: indices [firstIndex, firstIndex + indexCount) of one material
    uint32_t texId;               // zCTexture*, 0 = untextured
    uint32_t alphaMode;           // WorldAlphaMode (WORLD_BLEND only in MESH_STATIC meshes)
    uint32_t firstIndex, indexCount;
    float opacity;                // WORLD_BLEND: the material's alpha, times the texture's
    float shine;                  // reflection strength of the material (0 = none)
};

// ---- vob instances (Phase 1C): the static-mesh vobs the engine drew in the previous frame, world space. Lighting is
// D3D7 fixed function as the engine set it: ambient + lights, material diffuse = ambient = 1.
enum VobLightType : uint32_t { VOBLIGHT_POINT = 1, VOBLIGHT_SPOT = 2, VOBLIGHT_DIRECTIONAL = 3 };
struct VobLight {
    uint32_t type;                // VobLightType
    float color[3];               // diffuse
    float pos[3];                 // world space (point, spot)
    float dir[3];                 // world space (directional, spot)
    float range;
    float att[3];                 // 1 / (att0 + att1 d + att2 d^2)
};
static const uint32_t kG2MaxVobLights = 8;
enum VobFlags : uint32_t { VOB_RAYS_ONLY = 1,      // out of view: casts shadows, is not drawn (Phase 3)
                           VOB_FAR = 2 };     // its transparency is how much of it has dissolved at the end of the distance it is seen from: solid otherwise
// Bits 8-15 of the flags: how far a window's shutters or curtains are closed
constexpr uint32_t G2Door(int door, float open) { return (uint32_t)(open * 255 + 0.5f) << (8 * door); }
constexpr uint32_t G2VobPose(float closed) { return (uint32_t)(closed * 255 + 0.5f) << 8; }
constexpr float G2VobClosed(uint32_t flags) { return (flags >> 8 & 255) / 255.0f; }
struct VobInstance {
    uint32_t meshId;
    uint32_t ambient;             // D3DCOLOR (the AMBIENT render state of the vob's draws)
    uint32_t numLights;
    float wind;                   // the vob's wind strength (zCVob windAniModeStrength); 0 = no sway (Phase 1E)
    float world[16];              // object -> world, row-major, row vector * matrix
    VobLight lights[kG2MaxVobLights];
    float transparency;           // 0 = solid; the engine fades distant objects towards 1 (Phase 1E)
    uint32_t key;                 // Phase 2: which object of the game this is, to find where it was a frame ago (0: it never moves)
    uint32_t flags;               // VobFlags
    uint32_t doors;               // of a cupboard: how far each of its up to four is open, 8 bits each
};

// ---- model instances (Phase 1D): the zCModels (characters, animals, doors, chests) of the frame. Per packet slot:
// ModelInstance[kG2MaxModels], then node matrices float[12][kG2MaxNodes], then morph positions float[3][kG2MaxMorphVerts].
// Node matrix = model space of a node: 3 rows of an engine (column-vector) 3x4, p' = M * (p, 1).
// Vertex in world = (node * p) as a row vector * world.
static const uint32_t kG2MaxModels = 256, kG2MaxNodes = 16384, kG2MaxMorphVerts = 65536, kG2MaxModelRigid = 24, kG2MaxModelTexRemap = 8,
                      kG2MaxModelExtraMorphs = 3;
enum ModelFlags : uint32_t { MODEL_DRAWN = 1 };   // not set: kept known off screen (later shadows), not drawn
struct ModelInstance {
    uint32_t skin[16];            // MESH_SKINNED mesh ids
    uint32_t skinCount, morph, morphNode, rigidCount;
    uint32_t rigid[kG2MaxModelRigid][2];   // {MESH_STATIC mesh id, node}
    uint32_t firstNode, nodeCount, firstMorphVert, morphVertCount;
    uint32_t ambient, numLights, flags, modelId;
    float world[16];              // model space -> world, row-major, row vector * matrix (VobInstance convention)
    float fatness, scale;
    float gone;                   // 0..1: one the game does not draw, at the end of its reach: so much of it has dissolved
    uint32_t doors;               // as VobInstance's
    VobLight lights[kG2MaxVobLights];
    uint32_t texRemap[kG2MaxModelTexRemap][2];   // {prototype texture, the texture this model shows instead} (body variants)
    uint32_t texRemapCount, pad2[3];
    uint32_t extraMorph[kG2MaxModelExtraMorphs][4];   // Phase 1E: other zCMorphMeshes (a skull on a staff): {mesh, node,
    uint32_t extraMorphCount, pad3[3];                  //   first morph position, positions (0: the mesh's own)}
};

// ---- inventory previews (Phase 1E): items of the inventory, chest and trade screens, each rendered by g2render into
// its own cell of the shared atlas Local\g2r_<pid>_g<gen>_preview (kG2PreviewAtlas square, R8G8B8A8, premultiplied,
// alpha 0 outside the item). Cell c covers ((c % kG2PreviewPerRow) * kG2PreviewCell, (c / kG2PreviewPerRow) * kG2PreviewCell).
static const uint32_t kG2MaxPreviews = 100, kG2PreviewCell = 384, kG2PreviewPerRow = 10, kG2PreviewAtlas = 4096;
struct PreviewInstance {
    uint32_t meshId, cell, ambient, numLights;
    uint32_t size[2], pad[2];     // of its picture, in the cell's top-left corner; 0: the whole cell
    float objToView[16];          // object -> item camera space, row-major, row vector * matrix
    float proj[16];               // item camera space -> the cell's clip space (already remapped to the cell)
    VobLight lights[kG2MaxVobLights];   // item camera space
};

// ---- effects (Phase 1H): the frame before's particles, decals, trails and see-through level polygons as world-space
// triangle lists, in drawing order. Per packet slot: EffectDraw[kG2MaxEffectDraws], then EffectVertex[kG2MaxEffectVerts].
static const uint32_t kG2MaxEffectDraws = 1024, kG2MaxEffectVerts = 49152;
enum EffectFlags : uint32_t { EFFECT_TEX_COLOR = 1, EFFECT_TEX_ALPHA = 2, EFFECT_FOG = 4,
                              EFFECT_PUFF = 128,    // no picture: a soft puff of steam; uv -1..1, u + 8 k for the k-th kind
                              EFFECT_STRIP = 32,    // adds light on a surface that leans: the trail of a weapon, lightning. (16: g2render's own)
                              EFFECT_LEVEL = 8 };   // a polygon of the level, often laid exactly on a solid one: wins that tie
struct EffectVertex {
    float pos[3];                 // world space
    uint32_t color;               // D3DCOLOR, already times the texture factor where the engine uses it
    float uv[2];
    float soft;                   // cm over which it fades into geometry behind it; 0 = not at all (marks on surfaces)
};
struct EffectDraw {
    uint32_t texId, first, count; // vertices [first, first + count)
    uint32_t srcBlend, dstBlend;  // D3DBLEND_* (same numbers as D3D12_BLEND)
    uint32_t flags;               // EffectFlags
    uint32_t pad[2];
};
// A light that is not part of the static light: colour (already faded with distance) * falloff towards the range
struct WorldLight { float pos[3]; float range; float color[3]; uint32_t id; };   // id: the same light has the same one every frame
static const uint32_t kG2MaxWorldLights = 512;

#pragma pack(pop)

static_assert(sizeof(WorldLight) == 32, "layout differs between builds");
static_assert(sizeof(EffectVertex) == 28 && sizeof(EffectDraw) == 32, "layout differs between builds");
static_assert(sizeof(PreviewInstance) == 32 + 64 + 64 + 8 * 56, "layout differs between builds");
inline void G2PreviewCellRect(uint32_t cell, uint32_t out[4]) {
    out[0] = (cell % kG2PreviewPerRow) * kG2PreviewCell;
    out[1] = (cell / kG2PreviewPerRow) * kG2PreviewCell;
    out[2] = out[3] = kG2PreviewCell;
}
static_assert(sizeof(ModelInstance) == 912 + 64, "layout differs between builds");
inline uint64_t G2ModelSlotBytes() {
    return (uint64_t)kG2MaxModels * sizeof(ModelInstance) + (uint64_t)kG2MaxNodes * 48 + (uint64_t)kG2MaxMorphVerts * 12;
}
static_assert(sizeof(VobLight) == 56, "layout differs between builds");
static_assert(sizeof(VobInstance) == 16 + 64 + 8 * 56 + 16, "layout differs between builds");
static_assert(sizeof(MeshRecord) == 96, "layout differs between builds");
static_assert(sizeof(MeshVertex) == 32, "layout differs between builds");
static_assert(sizeof(SkinVertex) == 124, "layout differs between builds");
static_assert(sizeof(MeshSub) == 24, "layout differs between builds");

static_assert(sizeof(WorldVertex) == 48, "layout differs between builds");
static_assert(sizeof(WorldHeader) == 128, "layout differs between builds");
static_assert(sizeof(WaterVertex) == 24, "layout differs between builds");
static_assert(sizeof(WaterBody) == 64, "layout differs between builds");
static_assert(sizeof(TexRecord) == 96, "layout differs between builds");

inline uint64_t G2TexRecordSize(uint32_t payload) { return (sizeof(TexRecord) + (uint64_t)payload + 15) & ~15ull; }
inline uint64_t G2TexRingRegion(uint64_t blobSize) { return (blobSize / 4) & ~0xFFFFull; }
inline uint64_t G2MeshRingRegion(uint64_t blobSize) { return (blobSize / 16) & ~0xFFFFull; }
inline uint64_t G2MeshRingOffset(uint64_t blobSize) { return G2TexRingRegion(blobSize); }
static const uint32_t kG2MaxInstances = 8192;   // per frame; more falls back to the stream for vobs
inline uint64_t G2InstanceSlotBytes() { return (uint64_t)kG2MaxInstances * sizeof(VobInstance); }
inline uint64_t G2InstanceOffset(uint64_t blobSize) { return G2TexRingRegion(blobSize) + G2MeshRingRegion(blobSize); }
inline uint64_t G2InstanceRegion() { return (3 * G2InstanceSlotBytes() + 0xFFFF) & ~0xFFFFull; }
inline uint64_t G2InstanceSlotOffset(uint64_t blobSize, uint32_t frameSeq) {
    return G2InstanceOffset(blobSize) + (frameSeq % 3) * G2InstanceSlotBytes();
}
inline uint64_t G2ModelOffset(uint64_t blobSize) { return G2InstanceOffset(blobSize) + G2InstanceRegion(); }
inline uint64_t G2ModelRegion() { return (3 * G2ModelSlotBytes() + 0xFFFF) & ~0xFFFFull; }
inline uint64_t G2ModelSlotOffset(uint64_t blobSize, uint32_t frameSeq) {
    return G2ModelOffset(blobSize) + (frameSeq % 3) * G2ModelSlotBytes();
}
inline uint64_t G2PreviewSlotBytes() { return (uint64_t)kG2MaxPreviews * sizeof(PreviewInstance); }
inline uint64_t G2PreviewOffset(uint64_t blobSize) { return G2ModelOffset(blobSize) + G2ModelRegion(); }
inline uint64_t G2PreviewRegion() { return (3 * G2PreviewSlotBytes() + 0xFFFF) & ~0xFFFFull; }
inline uint64_t G2PreviewSlotOffset(uint64_t blobSize, uint32_t frameSeq) {
    return G2PreviewOffset(blobSize) + (frameSeq % 3) * G2PreviewSlotBytes();
}
inline uint64_t G2EffectSlotBytes() {
    return (uint64_t)kG2MaxEffectDraws * sizeof(EffectDraw) + (uint64_t)kG2MaxEffectVerts * sizeof(EffectVertex) +
           (uint64_t)kG2MaxWorldLights * sizeof(WorldLight);
}
inline uint8_t* G2SlotLights(uint8_t* effectSlot) { return effectSlot + G2EffectSlotBytes() - (uint64_t)kG2MaxWorldLights * sizeof(WorldLight); }
inline uint64_t G2EffectOffset(uint64_t blobSize) { return G2PreviewOffset(blobSize) + G2PreviewRegion(); }
inline uint64_t G2EffectRegion() { return (3 * G2EffectSlotBytes() + 0xFFFF) & ~0xFFFFull; }
inline uint64_t G2EffectSlotOffset(uint64_t blobSize, uint32_t frameSeq) {
    return G2EffectOffset(blobSize) + (frameSeq % 3) * G2EffectSlotBytes();
}
static const uint32_t kG2MinBlobMB = 128;   // [World] BlobMB below this is raised to it
inline uint64_t G2WorldRegionOffset(uint64_t blobSize) { return G2EffectOffset(blobSize) + G2EffectRegion(); }
inline uint64_t G2MeshRecordSize(uint32_t payload) { return (sizeof(MeshRecord) + (uint64_t)payload + 15) & ~15ull; }
inline void G2TexRingInit(uint8_t* region, uint64_t regionBytes) {
    TexRingHeader* h = (TexRingHeader*)region;
    h->writePos = h->readPos = h->pad = 0;
    h->cap = (regionBytes - sizeof(TexRingHeader)) & ~15ull;
}

static const size_t kG2ControlBytes = 4096;
static const uint32_t kG2FramePackets = 3;
static_assert(kG2FramePackets == 3, "the instance region has one slot per packet (G2InstanceRegion)");
static const size_t kG2PacketStride = 4096;
static const size_t kG2BlobOffset = 65536;

static_assert(sizeof(ControlBlock) <= kG2ControlBytes, "control block too big");
static_assert(sizeof(FramePacket) <= kG2PacketStride, "frame packet too big");
static_assert(kG2ControlBytes + kG2FramePackets * kG2PacketStride <= kG2BlobOffset, "layout overlaps");
static_assert(sizeof(ControlBlock) == 320 + 40 + 128 + 8 + kG2MaxWindows / 8, "layout differs between builds");
static_assert(sizeof(FramePacket) == 200 + 2048 + 16 + 16 + 16 + 16 + 16 + 48 + 16 + 8 + 8 + 8 + 8 + 8 + kG2MaxWindows, "layout differs between builds");

inline size_t G2PacketOffset(uint32_t frameSeq) { return kG2ControlBytes + (frameSeq % kG2FramePackets) * kG2PacketStride; }
