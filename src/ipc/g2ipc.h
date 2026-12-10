// Shared memory layout between ddraw.dll (x86) and g2render.exe (x64). POD only, fixed-width types, identical
// layout in both builds. Section "Local\g2r_<pid>_map" (pid = Gothic2.exe), events "Local\g2r_<pid>_req" / "_ack".
// Layout: [0, 4 KB) ControlBlock; then kG2FramePackets packets of kG2PacketStride bytes; the static blob
// (world mesh, materials, textures) starts at kG2BlobOffset and is [World] BlobMB long.
#pragma once
#include <stdint.h>
#include <stddef.h>

#define G2IPC_MAGIC 0x49523247u   // bytes "G2RI"
#define G2IPC_VERSION 2u   // 2: mesh ring (Phase 1C)

#pragma pack(push, 8)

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
};

struct FogParams {
    uint32_t enabled;
    uint32_t color;               // ARGB
    float start, end;
};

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
    uint32_t pad[3];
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
};

struct WorldVertex {
    float pos[3];                 // world space (engine units, cm)
    float nrm[3];
    float uv[2];
    float lmuv[2];                // lightmap uv (0 without lightmap)
    uint32_t color;               // static vertex light (zCVertFeature lightStat, D3DCOLOR)
    uint32_t lmIndex;             // lightmap texture id (zCTexture*), 0 = none
};

enum WorldAlphaMode : uint32_t { WORLD_OPAQUE = 0, WORLD_ALPHA_TEST = 1, WORLD_BLEND = 2 };

struct WorldMaterial {
    uint32_t texId;               // zCTexture*, 0 = untextured
    uint32_t alphaMode;           // WorldAlphaMode
    uint32_t flags;               // zCMaterial flags as stored
    uint32_t color;               // zCMaterial colour (D3DCOLOR)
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

enum G2TexFmt : uint32_t { G2TEX_BGRA8 = 0, G2TEX_BC1 = 1, G2TEX_BC2 = 2, G2TEX_BC3 = 3 };

struct TexRecord {
    uint32_t id;                  // zCTexture*
    uint32_t w, h, levels;
    uint32_t fmt;                 // G2TexFmt; levels packed tightly, largest first (BC: 4x4 blocks)
    uint32_t bytes;               // payload size
    uint32_t pad[2];
};

// ---- mesh ring (static-mesh vob visuals, Phase 1C). Same rules as the texture ring; a record with meshId 0 means
// "skip to the ring start". Payload: MeshVertex[vtxCount], uint32_t indices[idxCount], MeshSub[subCount].
struct MeshRecord {
    uint32_t meshId;              // zCProgMeshProto*
    uint32_t worldSeq;            // the world this mesh was sent for (dropped by g2render when another world loads)
    uint32_t vtxCount, idxCount, subCount;
    uint32_t bytes;               // payload size
    uint32_t pad[2];
};

struct MeshVertex {
    float pos[3];                 // object space
    float nrm[3];
    float uv[2];
};

struct MeshSub {                  // one draw of the mesh: indices [firstIndex, firstIndex + indexCount) of one material
    uint32_t texId;               // zCTexture*, 0 = untextured
    uint32_t alphaMode;           // WorldAlphaMode (never WORLD_BLEND: blended submeshes stay on the stream)
    uint32_t firstIndex, indexCount;
};

#pragma pack(pop)

static_assert(sizeof(MeshRecord) == 32, "layout differs between builds");
static_assert(sizeof(MeshVertex) == 32, "layout differs between builds");
static_assert(sizeof(MeshSub) == 16, "layout differs between builds");

static_assert(sizeof(WorldVertex) == 48, "layout differs between builds");
static_assert(sizeof(WorldHeader) == 80, "layout differs between builds");
static_assert(sizeof(TexRecord) == 32, "layout differs between builds");

inline uint64_t G2TexRecordSize(uint32_t payload) { return (sizeof(TexRecord) + (uint64_t)payload + 15) & ~15ull; }
inline uint64_t G2TexRingRegion(uint64_t blobSize) { return (blobSize / 4) & ~0xFFFFull; }
inline uint64_t G2MeshRingRegion(uint64_t blobSize) { return (blobSize / 16) & ~0xFFFFull; }
inline uint64_t G2MeshRingOffset(uint64_t blobSize) { return G2TexRingRegion(blobSize); }
inline uint64_t G2WorldRegionOffset(uint64_t blobSize) { return G2TexRingRegion(blobSize) + G2MeshRingRegion(blobSize); }
inline uint64_t G2MeshRecordSize(uint32_t payload) { return (sizeof(MeshRecord) + (uint64_t)payload + 15) & ~15ull; }
inline void G2TexRingInit(uint8_t* region, uint64_t regionBytes) {
    TexRingHeader* h = (TexRingHeader*)region;
    h->writePos = h->readPos = h->pad = 0;
    h->cap = (regionBytes - sizeof(TexRingHeader)) & ~15ull;
}

static const size_t kG2ControlBytes = 4096;
static const uint32_t kG2FramePackets = 3;
static const size_t kG2PacketStride = 4096;
static const size_t kG2BlobOffset = 65536;

static_assert(sizeof(ControlBlock) <= kG2ControlBytes, "control block too big");
static_assert(sizeof(FramePacket) <= kG2PacketStride, "frame packet too big");
static_assert(kG2ControlBytes + kG2FramePackets * kG2PacketStride <= kG2BlobOffset, "layout overlaps");
static_assert(sizeof(ControlBlock) == 320, "layout differs between builds");
static_assert(sizeof(FramePacket) == 192 + 2048 + 16 + 16 + 16, "layout differs between builds");

inline size_t G2PacketOffset(uint32_t frameSeq) { return kG2ControlBytes + (frameSeq % kG2FramePackets) * kG2PacketStride; }
