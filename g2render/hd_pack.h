// Phase 4B: the high-detail pack beside g2render.exe (gothic_d3d12_hd): meshes\\<NAME>.g2hd and textures\\<NAME>.g2t, made by
// tools\\hd\\build.bat. Read on a worker thread, by the names ddraw.dll sends. A file that is missing or broken changes nothing.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
struct HdLod { float until; std::vector<MeshVertex> v; std::vector<uint32_t> i; std::vector<MeshSub> subs; std::vector<uint32_t> game; };   // until: cm; game, per sub: 0, or 1 + the part of the game's model whose material it has
struct HdModel {
    std::string name;
    uint32_t origVtx = 0, origIdx = 0;   // the mesh it was made from: another one is not replaced
    uint32_t trees = 1;                  // a grove has more; 0: never looked for in the level mesh
    uint32_t foliage = WORLD_NEEDLES;    // WorldTreePart: what it carries
    uint32_t foliageTris = 0;            // so many of `orig`, the first, are that; the rest is wood
    std::vector<float> orig;             // that mesh's triangles: 3 x (x y z u v) each
    std::vector<HdLod> lods;             // the most detailed first
    std::vector<std::string> tex;
    float inside = 0;                    // cm: how far its surface lies inside the game's simple shape, which the rays meet. At most 12
};
struct HdTexture { TexRecord r; std::vector<uint8_t> bytes; };   // as in the texture ring; r.id: HdTexId

// File: magic, version, payload size, payload, CRC32 of the payload.
constexpr uint32_t kHdMeshMagic = 0x44483247u, kHdTexMagic = 0x54483247u, kHdMeshVersion = 2, kHdTexVersion = 1, kHdGamePart = 0x10000;   // a sub's texture from there on: the game's part
// "G2HD", "G2HT"
bool HdRead(const wchar_t* path, HdModel* out, std::string* why);
bool HdReadTexture(const wchar_t* path, HdTexture* out, std::string* why);
uint32_t HdTexId(const char* name);      // ends in binary 10: neither a zCTexture (aligned) nor an effect's surface (odd)

void HdOpen(const wchar_t* folder);      // lists its files; no thread without any
bool HdHas(const char* name);            // a mesh file of this name is there and has not failed
int HdFiles();
void HdWant(const char* name);           // starts loading it, once, before all that wait
void HdWantAll();                        // the rest, those for the level's trees first
bool HdTake(HdModel* out, std::vector<HdTexture>* tex);   // a finished one with the textures not handed out before
bool HdTreesBusy();                      // a model for the level's trees is not handed out yet
void HdClose();                          // stops the thread
}  // namespace g2r
