// Phase 4B: the high-detail pack beside g2render.exe (gothic_d3d12_hd): meshes\\<NAME>.g2hd and textures\\<NAME>.g2t, made by
// tools\\hd\\build.bat. Read on a worker thread, by the names ddraw.dll sends. A file that is missing or broken changes nothing.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "ipc/g2ipc.h"

namespace g2r {
// Of a model that changes its shape (a bow): each corner is at `rest` + its shares of the places of up to eight points of the game's
// model, which come every frame. The shares are 1 together. The more the corner lies on what they span, the less `rest` is left.
struct HdBind { uint16_t at[8]; int16_t w[8]; float rest[3]; uint32_t unused; };   // w: 8192 = 1
// A door of furniture: these parts of the version turn about an upright axis. x, z: where it stands; turn: from shut to open.
struct HdHinge { float x, z, turn; uint32_t firstSub, subs; };
struct HdLod { float until; std::vector<MeshVertex> v; std::vector<uint32_t> i; std::vector<MeshSub> subs; std::vector<uint32_t> game; std::vector<HdBind> bind; std::vector<HdHinge> hinges; };   // until: cm; game, per sub: 0, or 1 + the part of the game's model whose material it has
// Fur (docs/2026-12-24-fur-design.md): blades on the game's own body, at rest; models.hlsl's VSFur reads them as they are here.
struct HdBlade { float pos[3]; int16_t nrm[3], dir[3]; uint16_t w[3], rank; uint8_t bone[4]; uint16_t uv[2], size[2], run[2]; };   // w: 65535 = 1, bone[3] has the rest; uv, size (cm long, wide), run (uv from root to tip): half floats
static_assert(sizeof(HdBlade) == 48, "as in models.hlsl");
struct HdFur {
    struct Sub { uint32_t part, first, count; };   // part: of the game's model, whose picture it has. Their blades by rank, 0 .. 65535
    std::vector<float> bones;                      // 3 x 4 each, by node: from the body at rest into that bone's space
    std::vector<Sub> subs;
    std::vector<HdBlade> blades;
};
// Hair (docs/2026-12-24-hair-design.md): strands on a head of the game, which follow its corners; how long each is and which way it
// lies says the map of the face picture that this head has. models.hlsl's VSHair reads both as they are here.
struct HdStrand {
    float rest[3];                                 // where it stands on the head at rest
    uint16_t at[3], share[2];                      // the corners around it, the first two's shares (65535 = 1)
    int16_t nrm[3];
    uint16_t tu[3], tv[3], uv[2], most, rank, bulge, unused;   // half floats but rank: cm per picture width and height, its spot there, the longest it may be, how far above the flat triangle
};
static_assert(sizeof(HdStrand) == 52, "as in models.hlsl");
constexpr uint32_t kHdFaceMap = 128 * 128 * 4;     // a face's: length, angle of the painted line, how sure, beard
struct HdHair {
    std::vector<HdStrand> strands;                 // by rank
    std::vector<std::string> faces;                // the file HAIR_MAPS
    std::vector<uint8_t> maps;
};
struct HdModel {
    std::string name;
    uint32_t origVtx = 0, origIdx = 0;   // the mesh it was made from: another one is not replaced
    uint32_t trees = 1;                  // a grove has more; 0: never looked for in the level mesh
    uint32_t foliage = WORLD_NEEDLES;    // WorldTreePart: what it carries
    uint32_t foliageTris = 0;            // so many of `orig`, the first, are that; the rest is wood
    std::vector<float> orig;             // that mesh's triangles: 3 x (x y z u v) each
    std::vector<HdLod> lods;             // the most detailed first
    std::vector<std::string> tex;
    HdFur fur;                           // then there are no lods: it comes on top of the game's
    HdHair hair;                         // so it is here
    float inside = 0;                    // cm: how far its surface lies inside the game's simple shape, which the rays meet. At most 12
};
struct HdTexture { TexRecord r; std::vector<uint8_t> bytes; };   // as in the texture ring; r.id: HdTexId

// File: magic, version, payload size, payload, CRC32 of the payload. A moving model's payload ends with kHdBindMagic and all versions' HdBinds,
// that of one with doors with kHdHingeMagic and for each version how many and its HdHinges.
constexpr uint32_t kHdHingeMagic = 0x474E4948u;   // "HING"
constexpr uint32_t kHdMostDoors = 4;
constexpr uint32_t kHdBindMagic = 0x444E4942u, kHdFurMagic = 0x53525546u, kHdHairMagic = 0x52494148u, kHdMapsMagic = 0x5350414Du;   // "BIND", "FURS", "HAIR", "MAPS"
constexpr uint32_t kHdMeshMagic = 0x44483247u, kHdTexMagic = 0x54483247u, kHdMeshVersion = 2, kHdTexVersion = 1, kHdGamePart = 0x10000;   // a sub's texture from there on: the game's part
// "G2HD", "G2HT"
constexpr uint32_t kHdMostBlades = 65536, kHdMostFaces = 512;
bool HdRead(const wchar_t* path, HdModel* out, std::string* why);
bool HdReadTexture(const wchar_t* path, HdTexture* out, std::string* why);
uint32_t HdCrc(const uint8_t* p, size_t n);              // as zlib's
std::string HdPartName(const MeshVertex* v, uint32_t vtx);  // so do the parts of jointed models
std::string HdFurName(const SkinVertex* v, uint32_t vtx);   // skinned meshes come without a name: their fur is called after them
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
