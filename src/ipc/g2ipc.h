// Shared memory layout between ddraw.dll (x86) and g2render.exe (x64). POD only, fixed-width types, identical
// layout in both builds. Section "Local\g2r_<pid>_map" (pid = Gothic2.exe), events "Local\g2r_<pid>_req" / "_ack".
// Layout: [0, 4 KB) ControlBlock; then kG2FramePackets packets of kG2PacketStride bytes; the static blob
// (world mesh, materials, textures) starts at kG2BlobOffset and is [World] BlobMB long.
#pragma once
#include <stdint.h>
#include <stddef.h>

#define G2IPC_MAGIC 0x49523247u   // bytes "G2RI"
#define G2IPC_VERSION 1u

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
    uint32_t pad;
    uint64_t fenceWait;           // g2render waits for this value before drawing
    uint64_t fenceSignal;         // and signals this when done
};

#pragma pack(pop)

static const size_t kG2ControlBytes = 4096;
static const uint32_t kG2FramePackets = 3;
static const size_t kG2PacketStride = 1024;
static const size_t kG2BlobOffset = 65536;

static_assert(sizeof(ControlBlock) <= kG2ControlBytes, "control block too big");
static_assert(sizeof(FramePacket) <= kG2PacketStride, "frame packet too big");
static_assert(kG2ControlBytes + kG2FramePackets * kG2PacketStride <= kG2BlobOffset, "layout overlaps");
static_assert(sizeof(ControlBlock) == 312, "layout differs between builds");
static_assert(sizeof(FramePacket) == 192, "layout differs between builds");

inline size_t G2PacketOffset(uint32_t frameSeq) { return kG2ControlBytes + (frameSeq % kG2FramePackets) * kG2PacketStride; }
