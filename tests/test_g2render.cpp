#include <algorithm>
// Tests for g2render's world renderer (x64): renders into shared targets this test creates by name, reads pixels back.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <array>
#include <functional>
#include "shape.h"
#include "lights.h"
#include "falls.h"
#include "water.h"
#include "ipc/g2ipc.h"
#include "../g2render/device.h"
#include "../g2render/world.h"
#include "../g2render/motion.h"
#include "../g2render/upscale.h"
#include "../g2render/framegen.h"
#include "../g2render/models.h"
#include <initializer_list>
#include <utility>
#include "../g2render/tonemap.h"
#include "../g2render/wind.h"
#include "../g2render/clutter.h"
#include "../g2render/flies.h"
#include "../g2render/floor.h"
#include "../g2render/rt_scene.h"
#include "../g2render/hd_pack.h"
#include "../g2render/hd_textures.h"
#include "../g2render/hd_draw.h"
#include "../g2render/openings.h"
#include "../g2render/land.h"
#include "../g2render/towers.h"
#include "../g2render/air.h"
#include <map>
#include "../g2render/tree_match.h"

using Microsoft::WRL::ComPtr;
static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_failed; } } while (0)
static const char* g_only = nullptr;   // test_g2render.exe only <part of a name>
#define RUN(t) do { if (g_only && !strstr(#t, g_only)) break; printf("%s\n", #t); t(); } while (0)

struct Shared { ComPtr<ID3D12Resource> res; HANDLE h = nullptr; };
static Shared MakeShared(const wchar_t* name, DXGI_FORMAT fmt, UINT w, UINT h) {
    Shared s;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rd = {};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = fmt; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | (fmt == DXGI_FORMAT_R8G8B8A8_UNORM ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
    if (FAILED(g2r::Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_SHARED, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s.res))))
        return s;
    g2r::Device()->CreateSharedHandle(s.res.Get(), nullptr, GENERIC_ALL, name, &s.h);
    return s;
}
struct Targets { Shared color, depth, preview, final, between; };
static Targets MakeTargets(uint32_t gen, UINT w, UINT h, bool betweens = false) {
    wchar_t n[96];
    Targets t;
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_color", GetCurrentProcessId(), gen);
    t.color = MakeShared(n, DXGI_FORMAT_R8G8B8A8_UNORM, w, h);
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_depth", GetCurrentProcessId(), gen);
    t.depth = MakeShared(n, DXGI_FORMAT_R32_FLOAT, w, h);
    swprintf(n, 96, L"Local\\g2r_%lu_g%u_preview", GetCurrentProcessId(), gen);
    if (betweens) {
        swprintf(n, 96, L"Local\\g2r_%lu_g%u_final", GetCurrentProcessId(), gen);
        t.final = MakeShared(n, DXGI_FORMAT_R8G8B8A8_UNORM, w, h);
        swprintf(n, 96, L"Local\\g2r_%lu_g%u_between", GetCurrentProcessId(), gen);
        t.between = MakeShared(n, DXGI_FORMAT_R8G8B8A8_UNORM, w, h);
        swprintf(n, 96, L"Local\\g2r_%lu_g%u_preview", GetCurrentProcessId(), gen);
    }
    t.preview = MakeShared(n, DXGI_FORMAT_R8G8B8A8_UNORM, kG2PreviewAtlas, kG2PreviewAtlas);
    return t;
}

static std::vector<uint32_t> ReadImage(const Targets& t, UINT w, UINT h) {   // the whole shared colour target, R in the low byte
    static ComPtr<ID3D12CommandAllocator> al; static ComPtr<ID3D12GraphicsCommandList> cl;
    ComPtr<ID3D12Resource> rb;
    ID3D12Device* dev = g2r::Device();
    const UINT pitch = (w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC rd = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, (UINT64)pitch * h, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb));
    if (!al) {
        dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al));
        dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al.Get(), nullptr, IID_PPV_ARGS(&cl));
        cl->Close();
    }
    g2r::WaitIdle();
    al->Reset(); cl->Reset(al.Get(), nullptr);
    D3D12_TEXTURE_COPY_LOCATION from = {t.color.res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, to = {rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    to.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch};
    cl->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);   // COMMON promotes and decays by itself
    cl->Close();
    ID3D12CommandList* l[] = {cl.Get()};
    g2r::Queue()->ExecuteCommandLists(1, l);
    g2r::WaitIdle();
    std::vector<uint32_t> px((size_t)w * h);
    uint8_t* q = nullptr;
    rb->Map(0, nullptr, (void**)&q);
    for (UINT y = 0; y < h; ++y) memcpy(&px[(size_t)y * w], q + (size_t)y * pitch, w * 4);
    rb->Unmap(0, nullptr);
    return px;
}

static const float kNear = 1, kFar = 100;
static void Identity(float* m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void Perspective(float* m) {   // D3D left-handed, fov 90 degrees, square
    memset(m, 0, 64);
    m[0] = 1; m[5] = 1; m[10] = kFar / (kFar - kNear); m[11] = 1; m[14] = -kNear * kFar / (kFar - kNear);
}
static FramePacket Packet(UINT w, UINT h, uint32_t seq) {
    FramePacket p = {};
    p.frameSeq = seq;
    p.worldSeq = seq;   // each test loads world <seq>
    Identity(p.view);
    Perspective(p.proj);
    p.viewport[2] = (float)w; p.viewport[3] = (float)h;
    p.farPlane = kFar;
    p.treeWind = 1;
    return p;
}

// A world region (header + data) with one triangle at view depth z, one material, one group.
static std::vector<uint8_t> MakeWorld(uint32_t seq, float z, uint32_t color, uint32_t texId) {
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = seq;
    h.vtxCount = 3; h.idxCount = 3; h.matCount = 1; h.groupCount = 1;
    h.vtxOffset = 128; h.idxOffset = h.vtxOffset + 3 * sizeof(WorldVertex);
    h.matOffset = h.idxOffset + 16; h.groupOffset = h.matOffset + sizeof(WorldMaterial);
    std::vector<uint8_t> b(h.groupOffset + sizeof(WorldGroup), 0);
    memcpy(b.data(), &h, sizeof(h));
    WorldVertex* v = (WorldVertex*)(b.data() + h.vtxOffset);
    const float p[3][3] = {{-z / 2, -z / 2, z}, {0, z / 2, z}, {z / 2, -z / 2, z}};
    for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, p[i], 12); v[i].nrm[2] = -1; v[i].color = color; }
    uint32_t* ix = (uint32_t*)(b.data() + h.idxOffset);
    ix[0] = 0; ix[1] = 2; ix[2] = 1;   // counter-clockwise on the screen: the side the game shows
    WorldMaterial m = {texId, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0};
    memcpy(b.data() + h.matOffset, &m, sizeof(m));
    WorldGroup g = {0, 0, 0, 3};
    memcpy(b.data() + h.groupOffset, &g, sizeof(g));
    return b;
}
static int Ch(uint32_t rgba, int i) { return (rgba >> (8 * i)) & 255; }   // R8G8B8A8: byte 0 = R
static bool Near(int a, int b, int tol) { return a - b <= tol && b - a <= tol; }

// ---- Phase 4B: the pack
template <class T> static void Add(std::vector<uint8_t>& b, const T& v) { b.insert(b.end(), (const uint8_t*)&v, (const uint8_t*)(&v + 1)); }
static void AddName(std::vector<uint8_t>& b, const char* s) { char n[64] = {}; strcpy_s(n, s); Add(b, n); }
static std::vector<uint8_t> Packed(uint32_t magic, const std::vector<uint8_t>& pay) {
    std::vector<uint8_t> f;
    Add(f, magic); Add(f, magic == g2r::kHdMeshMagic ? 2u : 1u); Add(f, (uint32_t)pay.size());   // as tools/hd writes them: thousands of textures stay usable when the models change
    f.insert(f.end(), pay.begin(), pay.end());
    uint32_t c = ~0u;                    // CRC32 as zlib's, bit by bit
    for (uint8_t x : pay) { c ^= x; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    Add(f, ~c);
    return f;
}
static std::vector<uint8_t> HdFile(const char* name, uint32_t origVtx, uint32_t origIdx, const std::vector<g2r::HdLod>& lods, const char* tex, const std::vector<float>& orig = {}, uint32_t foliage = WORLD_NEEDLES) {
    std::vector<uint8_t> p;
    AddName(p, name);
    Add(p, origVtx); Add(p, origIdx); Add(p, lods[0].subs[0].texId >= 0x10000 ? 0u : 1u); Add(p, foliage); Add(p, orig.empty() ? 1u : (uint32_t)orig.size() / 15 * 4 / 5); Add(p, orig.empty() ? 1u : (uint32_t)orig.size() / 15); Add(p, (uint32_t)lods.size()); Add(p, tex ? 1u : 0u);
    if (tex) AddName(p, tex);
    for (int i = 0; orig.empty() && i < 15; ++i) Add(p, (float)i);
    for (float f : orig) Add(p, f);
    for (const auto& l : lods) {
        Add(p, l.until); Add(p, (uint32_t)l.v.size()); Add(p, (uint32_t)l.i.size()); Add(p, (uint32_t)l.subs.size());
        for (auto& v : l.v) Add(p, v);
        for (auto i : l.i) Add(p, i);
        for (auto& s : l.subs) Add(p, s);
    }
    if (!lods[0].bind.empty()) { Add(p, g2r::kHdBindMagic); for (const auto& l : lods) for (auto& b : l.bind) Add(p, b); }
    if (!lods[0].hinges.empty()) { Add(p, g2r::kHdHingeMagic); for (const auto& l : lods) { Add(p, (uint32_t)l.hinges.size()); for (auto& h : l.hinges) Add(p, h); } }
    return Packed(g2r::kHdMeshMagic, p);
}
static std::vector<uint8_t> HdTexFile(const char* name, uint32_t bgra, uint32_t fmt = G2TEX_BGRA8) {
    std::vector<uint8_t> p;
    TexRecord r = {};
    r.w = r.h = r.levels = 1; r.fmt = fmt; r.bytes = 4;
    strcpy_s(r.name, name);
    Add(p, r); Add(p, bgra);
    return Packed(g2r::kHdTexMagic, p);
}
static g2r::HdLod HdQuad(float until, float half, float z = 0) {   // facing -z, one part with texture 1
    g2r::HdLod l;
    l.until = until;
    for (int k = 0; k < 4; ++k) { MeshVertex v = {}; v.pos[0] = k == 1 || k == 2 ? half : -half; v.pos[1] = k >= 2 ? half : -half; v.pos[2] = z; v.nrm[2] = -1; l.v.push_back(v); }
    l.i = {0, 2, 1, 0, 3, 2};
    l.subs.push_back({1, WORLD_OPAQUE, 0, 6, 1.0f, 0.0f});
    return l;
}
static std::wstring HdFolder() {
    wchar_t t[MAX_PATH];
    GetTempPathW(MAX_PATH, t);
    static int n = 0;
    std::wstring d = std::wstring(t) + L"g2hd_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(++n);   // process numbers come again, and old folders stay
    CreateDirectoryW(d.c_str(), nullptr); CreateDirectoryW((d + L"\\meshes").c_str(), nullptr); CreateDirectoryW((d + L"\\textures").c_str(), nullptr);
    return d;
}
static void Put(const std::wstring& path, const std::vector<uint8_t>& b, size_t n = ~(size_t)0) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") || !f) return;
    fwrite(b.data(), 1, n < b.size() ? n : b.size(), f);
    fclose(f);
}
static bool TakeSoon(g2r::HdModel* m, std::vector<g2r::HdTexture>* t, int ms = 3000) {
    for (; ms > 0; ms -= 5) { if (g2r::HdTake(m, t)) return true; Sleep(5); }
    return false;
}
static void test_hd_file_round_trip() {
    const std::wstring p = HdFolder() + L"\\meshes\\FIR.g2hd";
    Put(p, HdFile("FIR", 86, 297, {HdQuad(1200, 3), HdQuad(1e9f, 5)}, "BARK"));
    g2r::HdModel m;
    std::string why;
    CHECK(g2r::HdRead(p.c_str(), &m, &why) && why.empty());
    CHECK(m.name == "FIR" && m.origVtx == 86 && m.origIdx == 297 && m.orig.size() == 15 && m.orig[14] == 14 && m.tex.size() == 1 && m.tex[0] == "BARK");
    CHECK(m.foliage == WORLD_NEEDLES && m.foliageTris == 1);
    CHECK(m.lods.size() == 2 && m.lods[0].until == 1200 && m.lods[1].v.size() == 4 && m.lods[1].v[2].pos[0] == 5 && m.lods[1].i[5] == 2);
    CHECK(m.lods.size() == 2 && m.lods[0].subs[0].texId == g2r::HdTexId("BARK") && (g2r::HdTexId("BARK") & 3) == 2 && g2r::HdTexId("BARK") != g2r::HdTexId("TWIG"));
}
static void Bind(g2r::HdLod* l) {         // each corner follows the mean of the first four of the game's
    for (const MeshVertex& v : l->v) {
        g2r::HdBind b = {};
        for (int k = 0; k < 4; ++k) { b.at[k] = (uint16_t)k; b.w[k] = 2048; }
        memcpy(b.rest, v.pos, 12);
        l->bind.push_back(b);
    }
}
static void test_hd_file_of_a_moving_model() {   // which of the game's points each corner follows: behind everything else
    const std::wstring p = HdFolder() + L"\\meshes\\BOW.g2hd";
    g2r::HdLod a = HdQuad(1200, 3), b = HdQuad(1e9f, 5);
    Bind(&a); Bind(&b);
    g2r::HdModel m;
    std::string why;
    Put(p, HdFile("BOW", 53, 180, {a, b}, "BARK"));
    CHECK(g2r::HdRead(p.c_str(), &m, &why) && m.lods.size() == 2 && m.lods[0].bind.size() == 4 && m.lods[1].bind.size() == 4 && m.lods[1].bind[2].rest[0] == 5 && m.lods[0].bind[1].at[3] == 3);
    a.bind[2].at[1] = 53;                                  // a point there is not
    Put(p, HdFile("BOW", 53, 180, {a, b}, "BARK"));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why) && !why.empty());
    a.bind[2].at[1] = 1; a.bind[2].w[1] = 0;               // shares that are not one together: it would shrink towards the middle
    Put(p, HdFile("BOW", 53, 180, {a, b}, "BARK"));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    a.bind[2].w[1] = 2048; b.bind.pop_back();              // too few
    Put(p, HdFile("BOW", 53, 180, {a, b}, "BARK"));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
}
// Fur: one bone table entry per node, one part of the game's model, blades of 48 bytes
static g2r::HdBlade Blade(float x, float y, float z, uint8_t bone, float rank) {   // on a surface that faces -z, lying along +y
    g2r::HdBlade b = {};
    b.pos[0] = x; b.pos[1] = y; b.pos[2] = z;
    b.nrm[2] = -32767; b.dir[1] = 32767;
    b.w[0] = 65535; b.bone[0] = b.bone[1] = b.bone[2] = b.bone[3] = bone;
    b.rank = (uint16_t)(rank * 65535);
    b.size[0] = 0x4900; b.size[1] = 0x4200;                // half floats: 10 long, 3 wide
    return b;
}
static std::vector<uint8_t> FurFile(const char* name, uint32_t vtx, uint32_t idx, uint32_t part, const std::vector<g2r::HdBlade>& blades, uint32_t bones = 2, float at = 0) {
    std::vector<uint8_t> p;
    AddName(p, name);
    Add(p, vtx); Add(p, idx); Add(p, 0u); Add(p, 0u); Add(p, 0u); Add(p, 0u); Add(p, 0u); Add(p, 0u);
    Add(p, g2r::kHdFurMagic); Add(p, bones); Add(p, 1u); Add(p, (uint32_t)blades.size());
    for (uint32_t b = 0; b < bones; ++b) { const float m[12] = {1, 0, 0, b * at, 0, 1, 0, 0, 0, 0, 1, 0}; Add(p, m); }   // at rest into the bone's space
    Add(p, part); Add(p, 0u); Add(p, (uint32_t)blades.size());
    for (const auto& b : blades) Add(p, b);
    return Packed(g2r::kHdMeshMagic, p);
}
static void test_hd_file_of_fur() {
    const std::wstring p = HdFolder() + L"\\meshes\\FUR_1.g2hd";
    std::vector<g2r::HdBlade> b = {Blade(1, 2, 3, 1, 0), Blade(4, 5, 6, 0, 0.5f)};
    g2r::HdModel m;
    std::string why;
    Put(p, FurFile("FUR_1", 90, 270, 0, b));
    CHECK(g2r::HdRead(p.c_str(), &m, &why) && m.origVtx == 90 && m.lods.empty() && m.fur.blades.size() == 2 && m.fur.bones.size() == 24 && m.fur.blades[1].pos[2] == 6);
    CHECK(m.fur.subs.size() == 1 && m.fur.subs[0].count == 2);
    b[1].bone[0] = 2;                                      // a bone it has no place for
    Put(p, FurFile("FUR_1", 90, 270, 0, b));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why) && !why.empty());
    b[1].bone[0] = 0;
    Put(p, FurFile("FUR_1", 90, 270, 64, b));              // of a part no model has
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    Put(p, FurFile("FUR_1", 90, 270, 0, {}));              // nothing in it
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    Put(p, FurFile("CHEST", 90, 270, 0, b));              // fur under a still model's name: that has nothing to draw
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    b[1].pos[1] = NAN;
    Put(p, FurFile("FUR_1", 90, 270, 0, b));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    b[1].pos[1] = 5;
    const auto good = FurFile("FUR_1", 90, 270, 0, b);
    for (size_t n = 0; n < good.size(); n += 7) { Put(p, good, n); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); }
}
static std::vector<uint8_t> HairFile(const char* name, uint32_t vtx, uint32_t idx, const std::vector<g2r::HdStrand>& strands) {
    std::vector<uint8_t> p;
    AddName(p, name);
    Add(p, vtx); Add(p, idx); for (int i = 0; i < 6; ++i) Add(p, 0u);
    Add(p, g2r::kHdHairMagic); Add(p, (uint32_t)strands.size());
    for (const auto& s : strands) Add(p, s);
    return Packed(g2r::kHdMeshMagic, p);
}
struct FaceMap { const char* face; uint8_t length, angle, sure, beard; };   // the same everywhere
static std::vector<uint8_t> MapsFile(const std::vector<FaceMap>& maps, uint32_t count = 0) {
    std::vector<uint8_t> p;
    AddName(p, "HAIR_MAPS");
    for (int i = 0; i < 8; ++i) Add(p, 0u);
    Add(p, g2r::kHdMapsMagic); Add(p, count ? count : (uint32_t)maps.size());
    for (const auto& m : maps) AddName(p, m.face);
    for (const auto& m : maps) for (uint32_t i = 0; i < g2r::kHdFaceMap / 4; ++i) { Add(p, m.length); Add(p, m.angle); Add(p, m.sure); Add(p, m.beard); }
    return Packed(g2r::kHdMeshMagic, p);
}
static g2r::HdStrand Strand(float x, float y, uint16_t a, uint16_t b, uint16_t c, float sa, float sb, float rank) {   // on a quad that faces -z
    g2r::HdStrand s = {};
    s.rest[0] = x; s.rest[1] = y;
    s.at[0] = a; s.at[1] = b; s.at[2] = c;
    s.share[0] = (uint16_t)(sa * 65535); s.share[1] = (uint16_t)(sb * 65535);
    s.nrm[2] = -32767;
    s.tu[0] = 0x4900; s.tv[1] = 0x4900;                    // half floats: 10 cm a picture
    s.uv[0] = s.uv[1] = 0x3800; s.most = 0x5380;           // 0.5; 60
    s.rank = (uint16_t)(rank * 65535);
    return s;
}
static void test_hd_file_of_hair() {
    const std::wstring p = HdFolder() + L"\\meshes\\HAIR_X.g2hd";
    std::vector<g2r::HdStrand> s = {Strand(1, 2, 0, 1, 2, 0.5f, 0.2f, 0), Strand(3, 4, 0, 1, 89, 0.5f, 0.2f, 1)};
    g2r::HdModel m;
    std::string why;
    Put(p, HairFile("HAIR_X", 90, 270, s));
    CHECK(g2r::HdRead(p.c_str(), &m, &why) && m.origVtx == 90 && m.lods.empty() && m.hair.strands.size() == 2 && m.hair.strands[1].rest[1] == 4 && m.hair.maps.empty());
    const auto good = HairFile("HAIR_X", 90, 270, s);
    for (size_t n = 0; n < good.size(); n += 7) { Put(p, good, n); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); }
    s[1].at[2] = 90;                                       // a corner the head does not have
    Put(p, HairFile("HAIR_X", 90, 270, s)); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); s[1].at[2] = 89;
    s[0].rest[1] = NAN;
    Put(p, HairFile("HAIR_X", 90, 270, s)); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); s[0].rest[1] = 2;
    s[0].tv[1] = 0x7E00;                                   // a half float that is no number
    Put(p, HairFile("HAIR_X", 90, 270, s)); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); s[0].tv[1] = 0;
    s[0].share[0] = s[0].share[1] = 40000;                 // more than all of it
    Put(p, HairFile("HAIR_X", 90, 270, s)); CHECK(!g2r::HdRead(p.c_str(), &m, &why)); s[0].share[1] = 0;
    Put(p, HairFile("HAIR_X", 90, 270, {})); CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    Put(p, HairFile("FUR_X", 90, 270, s)); CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    Put(p, MapsFile({{"A", 1, 2, 3, 4}, {"B", 5, 6, 7, 8}}));
    CHECK(g2r::HdRead(p.c_str(), &m, &why) && m.hair.faces.size() == 2 && m.hair.faces[1] == "B" && m.hair.maps.size() == 2 * g2r::kHdFaceMap && m.hair.maps[g2r::kHdFaceMap + 1] == 6);
    Put(p, MapsFile({{"A", 1, 2, 3, 4}}, 2)); CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    Put(p, MapsFile({{"A", 1, 2, 3, 4}}, 0x20000001)); CHECK(!g2r::HdRead(p.c_str(), &m, &why));
}
static void test_fur_thins_out_without_a_jump() {
    CHECK(g2r::FurShare(100) == 1 && g2r::FurLength(100) == 1 && g2r::FurLength(2500) == 0 && g2r::FurLength(9000) == 0);
    for (float d = 100; d < 2600; d += 10) {
        const float a = g2r::FurShare(d), b = g2r::FurShare(d + 10), k = g2r::FurLength(d), l = g2r::FurLength(d + 10);
        CHECK(b <= a && a - b < 0.04f && l <= k && k - l < 0.02f);
    }
    CHECK(g2r::FurShare(1200) > 0.3f && g2r::FurShare(1200) < 0.4f);
}
static void test_hd_file_broken() {      // cut off anywhere, a wrong byte, an index past the end: an answer, never a crash
    const std::wstring p = HdFolder() + L"\\meshes\\FIR.g2hd";
    const auto good = HdFile("FIR", 86, 297, {HdQuad(1200, 3)}, "BARK");
    g2r::HdModel m;
    int wrong = 0;
    for (size_t n = 0; n < good.size(); n += 97) { std::string why; Put(p, good, n); wrong += g2r::HdRead(p.c_str(), &m, &why) || why.empty(); }
    CHECK(wrong == 0);
    auto bad = good;
    bad[good.size() / 2] ^= 4;
    Put(p, bad);
    std::string why;
    CHECK(!g2r::HdRead(p.c_str(), &m, &why) && !why.empty());
    why.clear();
    Put(p, HdFile("FIR", 86, 297, {HdQuad(1200, 3)}, "BARK", {}, 9));   // foliage of a kind there is not
    CHECK(!g2r::HdRead(p.c_str(), &m, &why) && !why.empty());
    auto l = HdQuad(1200, 3);
    l.i[4] = 4;
    Put(p, HdFile("FIR", 86, 297, {l}, "BARK"));
    CHECK(!g2r::HdRead(p.c_str(), &m, &why));
    CHECK(!g2r::HdRead(L"C:\\nowhere\\x.g2hd", &m, &why));
    bad = good;
    bad[4] = 1;                          // of the format before
    Put(p, bad);
    why.clear();
    CHECK(!g2r::HdRead(p.c_str(), &m, &why) && !why.empty());
}
static void test_hd_loads_once() {
    const std::wstring d = HdFolder();
    Put(d + L"\\meshes\\FIR.g2hd", HdFile("FIR", 4, 6, {HdQuad(1e9f, 3)}, "BARK"));
    Put(d + L"\\meshes\\FIR2.g2hd", HdFile("FIR2", 4, 6, {HdQuad(1e9f, 3)}, "BARK"));
    Put(d + L"\\meshes\\TORN.g2hd", HdFile("TORN", 4, 6, {HdQuad(1e9f, 3)}, "BARK"), 200);
    Put(d + L"\\textures\\BARK.g2t", HdTexFile("BARK", 0xFF112233));
    g2r::HdOpen(d.c_str());
    CHECK(g2r::HdFiles() == 3 && g2r::HdHas("FIR") && !g2r::HdHas("OAK"));
    g2r::HdWant("FIR"); g2r::HdWant("FIR"); g2r::HdWant("OAK"); g2r::HdWant("TORN");
    g2r::HdModel m;
    std::vector<g2r::HdTexture> t;
    CHECK(TakeSoon(&m, &t) && m.name == "FIR" && t.size() == 1 && t[0].r.id == g2r::HdTexId("BARK") && t[0].bytes.size() == 4 && t[0].bytes[0] == 0x33);
    CHECK(!TakeSoon(&m, &t, 200) && !g2r::HdHas("TORN"));
    g2r::HdWantAll();
    CHECK(TakeSoon(&m, &t) && m.name == "FIR2" && t.empty());   // its texture went out with the first
    CHECK(!TakeSoon(&m, &t, 100));
    g2r::HdClose();
    CHECK(!g2r::HdHas("FIR"));
}
static void test_hd_what_is_seen_comes_first() {   // the trees, which the level waits for, then what is asked for by name, then the rest
    const std::wstring d = HdFolder();
    g2r::HdLod stone = HdQuad(1e9f, 3);
    stone.subs[0].texId = 0x10000;
    for (int i = 0; i < 40; ++i) { char n[8]; sprintf_s(n, "A%02d", i); Put(d + L"\\meshes\\" + std::wstring(n, n + 3) + L".g2hd", HdFile(n, 4, 6, {stone}, nullptr)); }
    Put(d + L"\\meshes\\YEW.g2hd", HdFile("YEW", 4, 6, {HdQuad(1e9f, 3)}, "BARK"));
    Put(d + L"\\meshes\\ZED.g2hd", HdFile("ZED", 4, 6, {stone}, nullptr));
    Put(d + L"\\textures\\BARK.g2t", HdTexFile("BARK", 0xFF112233));
    g2r::HdOpen(d.c_str());
    g2r::HdWantAll();
    g2r::HdWant("ZED");
    CHECK(g2r::HdTreesBusy());
    int yew = -1, zed = -1, n = 0;
    g2r::HdModel m;
    std::vector<g2r::HdTexture> t;
    for (; TakeSoon(&m, &t, 300); ++n) { if (m.name == "YEW") { yew = n; CHECK(!g2r::HdTreesBusy()); } if (m.name == "ZED") zed = n; }
    printf("  %d models: the tree was number %d, the one asked for %d\n", n, yew, zed);
    CHECK(n == 42 && yew >= 0 && yew <= 1 && zed >= 0 && zed < 30);   // some may be read before it is asked for; by the alphabet it would be the last
    g2r::HdClose();
}
// A grid of ground, 4 m a square, with a round hill in the middle; the triangles do not share their corners' records, as in the game's levels
static void Hill(std::vector<WorldVertex>* v, std::vector<uint32_t>* ix, float height, int n = 8) {
    auto at = [&](int x, int z) {
        WorldVertex w = {};
        w.pos[0] = (x - n / 2) * 400.0f; w.pos[2] = (z - n / 2) * 400.0f;
        w.pos[1] = height * expf(-(w.pos[0] * w.pos[0] + w.pos[2] * w.pos[2]) / 6e5f);
        w.nrm[1] = 1; w.color = 0xFFFFFFFF;
        ix->push_back((uint32_t)v->size()); v->push_back(w);
    };
    for (int x = 0; x < n; ++x) for (int z = 0; z < n; ++z) { at(x, z); at(x + 1, z + 1); at(x, z + 1); at(x, z); at(x + 1, z); at(x + 1, z + 1); }
}
static void test_ground_is_rounded_and_stays_closed() {
    std::vector<WorldVertex> v; std::vector<uint32_t> ix;
    Hill(&v, &ix, 300);
    for (size_t i = 0; i < v.size(); ++i) { v[i].nrm[0] = 0.9f * sinf((float)i * 2.4f); v[i].nrm[1] = i % 5 ? 0.3f : -0.3f; v[i].nrm[2] = 0.9f * cosf((float)i * 2.4f); }   // the game shades some corners oddly
    const uint32_t tris = (uint32_t)ix.size() / 3;
    std::vector<bool> land(tris, true);
    land[40] = false;                                        // a paved triangle in it
    uint32_t bent = 0;
    const std::vector<g2r::LandTri> l = g2r::LandShape(v.data(), (uint32_t)v.size(), ix.data(), (uint32_t)ix.size(), land, &bent);
    CHECK(l.size() == tris && bent > 20);
    float up = 0, down = 0;
    uint32_t pairs = 0, open = 0, paved = 0;
    std::map<std::array<float, 6>, std::pair<uint32_t, int>> seen;
    for (uint32_t t = 0; t < tris; ++t) for (int e = 0; e < 3; ++e) {
        const float *a = v[ix[t * 3 + e]].pos, *b = v[ix[t * 3 + (e + 1) % 3]].pos;
        const auto other = seen.find({b[0], b[1], b[2], a[0], a[1], a[2]});
        if (other != seen.end()) {                           // the same curve from the other side, the other way round
            const auto [q, f] = other->second;
            ++pairs;
            float off = fabsf(l[t].near_[e] - l[q].near_[f]);
            for (int k = 0; k < 3; ++k) off += fabsf(l[t].c[e * 2][k] - l[q].c[f * 2 + 1][k]) + fabsf(l[t].c[e * 2 + 1][k] - l[q].c[f * 2][k]);
            open += off > 1e-3f;
            if (t == 40 || q == 40) for (int k = 0; k < 6; ++k) paved += l[t].c[e * 2 + k / 3][k % 3] != 0;
        } else seen[{a[0], a[1], a[2], b[0], b[1], b[2]}] = {t, e};
        for (int k = 0; k < 2; ++k) { up = (std::max)(up, l[t].c[e * 2 + k][1]); down = (std::max)(down, -l[t].c[e * 2 + k][1]); }
    }
    printf("  %u of %u edges bent, up %.1f, down %.1f, open %u\n", bent, pairs, up, down, open);
    CHECK(open == 0 && paved == 0 && pairs > 100);
    CHECK(up > 5 && up <= g2r::kLandSteep / 0.75f + 0.01f && down > 1 && down <= g2r::kLandSunk + 0.01f);
    CHECK(l[40].nrm[0] == 0 && l[41].near_[0] <= g2r::kLandSteep / 0.75f);
    auto away = [&](const std::vector<g2r::LandTri>& a, const std::vector<uint32_t>& at, uint32_t* made) {   // new normals that look away from the side one sees
        uint32_t bad = 0;
        for (uint32_t t = 0; t < a.size(); ++t) {
            const float *p = v[at[t * 3]].pos, *q = v[at[t * 3 + 1]].pos, *r = v[at[t * 3 + 2]].pos;
            const float e[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, f[3] = {r[0] - p[0], r[1] - p[1], r[2] - p[2]};
            const float n[3] = {f[1] * e[2] - f[2] * e[1], f[2] * e[0] - f[0] * e[2], f[0] * e[1] - f[1] * e[0]};
            for (int k = 0; k < 3; ++k) if (const uint32_t w = a[t].nrm[k]) {
                ++*made;
                bad += n[0] * ((w & 1023) / 1023.0f * 2 - 1) + n[1] * (((w >> 10) & 1023) / 1023.0f * 2 - 1) + n[2] * (((w >> 20) & 1023) / 1023.0f * 2 - 1) <= 0;
            }
        }
        return bad;
    };
    uint32_t made = 0;
    const uint32_t wrong = away(l, ix, &made);
    printf("  %u normals, %u look the wrong way\n", made, wrong);
    CHECK(made > tris && wrong == 0);
    {   // the game's levels hold many triangles twice, in one place: they count once and get the same curves, corners in any order
        std::vector<uint32_t> two = ix;
        for (uint32_t t = 0; t < tris; ++t) for (int k = 0; k < 3; ++k) two.push_back(ix[t * 3 + (k + 1) % 3]);
        std::vector<bool> both = land;
        both.insert(both.end(), land.begin(), land.end());
        uint32_t bent2 = 0;
        const std::vector<g2r::LandTri> l2 = g2r::LandShape(v.data(), (uint32_t)v.size(), two.data(), (uint32_t)two.size(), both, &bent2);
        CHECK(l2.size() == 2 * tris && bent2 == bent);
        float off = 0;
        for (uint32_t t = 0; t < tris; ++t) for (int k = 0; k < 18; ++k) off = (std::max)(off, fabsf(l2[t].c[k / 3][k % 3] - l[t].c[k / 3][k % 3]) + fabsf(l2[tris + t].c[k / 3][k % 3] - l[t].c[(k / 3 + 2) % 6][k % 3]));
        CHECK(off < 1e-3f);
        both[tris + 60] = false;                             // but a picture that lies on the ground there keeps it as it is
        g2r::LandShape(v.data(), (uint32_t)v.size(), two.data(), (uint32_t)two.size(), both, &bent2);
        CHECK(bent2 < bent);
    }
    CHECK(g2r::LandShape(v.data(), 5, ix.data(), (uint32_t)ix.size(), land, &bent).empty());   // indices that lead nowhere
    CHECK(g2r::LandShape(nullptr, 0, nullptr, 0, {}, nullptr).empty());
    g2r::LandCells c;
    g2r::LandSplit(v.data(), ix.data(), 6, (uint32_t)ix.size() - 6, l, 1000, &c);      // a group that begins at the third triangle
    uint32_t sum = 0;
    for (const g2r::LandCell& x : c.cells) sum += x.bent + x.plain;
    CHECK(c.cells.size() > 4 && sum == tris - 2 && c.idx.size() == ix.size() - 6 && c.tris.size() <= sum && c.tris.size() > 60);
    const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0};              // at the origin, looking along z, 90 degrees wide
    CHECK(g2r::LandSeen({0, 0, 0, 0, {0, 0, 500}, 10}, m) && !g2r::LandSeen({0, 0, 0, 0, {0, 0, -500}, 10}, m) && !g2r::LandSeen({0, 0, 0, 0, {600, 0, 500}, 10}, m));
    CHECK(g2r::LandSeen({0, 0, 0, 0, {600, 0, 500}, 80}, m) && !g2r::LandSeen({0, 0, 0, 0, {0, -600, 500}, 10}, m) && g2r::LandSeen({0, 0, 0, 0, {0, 0, -50}, 60}, m));
}
static void test_window_ends_are_known() {   // a street, a wall of 46 cm, a room behind it
    std::vector<WorldVertex> v;
    std::vector<uint32_t> idx;
    auto quad = [&](std::array<std::array<float, 3>, 4> p, uint32_t color) {
        const uint32_t at = (uint32_t)v.size();
        for (auto& c : p) { WorldVertex w = {}; memcpy(w.pos, c.data(), 12); w.color = color; v.push_back(w); }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(at + i);
    };
    quad({{{-200, -150, 0}, {-200, 150, 0}, {200, 150, 0}, {200, -150, 0}}}, 0xFF808080);
    quad({{{-200, -150, 46}, {200, -150, 46}, {200, 150, 46}, {-200, 150, 46}}}, 0xFF404040);
    quad({{{-200, 150, 46}, {200, 150, 46}, {200, 150, 600}, {-200, 150, 600}}}, 0xFF404040);
    quad({{{-200, -150, 600}, {200, -150, 600}, {200, 150, 600}, {-200, 150, 600}}}, 0xFF404040);
    for (float x : {-200.0f, 200.0f}) quad({{{x, -150, 46}, {x, 150, 46}, {x, 150, 600}, {x, -150, 600}}}, 0xFF404040);
    const g2r::Opening out = {{20, 10, -3}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 50, 40}, in = {{25, 12, 49}, {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 50, 40}, edge = {{180, 10, -3}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 50, 40};
    auto s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), &out, 1);
    CHECK(s.size() == 1 && !s[0].roomHere && s[0].roomThere && s[0].bare && fabsf(s[0].end - 49) < 0.1f && s[0].light == 0x40);
    s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), &in, 1);
    CHECK(s.size() == 1 && s[0].roomHere && !s[0].roomThere && s[0].bare && s[0].light == 0x80);
    const size_t closed = idx.size();
    quad({{{-3000, 60, -140}, {3000, 60, -140}, {3000, 60, 0}, {-3000, 60, 0}}}, 0xFFFFFFFF);          // an upper storey hangs over the street
    quad({{{-3000, -150, -900}, {900, -150, -900}, {900, 900, -900}, {-3000, 900, -900}}}, 0xFFFFFFFF);   // and a house stands opposite, a lane beside it
    s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), &out, 1);
    CHECK(s.size() == 1 && !s[0].roomHere);
    idx.resize(closed);
    const g2r::Opening both[2] = {out, in}, off[2] = {out, {{120, 12, 49}, {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}, 50, 40}};
    s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), off, 2);
    CHECK(s.size() == 2 && !s[0].bare);                        // a metre to the side: the two would hang one over the other
    s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), both, 2);
    CHECK(s.size() == 2 && !s[0].bare && !s[1].bare);          // each has the other
    s = g2r::EndsOf(v.data(), idx.data(), (uint32_t)idx.size(), &edge, 1);
    CHECK(s.size() == 1 && !s[0].bare);                        // half of it would hang in the air
    s = g2r::EndsOf(v.data(), idx.data(), 6, &out, 1);
    CHECK(s.size() == 1 && !s[0].bare && !s[0].roomHere);      // one layer: no second wall
}
static void test_added_window_has_its_light() {
    uint32_t lut[256] = {};
    CHECK(g2r::WindowAmbient(0x70, false, lut) == 0xFF707070u);          // no table: as it is
    lut[0x70] = 0xFF202040u; lut[0x05] = 0xFF010103u;
    CHECK(g2r::WindowAmbient(0x70, false, lut) == 0xFF202040u);          // in the street the hour counts
    CHECK(g2r::WindowAmbient(0x70, true, lut) == 0xFF707070u);           // not in a room
    CHECK(g2r::WindowAmbient(0x05, true, lut) == 0xFF585858u);           // a wall whose light is in a light picture says little itself
    CHECK(g2r::WindowAmbient(0xFF, true, lut) == 0xFF909090u);
}
static void test_staircase_in_a_tower_is_round() {   // eight sides 395 cm from the axis, a core of 116, a floor winding up between them, a way out through one side
    const g2r::Well w = {500, 700, 4, 395, 116, 400, 118, 0, 900};
    std::vector<WorldVertex> v;
    std::vector<uint32_t> idx;
    std::vector<WorldGroup> g;
    auto at = [&](float k, float side, float y) { const float a = (4 + 22.5f + 45 * k) * 3.14159265f / 180, r = side / cosf(3.14159265f / 8); return std::array<float, 3>{500 + r * cosf(a), y, 700 + r * sinf(a)}; };
    auto quad = [&](std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c, std::array<float, 3> d) {
        const uint32_t n = (uint32_t)v.size();
        for (auto& p : {a, b, c, d}) { WorldVertex x = {}; memcpy(x.pos, p.data(), 12); x.nrm[1] = 1; x.uv[0] = p[1]; v.push_back(x); }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(n + i);
    };
    auto done = [&] { const uint32_t from = g.empty() ? 0 : g.back().firstIndex + g.back().indexCount; g.push_back({(uint32_t)g.size(), 0, from, (uint32_t)idx.size() - from}); };
    auto up = [](int k) { return 100 + 56.0f * k; };
    auto unlit = [](int k) { return k == 5 || k == 6; };   // as in the Valley of Mines: a piece of the staircase that has no light picture
    for (int k = 0; k < 8; ++k) if (k != 3 && !unlit(k)) quad(at((float)k + 1, 395, up(k + 1)), at((float)k, 395, up(k)), at((float)k, 395, 800), at((float)k + 1, 395, 800));   // seen from the axis
    done();
    for (int k = 0; k < 8; ++k) if (!unlit(k)) quad(at((float)k, 116, up(k)), at((float)k + 1, 116, up(k + 1)), at((float)k + 1, 116, 800), at((float)k, 116, 800));
    done();
    for (int k = 0; k < 8; ++k) quad(at((float)k, 116, up(k)), at((float)k, 395, up(k)), at((float)k + 1, 395, up(k + 1)), at((float)k + 1, 116, up(k + 1)));
    done();
    quad(at(3, 395, up(3)), at(3, 600, up(3)), at(4, 600, up(4)), at(4, 395, up(4)));                       // out through the open side
    done();
    quad(at(5, 520, 300), at(6, 520, 300), at(6, 520, 500), at(5, 520, 500));                                 // the next room's wall
    done();
    for (int k = 5; k < 7; ++k) { quad(at((float)k + 1, 395, up(k + 1)), at((float)k, 395, up(k)), at((float)k, 395, 800), at((float)k + 1, 395, 800)); quad(at((float)k, 116, up(k)), at((float)k + 1, 116, up(k + 1)), at((float)k + 1, 116, 800), at((float)k, 116, 800)); }
    done();
    quad(at(1, 395, 850), at(2, 395, 850), at(2, 270, 890), at(1, 270, 890));                                 // the roof above it, seen from outside: not the staircase's
    done();
    quad(at(4, 395, 400), at(4, 439, 400), at(4, 439, 700), at(4, 395, 700));                                 // a door's frame through the wall, without a light picture
    quad(at(4, 395, 700), at(4, 520, 700), at(3, 520, 700), at(3, 395, 700));                                 // and what is above the door, seen from below
    done();
    quad(at(4, 395, 720), at(4, 520, 720), at(4, 520, 780), at(4, 395, 780));                                 // a wall that only ends there: the outside's
    done();
    const std::vector<uint32_t> was = idx;
    const std::vector<WorldGroup> wasG = g;
    std::vector<WorldVertex> more;
    const uint32_t nv = (uint32_t)v.size(), added = g2r::RoundTowers(v.data(), nv, {}, {2, 2, 2, 2, 2, 0, 0, 0, 0}, &more, &idx, &g, {w});
    std::vector<WorldVertex> all = v;
    all.insert(all.end(), more.begin(), more.end());
    CHECK(added > 100 && added < 12000);
    for (int k : {4, 6, 8}) CHECK(g[k].indexCount == 6 && std::equal(idx.begin() + g[k].firstIndex, idx.begin() + g[k].firstIndex + 6, was.begin() + wasG[k].firstIndex));
    float least[2] = {1e9f, 1e9f};                    // the frame and the piece above the door begin at the round wall too
    for (uint32_t i = g[7].firstIndex; i < g[7].firstIndex + g[7].indexCount; ++i) {
        const float* p = all[idx[i]].pos;
        float& l = least[p[1] > 699.9f && atan2f(p[2] - 700, p[0] - 500) * 180 / 3.14159265f + 360 < 4 + 22.5f + 179.5f];
        l = (std::min)(l, hypotf(p[0] - 500, p[2] - 700));
    }
    printf("  a door's frame begins at %.1f, what is above it at %.1f\n", least[0], least[1]);
    CHECK(fabsf(least[0] - 400) < 1 && fabsf(least[1] - 400) < 1);
    float off[2] = {}, lean = 1;
    for (int q : {0, 1, 5}) for (uint32_t i = g[q].firstIndex; i < g[q].firstIndex + g[q].indexCount; i += 3) {
        const WorldVertex* p[3] = {&all[idx[i]], &all[idx[i + 1]], &all[idx[i + 2]]};
        const int c = hypotf(p[0]->pos[0] - 500, p[0]->pos[2] - 700) < 200;
        for (int k = 0; k < 4; ++k) {
            const float x = (k < 3 ? p[k]->pos[0] : (p[0]->pos[0] + p[1]->pos[0] + p[2]->pos[0]) / 3) - 500, z = (k < 3 ? p[k]->pos[2] : (p[0]->pos[2] + p[1]->pos[2] + p[2]->pos[2]) / 3) - 700, r = sqrtf(x * x + z * z);
            off[c] = (std::max)(off[c], fabsf(r - (c ? 118 : 400)));
            if (k < 3) lean = (std::min)(lean, (p[k]->nrm[0] * x + p[k]->nrm[2] * z) / r * (c ? 1 : -1));   // both are seen from between them
        }
    }
    std::map<std::array<int, 6>, int> edges;         // floor and walls meet: open only at the top, and where the way out ends
    for (uint32_t i = 0; i < g[5].firstIndex + g[5].indexCount; i += 3) for (int k = 0; k < 3; ++k) {
        if (i >= g[4].firstIndex && i < g[5].firstIndex) continue;
        std::array<int, 3> a, b;
        for (int c = 0; c < 3; ++c) { a[c] = (int)lroundf(all[idx[i + k]].pos[c] * 16); b[c] = (int)lroundf(all[idx[i + (k + 1) % 3]].pos[c] * 16); }
        if (b < a) std::swap(a, b);
        ++edges[{a[0], a[1], a[2], b[0], b[1], b[2]}];
    }
    int open = 0;
    float slope = 0;
    for (auto& e : edges) if (e.second != 2) {
        const float x = (e.first[0] + e.first[3]) / 32.0f - 500, z = (e.first[2] + e.first[5]) / 32.0f - 700, y = (e.first[1] + e.first[4]) / 32.0f, a = atan2f(z, x) * 180 / 3.14159265f, d = sqrtf(x * x + z * z);
        const float side3 = fmodf(a - 4 - 180 + 900, 360) - 180;   // of the way out: its middle is at 0
        const bool seam = fabsf(fabsf(side3) - 22.5f) < 8 && d > 390, foot = fabsf(fmodf(a - 4 - 22.5f + 1080, 360)) < 3 || fabsf(fmodf(a - 4 - 22.5f + 1080, 360)) > 357;   // the wall's ends beside it; where the first step and the last lie over each other
        open += !(y > 799 || seam || foot || d > 550);
    }
    for (uint32_t i = 0; i < g[2].indexCount; ++i) {   // the floor's height at its edges: as before, by the way around
        const WorldVertex& p = all[idx[g[2].firstIndex + i]];
        const float x = p.pos[0] - 500, z = p.pos[2] - 700, r = sqrtf(x * x + z * z);
        if (r < 398) continue;
        float a = atan2f(z, x) * 180 / 3.14159265f - 4 - 22.5f; a -= 360 * floorf(a / 360 + 1e-4f);
        const float k = floorf(a / 45 + 1e-3f), f = (a - 45 * k - 22.5f) * 3.14159265f / 180;
        if (a > 359 || a < 1) continue;               // the first step and the last lie over each other
        slope = (std::max)(slope, fabsf(p.pos[1] - (100 + 56 * (k + 0.5f + 0.5f * tanf(f) / tanf(3.14159265f / 8)))));
    }
    printf("  a staircase of %u triangles more: wall %.2f and core %.2f cm off their circles, normals %.4f, %d open edges, steps %.2f off\n", added, off[0], off[1], lean, open, slope);
    CHECK(off[0] < 0.6f && off[1] < 0.6f && lean > 0.999f && open == 0 && slope < 0.6f);
}
static void test_towers_are_round() {       // eight sides 6 m from the axis, 8 m high; the ground around it; a room inside; something far off
    const g2r::Tower t = {1000, -2000, 10, 80, 2, {{0, 600, 20}, {800, 500, 20}}, {}};
    std::vector<WorldVertex> v;
    std::vector<uint32_t> idx;
    std::vector<WorldGroup> g;
    auto corner = [&](int k, float y, float side) { const float a = (10 + 22.5f + 45 * k) * 3.14159265f / 180, r = side / cosf(3.14159265f / 8); return std::array<float, 3>{1000 + r * cosf(a), y, -2000 + r * sinf(a)}; };
    auto quad = [&](std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c, std::array<float, 3> d) {
        const uint32_t at = (uint32_t)v.size();
        for (auto& p : {a, b, c, d}) { WorldVertex w = {}; memcpy(w.pos, p.data(), 12); w.nrm[1] = 1; w.uv[0] = p[1]; w.color = 0xFF000000u | (uint32_t)(p[1] / 8 + 50); v.push_back(w); }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(at + i);
    };
    auto done = [&] { const uint32_t from = g.empty() ? 0 : g.back().firstIndex + g.back().indexCount; g.push_back({(uint32_t)g.size(), 0, from, (uint32_t)idx.size() - from}); };
    for (int k = 0; k < 8; ++k) quad(corner(k, 0, 600), corner(k + 1, 0, 600), corner(k + 1, 800, 500), corner(k, 800, 500));   // seen from outside: backwards
    done();
    for (int k = 0; k < 8; ++k) quad(corner(k, 0, 600), corner(k + 1, 0, 600), corner(k + 1, 30, 1500), corner(k, 30, 1500));
    done();
    for (int k = 0; k < 8; ++k) quad(corner(k, 0, 585), corner(k + 1, 0, 585), corner(k + 1, 700, 500), corner(k, 700, 500));   // a room, very near: left as it is
    done();
    quad({0.37f, 0.3f, 9123.4f}, {1.13f, 0.3f, 9400.9f}, {41.31f, 0.3f, 9399.7f}, {40.17f, 0.3f, 9101.9f});   // numbers that do not come back the same from a sum
    done();
    for (int kind = 0; kind < 2; ++kind) {   // a tree against the wall; a room well inside
        for (int k = 0; k < 8; ++k) quad(corner(k, 0, kind ? 450.0f : 600.0f), corner(k + 1, 0, kind ? 450.0f : 600.0f), corner(k + 1, 700, kind ? 400.0f : 500.0f), corner(k, 700, kind ? 400.0f : 500.0f));
        done();
    }
    const std::vector<uint32_t> was = idx;
    const std::vector<WorldGroup> wasG = g;
    std::vector<WorldVertex> more;
    const uint32_t nv = (uint32_t)v.size(), added = g2r::RoundTowers(v.data(), nv, {t}, {0, 0, 2, 0, 1, 2}, &more, &idx, &g);
    CHECK(added > 200 && added < 8000 && g.size() == 6 && idx.size() == was.size() + added * 3u);
    if (g.size() != 6 || !added) return;
    std::vector<WorldVertex> all = v;
    all.insert(all.end(), more.begin(), more.end());
    CHECK(g[2].indexCount == 48 && g[3].indexCount == 6 && g[4].indexCount == 48 && g[5].indexCount == 48 && std::equal(idx.begin() + g[2].firstIndex, idx.end(), was.begin() + wasG[2].firstIndex));
    float off = 0, lean = 1, bump = 0, uv = 0;
    for (uint32_t i = 0; i < g[0].indexCount; i += 3) {
        const WorldVertex* p[3] = {&all[idx[i]], &all[idx[i + 1]], &all[idx[i + 2]]};
        for (int k = 0; k < 4; ++k) {        // its corners, and its middle: that is as far from the circle as the pieces are flat
            const float x = (k < 3 ? p[k]->pos[0] : (p[0]->pos[0] + p[1]->pos[0] + p[2]->pos[0]) / 3) - 1000, y = k < 3 ? p[k]->pos[1] : (p[0]->pos[1] + p[1]->pos[1] + p[2]->pos[1]) / 3;
            const float z = (k < 3 ? p[k]->pos[2] : (p[0]->pos[2] + p[1]->pos[2] + p[2]->pos[2]) / 3) + 2000, r = sqrtf(x * x + z * z), d = fabsf(r - (600 - y / 8));
            (k < 3 ? off : bump) = (std::max)(k < 3 ? off : bump, d);
            if (k < 3) {
                const float n = sqrtf(p[k]->nrm[0] * p[k]->nrm[0] + p[k]->nrm[1] * p[k]->nrm[1] + p[k]->nrm[2] * p[k]->nrm[2]);
                lean = (std::min)(lean, (p[k]->nrm[0] * x + p[k]->nrm[2] * z) / r / n * sqrtf(1 + 1 / 64.0f));   // straight out from the axis, tipped as the wall is
                uv = (std::max)(uv, fabsf(p[k]->uv[0] - y));
            }
        }
    }
    std::map<std::array<int, 6>, int> edges;  // walls and ground: every edge is in two triangles but those at the top and far out
    int open = 0;
    for (uint32_t i = 0; i < g[1].firstIndex + g[1].indexCount; i += 3) for (int k = 0; k < 3; ++k) {
        std::array<int, 3> a, b;
        for (int c = 0; c < 3; ++c) { a[c] = (int)lroundf(all[idx[i + k]].pos[c] * 16); b[c] = (int)lroundf(all[idx[i + (k + 1) % 3]].pos[c] * 16); }
        if (b < a) std::swap(a, b);
        ++edges[{a[0], a[1], a[2], b[0], b[1], b[2]}];
    }
    for (auto& e : edges) if (e.second != 2) {
        const float x = e.first[0] / 16.0f - 1000, z = e.first[2] / 16.0f + 2000;
        open += !(e.second == 1 && ((e.first[1] == 12800 && e.first[4] == 12800) || x * x + z * z > 1300 * 1300));
    }
    printf("  a tower of %u triangles more: %.2f cm off the circle, %.2f between, normals %.4f, picture %.3f, %d open edges\n", added, off, bump, lean, uv, open);
    CHECK(off < 0.1f && bump < 1.0f && lean > 0.999f && uv < 0.01f && open == 0);
    {
        std::vector<WorldVertex> gv(3), extra;
        const float at[3][2] = {{1650, -2600}, {1650, -1400}, {1700, -2000}};
        for (int k = 0; k < 3; ++k) { gv[k].pos[0] = at[k][0]; gv[k].pos[2] = at[k][1]; }
        std::vector<uint32_t> gi = {0, 1, 2};
        std::vector<WorldGroup> gg = {{0, 0, 0, 3}};
        const uint32_t n = g2r::RoundTowers(gv.data(), 3, {t}, {0}, &extra, &gi, &gg);
        printf("  ground across the line between two sides: %u triangles more\n", n);
        CHECK(n > 0 && n < 60);
    }
    {                                        // rooms that need a corner: one reaches into corner 2 between 200 and 400, an opening ends on the wall beside corner 5, a bay goes on through corner 7
        std::vector<WorldVertex> rv;
        auto room = [&](int k, float y0, float y1, float side0, float turn0, float side1, float turn1) {   // a wall between two places beside corner k: how far from the side, and degrees from the corner
            float at[2][2];
            for (int e = 0; e < 2; ++e) { const float a = (10 + 22.5f + 45 * k + (e ? turn1 : turn0)) * 3.14159265f / 180, r = e ? side1 : side0; at[e][0] = 1000 + r * cosf(a); at[e][1] = -2000 + r * sinf(a); }
            const float p[6][3] = {{at[0][0], y0, at[0][1]}, {at[1][0], y0, at[1][1]}, {at[1][0], y1, at[1][1]}, {at[0][0], y0, at[0][1]}, {at[1][0], y1, at[1][1]}, {at[0][0], y1, at[0][1]}};
            for (auto& q : p) { WorldVertex w = {}; memcpy(w.pos, q, 12); rv.push_back(w); }
        };
        room(2, 200, 400, 400, 0, 600, 0);   // the round wall is 575 to 550 from the axis there, the old corner 622 to 595
        room(5, 200, 200, 300, 10, 575 / cosf(12.5f * 3.14159265f / 180), 10);
        room(5, 200, 210, 300, 10, 575 / cosf(12.5f * 3.14159265f / 180), 10);
        room(7, 200, 400, 300, 5, 900, 5);
        std::vector<uint32_t> ri(rv.size());
        for (uint32_t i = 0; i < ri.size(); ++i) ri[i] = i;
        std::vector<g2r::Tower> kept = {t};
        std::vector<WorldGroup> rg = {{0, 0, 0, (uint32_t)ri.size()}};
        g2r::KeepForRooms(rv.data(), ri, rg, {0}, &kept);
        CHECK(!memcmp(&kept[0], &t, sizeof t));   // not a room
        g2r::KeepForRooms(rv.data(), ri, rg, {2}, &kept);
        auto wall = [&](int k, float turn, float y) {   // how far from the axis the outside is now
            const float f = (22.5f - fabsf(turn)) * 3.14159265f / 180, a = (10 + 22.5f + 45 * k + turn) * 3.14159265f / 180, r = (600 - y / 8) / cosf(f);
            float p[3] = {1000 + r * cosf(a), y, -2000 + r * sinf(a)};
            g2r::TowerMove(kept[0], p);
            return hypotf(p[0] - 1000, p[2] + 2000);
        };
        printf("  a room to 600 in a corner: the wall is at %.1f, %.1f beside it, %.1f far above; an opening's rim: %.1f\n", wall(2, 0, 210), wall(2, 15, 210), wall(2, 0, 780), wall(5, 10, 200));
        {                                    // behind a ledge that stands 60 out, a room's corner is 30 past the wall below it: still a room, not a way through
            g2r::Tower ledge = t;
            for (auto& r : ledge.ring) r.out = 60;
            const size_t from = rv.size();
            room(4, 200, 400, 300, 0, 605 / cosf(22.5f * 3.14159265f / 180), 0);
            std::vector<uint32_t> li;
            for (size_t i = from; i < rv.size(); ++i) li.push_back((uint32_t)i);
            std::vector<g2r::Tower> two = {ledge, t};
            g2r::KeepForRooms(rv.data(), li, {{0, 0, 0, (uint32_t)li.size()}}, {2}, &two);
            printf("  a room 30 past the wall: %.2f of the corner stays behind a ledge, %.2f without one\n", two[0].keep[4][7], two[1].keep[4][7]);
            CHECK(two[0].keep[4][7] > 0.9f && two[1].keep[4][7] == 0);
        }
        CHECK(wall(2, 0, 210) > 602 && wall(2, 0, 210) < 612);   // enough and not much more
        CHECK(fabsf(wall(2, 0, 780) - 502.5f) < 0.1f && fabsf(wall(1, 0, 300) - 562.5f) < 0.1f);   // round far above, and the other corners
        CHECK(fabsf(wall(5, 10, 200) - 575 / cosf(12.5f * 3.14159265f / 180)) < 1.1f);   // the opening's rim stays on the wall
        CHECK(fabsf(wall(7, 0, 300) - 562.5f) < 0.1f);           // the bay asks for nothing
        CHECK(fabsf(wall(2, 22.5f, 210) - 573.75f) < 0.01f);     // the middle of a side
        float most = 0, bend = 0, before = 0;
        for (int i = 0; i <= 90; ++i) {      // it is one smooth curve from side to side, and changes gently upwards
            const float w = wall(2, -22.5f + i * 0.5f, 210);
            if (i) most = (std::max)(most, fabsf(w - before));
            before = w;
        }
        for (int i = 0; i < 80; ++i) bend = (std::max)(bend, fabsf(wall(2, 0, i * 10.0f) - wall(2, 0, i * 10.0f + 10)));
        printf("  %.2f cm from one half degree to the next, %.2f in 10 cm of height\n", most, bend);
        CHECK(most < 2.6f && bend < 4);
    }
    float mid[3] = {1000 + 600 * cosf(10 * 3.14159265f / 180), 0, -2000 + 600 * sinf(10 * 3.14159265f / 180)}, stay[3] = {mid[0], mid[1], mid[2]};
    g2r::TowerMove(t, mid);                   // the middle of a side, where doors and lamps are
    CHECK(fabsf(mid[0] - stay[0]) < 0.01f && fabsf(mid[1] - stay[1]) < 0.01f && fabsf(mid[2] - stay[2]) < 0.01f);
    // the known towers: found by their corners, not by their place alone
    CHECK(g2r::TowersIn(v.data(), nv).empty());
    std::vector<WorldVertex> farm;
    for (int k = 0; k < 8; ++k) for (float y : {4000.0f, 5000.0f}) {
        const float a = (13.524f + 22.5f + 45 * k) * 3.14159265f / 180, r = 476 / cosf(3.14159265f / 8);
        WorldVertex w = {}; w.pos[0] = 67698.4f + r * cosf(a); w.pos[1] = y; w.pos[2] = -21801.5f + r * sinf(a); farm.push_back(w);
    }
    CHECK(g2r::TowersIn(farm.data(), 16).size() == 1);
    CHECK(g2r::TowersIn(farm.data(), 4).empty());
}
static void test_openings_are_cut() {      // a wall of two layers 46 cm apart, each 4 x 3 m, and a floor that touches it
    std::vector<WorldVertex> v;
    std::vector<uint32_t> idx;
    auto quad = [&](std::array<std::array<float, 3>, 4> p, float nz, uint32_t color) {
        const uint32_t at = (uint32_t)v.size();
        for (auto& c : p) { WorldVertex w = {}; memcpy(w.pos, c.data(), 12); w.nrm[2] = nz; w.uv[0] = c[0] / 100; w.uv[1] = c[1] / 50; w.color = color; v.push_back(w); }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(at + i);
    };
    quad({{{-200, -150, 0}, {-200, 150, 0}, {200, 150, 0}, {200, -150, 0}}}, -1, 0xFF808080);
    quad({{{-200, -150, 46}, {200, -150, 46}, {200, 150, 46}, {-200, 150, 46}}}, 1, 0xFF404040);
    quad({{{-200, 0, -100}, {200, 0, -100}, {200, 0, 100}, {-200, 0, 100}}}, 0, 0xFFFFFFFF);
    const WorldGroup g[2] = {{0, 0, 0, 12}, {1, 0, 12, 6}};
    g2r::Opening o[2] = {{{20, 10, -3}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 50, 40}, {{5000, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 50, 40}};
    g2r::MeasureOpenings(v.data(), idx.data(), (uint32_t)idx.size(), o, 2);
    printf("  the wall: from %.1f to %.1f; nothing there: %.1f\n", o[0].front, o[0].depth, o[1].depth);
    CHECK(fabsf(o[0].front - 3) < 0.1f && fabsf(o[0].depth - 49) < 0.1f && o[1].depth < 0);
    g2r::CutLevel c;
    g2r::CutOpenings(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), g, 2, o, 2, &c);
    {   // the landscape is left whole: a hill behind the wall keeps its own triangles
        const uint8_t ground[2] = {1, 0};
        g2r::CutLevel left;
        g2r::CutOpenings(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), g, 2, o, 2, &left, false, ground);
        CHECK(left.groups.size() == 2 && left.groups[0].indexCount == 12 && left.cut == 0 && left.spared == 4 && left.vtx.empty());
    }
    std::vector<WorldVertex> all = v;
    all.insert(all.end(), c.vtx.begin(), c.vtx.end());
    double wall[2] = {}, lining = 0;
    bool open = true, facing = true, picture = true;
    CHECK(c.groups.size() == 2 && c.groups[1].matIndex == 1 && c.groups[1].indexCount == 6 && c.groups[0].indexCount + 6 == c.idx.size() && c.lined == 1 && c.cut == 4);
    for (uint32_t i = 0; i + 2 < c.groups[0].indexCount; i += 3) {
        const WorldVertex &a = all[c.idx[i]], &b = all[c.idx[i + 1]], &d = all[c.idx[i + 2]];
        const double nz = (b.pos[0] - a.pos[0]) * (double)(d.pos[1] - a.pos[1]) - (d.pos[0] - a.pos[0]) * (double)(b.pos[1] - a.pos[1]);
        if (fabsf(a.nrm[2]) > 0.5f) {
            wall[a.pos[2] > 20] += fabs(nz) / 2;
            facing = facing && (nz > 0) == (a.nrm[2] > 0);      // nothing was turned round
            for (const WorldVertex* x : {&a, &b, &d}) picture = picture && fabsf(x->uv[0] - x->pos[0] / 100) < 1e-3f && fabsf(x->uv[1] - x->pos[1] / 50) < 1e-3f;
            const float m[2] = {(a.pos[0] + b.pos[0] + d.pos[0]) / 3, (a.pos[1] + b.pos[1] + d.pos[1]) / 3};
            open = open && !(m[0] > -30 && m[0] < 70 && m[1] > -30 && m[1] < 50);
        } else {
            float e[3], f[3];
            for (int k = 0; k < 3; ++k) { e[k] = b.pos[k] - a.pos[k]; f[k] = d.pos[k] - a.pos[k]; }
            const double x = e[1] * f[2] - e[2] * f[1], y = e[2] * f[0] - e[0] * f[2], z = e[0] * f[1] - e[1] * f[0];
            lining += sqrt(x * x + y * y + z * z) / 2;
        }
    }
    printf("  wall left %.0f and %.0f, lining %.0f\n", wall[0], wall[1], lining);
    CHECK(fabs(wall[0] - 112000) < 10 && fabs(wall[1] - 112000) < 10 && open && facing && picture);
    CHECK(fabs(lining - 2 * 46 * 2 * (100 + 80)) < 10);         // both sides of it
    CHECK(c.idx.size() >= 6 && c.idx[c.idx.size() - 6] == 8);   // the floor as it was
    // only what is seen from the window's side: here that is the second layer
    g2r::CutOpenings(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), g, 2, o, 1, &c, true);
    CHECK(c.cut == 2 && c.lined == 1 && c.idx.size() > 6 && c.idx[0] == 0 && c.idx[1] == 1 && c.idx[2] == 2 && c.idx[5] == 3 && c.idx[6] >= v.size());
    g2r::CutOpenings(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), g, 2, o + 1, 1, &c);
    CHECK(c.vtx.empty() && c.idx == idx && c.cut == 0);
}
static void test_hd_no_folder() {
    g2r::HdOpen(L"C:\\nowhere\\at all");
    CHECK(g2r::HdFiles() == 0 && !g2r::HdHas("FIR"));
    g2r::HdWant("FIR"); g2r::HdWantAll();
    g2r::HdModel m;
    std::vector<g2r::HdTexture> t;
    CHECK(!g2r::HdTake(&m, &t));
    g2r::HdClose();
}

static void test_triangle_world_renders() {
    Targets t = MakeTargets(1, 64, 64);
    CHECK(t.color.h && t.depth.h);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 1, 64, 64));
    auto w = MakeWorld(1, 10, 0xFFFF0000, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::LoadedWorldSeq() == 1);
    CHECK(g2r::RenderFrame(Packet(64, 64, 1)));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) == 255 && Ch(c, 1) == 0 && Ch(c, 2) == 0 && Ch(c, 3) == 255);
    const float want = (10 * kFar / (kFar - kNear) - kNear * kFar / (kFar - kNear)) / 10;
    CHECK(d > 0 && d < 1 && fabsf(d - want) < 1e-5f);
    printf("  centre %08X depth %.6f (want %.6f)\n", c, d, want);
    CHECK(g2r::ReadBack(0, 0, &c, &d));
    CHECK(Ch(c, 3) == 0 && d == 1.0f);
}

// Trees built into the level mesh bend like the sway formula says; the same mesh without a tree stays put.
static void test_level_mesh_tree_follows_the_wind_setting() {
    auto w = MakeWorld(940, 10, 0xFF00FF00, 0);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    h.treeCount = 2; h.treeOffset = (w.size() + 15) & ~(size_t)15;
    w.resize((size_t)h.treeOffset + 2 * sizeof(WorldTree), 0);
    ((WorldTree*)(w.data() + h.treeOffset))[1] = {-5.0f, 5.0f, 0.03f, 0.7f};
    for (int i = 0; i < 3; ++i) ((WorldVertex*)(w.data() + h.vtxOffset))[i].tree = 1;
    memcpy(w.data(), &h, sizeof(h));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    float range[2] = {};
    for (int still = 0; still < 2; ++still) {
        float lo = 99, hi = -99;
        for (int f = 0; f < 14 || (!still && hi - lo <= 1 && f < 75); ++f, Sleep(80)) {   // longer in a lull of the wind
            FramePacket p = Packet(64, 64, 940);
            p.treeWind = still ? 0.0f : 1.0f;
            CHECK(g2r::RenderFrame(p));
            int top = 0, n = 0;
            for (int x = 0; x < 64; ++x) { uint32_t c = 0; float d; CHECK(g2r::ReadBack(x, 20, &c, &d)); if (Ch(c, 3)) { top += x; ++n; } }
            const float m = n ? (float)top / n : -50.0f;
            if (m < lo) lo = m; if (m > hi) hi = m;
        }
        range[still] = hi - lo;
    }
    CHECK(range[0] > 1.0f);
    CHECK(range[1] < 0.01f);
}
static void test_level_mesh_tree_sways() {
    auto w = MakeWorld(1, 10, 0xFF00FF00, 0);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    h.treeCount = 2; h.treeOffset = (w.size() + 15) & ~(size_t)15;
    w.resize((size_t)h.treeOffset + 2 * sizeof(WorldTree), 0);
    WorldTree* t = (WorldTree*)(w.data() + h.treeOffset);
    t[1] = {-5.0f, 5.0f, 0.03f, 0.7f};   // up to 3 units at the top of a 10-unit tree
    int moved = 0, still = 0;
    uint32_t seq = 900;
    for (int tree = 0; tree < 2; ++tree) {
        WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
        for (int i = 0; i < 3; ++i) v[i].tree = tree;
        h.worldSeq = ++seq;
        memcpy(w.data(), &h, sizeof(h));
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        float lo = 99, hi = -99, base = 0, baseHi = -99, baseLo = 99;
        for (int f = 0; f < 14; ++f) {
            CHECK(g2r::RenderFrame(Packet(64, 64, seq)));
            float d = 0; uint32_t c = 0;
            int top = 0, topN = 0, bot = 0, botN = 0;
            for (int x = 0; x < 64; ++x) {
                CHECK(g2r::ReadBack(x, 20, &c, &d)); if (Ch(c, 3)) { top += x; ++topN; }
                CHECK(g2r::ReadBack(x, 46, &c, &d)); if (Ch(c, 3)) { bot += x; ++botN; }
            }
            const float m = topN ? (float)top / topN : -50.0f; base = botN ? (float)bot / botN : -50.0f;
            if (m < lo) lo = m; if (m > hi) hi = m;
            if (base < baseLo) baseLo = base; if (base > baseHi) baseHi = base;
            Sleep(80);
        }
        printf("  tree %d: top moves %.1f px, base %.1f px\n", tree, hi - lo, baseHi - baseLo);
        if (tree) { moved = hi - lo >= 1.0f; CHECK(baseHi - baseLo < 1.0f); } else still = hi == lo;
    }
    CHECK(moved && still);
}

// Stall diagnosis: g2render measures each frame's graphics-card time and reads its video memory use and budget
static void test_gpu_frame_time_and_memory_measured() {
    g2r::GpuFrameStats(true);
    auto w = MakeWorld(1, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const FramePacket p = Packet(64, 64, 1);
    for (int i = 0; i < 5; ++i) CHECK(g2r::RenderFrame(p));
    g2r::WaitIdle();
    CHECK(g2r::RenderFrame(p));   // reading a slot back happens when the slot is reused
    const g2r::GpuStats s = g2r::GpuFrameStats(true);
    printf("  frames %u avg %.3f max %.3f ms\n", s.frames, s.frames ? s.sumMs / s.frames : 0.0, s.maxMs);
    CHECK(s.frames >= 3 && s.maxMs > 0.0 && s.maxMs < 1000.0);
    CHECK(g2r::GpuFrameStats(false).frames == 0);
    uint64_t usage = 0, budget = 0, nonLocal = 0;
    CHECK(g2r::VideoMemory(&usage, &budget, &nonLocal));
    CHECK(usage > 0 && budget > 0);
}

// Phase 1F: the world renders into an HDR scene target; the post pass tonemaps it into the shared colour target.
// Phase 1G: the sky, seen in a direction. Uses world 1 from test_triangle_world_renders.
static SkyState SkyAt(float hour, float rain = 0, float clouds = 0) {   // as ReadSkyState turns sun and moon
    SkyState s = {};
    s.on = 1; s.rain = rain; s.clouds = clouds; s.cloudTime = 100;
    s.time = fmodf(hour + 12, 24) / 24;
    const float pi = 3.14159265f, n = s.time <= 0.5f ? s.time : s.time - 1;
    const float a = fabsf(n) <= 0.3f ? pi * (0.5f + 0.5f * n / 0.3f) : pi * (1 + (s.time - 0.3f) / 0.4f), m = (s.time - 0.3f) * 2.5f * pi;
    const float sun[3] = {-0.514f, 0.857f * sinf(a), 0.857f * cosf(a)}, moon[3] = {-0.351f, 0.936f * sinf(m), 0.936f * cosf(m)};
    for (int i = 0; i < 3; ++i) {
        s.sunDir[i] = sun[i] / sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
        s.moonDir[i] = moon[i] / sqrtf(moon[0] * moon[0] + moon[1] * moon[1] + moon[2] * moon[2]);
    }
    return s;
}
static const uint32_t kDayFog = 0xFF424C70, kNightFog = 0xFF04040A;
struct Rgb { float r, g, b; float lum() const { return 0.30f * r + 0.59f * g + 0.11f * b; } };
static Rgb SkySeen(const SkyState& s, uint32_t fog, float x, float y, float z, uint32_t* alpha = nullptr, float* depth = nullptr) {
    const float len = sqrtf(x * x + y * y + z * z), f[3] = {x / len, y / len, z / len}, h = sqrtf(f[0] * f[0] + f[2] * f[2]);
    const float r[3] = {h > 1e-3f ? f[2] / h : 1, 0, h > 1e-3f ? -f[0] / h : 0};
    const float u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
    FramePacket p = Packet(64, 64, 1);
    for (int k = 0; k < 3; ++k) { p.view[k * 4] = r[k]; p.view[k * 4 + 1] = u[k]; p.view[k * 4 + 2] = f[k]; }
    p.view[14] = -100;   // the triangle is behind the camera
    p.fog = {1, fog, 1000, 5000};
    p.sky = s;
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    if (alpha) *alpha = Ch(c, 3);
    if (depth) *depth = d;
    return {Ch(c, 0) / 255.0f, Ch(c, 1) / 255.0f, Ch(c, 2) / 255.0f};
}
static void test_sky_fills_pixels_without_geometry() {
    uint32_t alpha = 0; float depth = 0;
    SkySeen(SkyAt(12), kDayFog, 0, 0.5f, 1, &alpha, &depth);
    CHECK(alpha == 255 && depth == 1.0f);
    SkyState off = SkyAt(12); off.on = 0;
    SkySeen(off, kDayFog, 0, 0.5f, 1, &alpha, &depth);
    CHECK(alpha == 0);                               // caves: the game's own background stays
    FramePacket p = Packet(64, 64, 1);
    p.sky = SkyAt(12);
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) == 255 && Ch(c, 1) == 0 && d < 1);   // geometry is in front of it
}
static void test_sky_colours_follow_the_day() {
    const Rgb horizon = SkySeen(SkyAt(12), kDayFog, 1, 0.001f, 0.3f), zenith = SkySeen(SkyAt(12), kDayFog, 0.2f, 1, 0.1f);
    printf("  noon horizon %.2f %.2f %.2f zenith %.2f %.2f %.2f\n", horizon.r, horizon.g, horizon.b, zenith.r, zenith.g, zenith.b);
    const Rgb fog = {0x42 / 255.0f, 0x4C / 255.0f, 0x70 / 255.0f}, below = SkySeen(SkyAt(12), kDayFog, 1, -0.5f, 0.3f);
    CHECK(horizon.lum() > 1.15f * fog.lum() && horizon.lum() < 1.9f * fog.lum());   // far land stands out against it
    CHECK(fabsf(horizon.b / horizon.r - fog.b / fog.r) < 0.35f);                      // in the haze's own hue
    CHECK(fabsf(below.r - fog.r) < 0.02f && fabsf(below.g - fog.g) < 0.02f && fabsf(below.b - fog.b) < 0.02f);
    CHECK((zenith.b - zenith.r) / zenith.lum() > (horizon.b - horizon.r) / horizon.lum());
    const Rgb night = SkySeen(SkyAt(0), kNightFog, 0.7f, 0.7f, -0.2f);
    printf("  midnight %.3f\n", night.lum());
    CHECK(night.lum() > 0.02f && night.lum() < 0.09f);
    const Rgb sunSide = SkySeen(SkyAt(19), kDayFog, -0.5f, 0.12f, -0.85f), away = SkySeen(SkyAt(19), kDayFog, 0.5f, 0.12f, 0.85f);
    printf("  dusk sun side %.2f %.2f %.2f away %.2f %.2f %.2f\n", sunSide.r, sunSide.g, sunSide.b, away.r, away.g, away.b);
    CHECK(sunSide.r / sunSide.b > 1.3f * away.r / away.b);
    CHECK(away.r > away.g);                          // rosy, not green
    float last = -1, step = 0; int when = 0;         // no jump in brightness over the day
    for (int m = 0; m <= 24 * 12; ++m) {
        const float l = SkySeen(SkyAt(m / 12.0f), kDayFog, 0.6f, 0.8f, 0.2f).lum();
        if (last >= 0 && fabsf(l - last) > step) { step = fabsf(l - last); when = m; }
        last = l;
    }
    printf("  largest step in 5 minutes %.3f at %d:%02d\n", step, when / 12, when % 12 * 5);
    for (int m = when - 4; m <= when + 4; ++m) printf("  %d:%02d %.3f", m / 12, m % 12 * 5, SkySeen(SkyAt(m / 12.0f), kDayFog, 0.6f, 0.8f, 0.2f).lum());
    printf("\n");
    CHECK(step < 0.03f);
}
static void test_sun_and_moon_where_the_state_says() {
    const SkyState noon = SkyAt(12), night = SkyAt(0);
    const Rgb sun = SkySeen(noon, kDayFog, noon.sunDir[0], noon.sunDir[1], noon.sunDir[2]);
    CHECK(sun.r > 0.95f && sun.g > 0.9f);
    CHECK(SkySeen(noon, kDayFog, -noon.sunDir[0], noon.sunDir[1], noon.sunDir[2]).lum() < 0.6f);
    CHECK(SkySeen(night, kNightFog, night.moonDir[0], night.moonDir[1], night.moonDir[2]).lum() > 0.35f);
}
static float CloudCover(float rain, float at, float* change = nullptr) {
    int covered = 0, n = 0; float sum = 0;
    for (int i = 0; i < 16; ++i)
        for (int k = 0; k < 10; ++k, ++n) {
            const float a = i * 6.2831853f / 16, y = 0.35f + 0.06f * k, h = sqrtf(1 - y * y);
            SkyState with = SkyAt(12, rain, 1), without = SkyAt(12, rain, 0);
            with.cloudTime = without.cloudTime = at;
            const Rgb c = SkySeen(with, kDayFog, h * cosf(a), y, h * sinf(a)), s = SkySeen(without, kDayFog, h * cosf(a), y, h * sinf(a));
            if (fabsf(c.r - s.r) + fabsf(c.g - s.g) + fabsf(c.b - s.b) > (rain > 0 ? 0.03f : 0.06f)) ++covered;   // grey on grey
            if (change) { with.cloudTime += 1; sum += fabsf(SkySeen(with, kDayFog, h * cosf(a), y, h * sinf(a)).lum() - c.lum()); }
        }
    if (change) *change = sum / n;
    return (float)covered / n;
}
static void test_clouds_cover_the_sky_with_the_weather() {
    float change = 0;
    const float fair = CloudCover(0, 100, &change), fair2 = CloudCover(0, 5000), rain = CloudCover(1, 100);
    printf("  cover fair %.2f %.2f rain %.2f, change per second %.4f\n", fair, fair2, rain, change);
    CHECK(fair > 0.2f && fair < 0.75f && fair2 > 0.2f && fair2 < 0.75f && rain > 0.9f && change < 0.02f);
    CHECK(SkySeen(SkyAt(12, 1, 1), kDayFog, 0.3f, 0.9f, 0.2f).lum() < 0.45f);   // rain clouds are not bright
}
static void test_tonemap_applied_by_post() {
    FramePacket p = Packet(64, 64, 1);   // world 1 from test_triangle_world_renders: full red
    p.look = 1;
    p.exposure = 1.0f;
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    const float x[3] = {1, 0, 0};
    float want[3];
    TonemapRef(x, 1.0f, true, want);
    CHECK(Near(Ch(c, 0), (int)(want[0] * 255 + 0.5f), 1) && Ch(c, 1) == 0 && Ch(c, 3) == 255);
    printf("  centre %08X (want R %d)\n", c, (int)(want[0] * 255 + 0.5f));
    p.exposure = 2.0f;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) > (int)(want[0] * 255 + 0.5f));   // brighter exposure: brighter result
}

static void PutTexture(uint32_t id, uint32_t argb);
// Phase 1G rain: pixels that change within 50 ms (the clouds hardly do) in a level with one flat surface at a height.
static int RainPixels(const Targets& t, uint32_t seq, float height, float rain, float snow = 0, int* tallest = nullptr) {
    auto w = MakeWorld(seq, 10, 0xFF404040, 0);
    WorldVertex* v = (WorldVertex*)(w.data() + ((WorldHeader*)w.data())->vtxOffset);
    const float at[3][3] = {{-9000, height, -9000}, {0, height, 9000}, {9000, height, -9000}};
    for (int i = 0; i < 3; ++i) memcpy(v[i].pos, at[i], 12);
    if (height > 0) { uint32_t* ix = (uint32_t*)(w.data() + ((WorldHeader*)w.data())->idxOffset); ix[1] = 1; ix[2] = 2; }   // a ceiling faces down
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(256, 256, seq);
    p.proj[10] = 20000.0f / 19990.0f; p.proj[14] = -10 * p.proj[10];
    p.fog = {1, 0xFF505050, 3000, 9000};
    p.sky = SkyAt(12, rain, 1);
    p.sky.snow = snow;
    std::vector<uint32_t> px[2];
    for (int i = 0; i < 2; ++i) {
        p.sky.cloudTime = 100 + 0.05f * i;
        CHECK(g2r::RenderFrame(p));
        px[i] = ReadImage(t, 256, 256);
    }
    int changed = 0;
    for (size_t i = 0; i < px[0].size(); ++i) changed += abs((int)Ch(px[0][i], 1) - (int)Ch(px[1][i], 1)) > 5;
    if (tallest) {
        *tallest = 0;
        for (int x = 0; x < 256; ++x)
            for (int y = 0, run = 0; y < 256; ++y) {
                const size_t i = (size_t)y * 256 + x;
                run = abs((int)Ch(px[0][i], 1) - (int)Ch(px[1][i], 1)) > 5 ? run + 1 : 0;
                if (run > *tallest) *tallest = run;
            }
    }
    return changed;
}
static void test_snow_falls_in_flakes_not_streaks() {
    static Targets t = MakeTargets(75, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 75, 256, 256));
    int streak = 0, flake = 0;
    RainPixels(t, 75, -170, 0.3f, 0, &streak);
    const int snow = RainPixels(t, 76, -170, 0.3f, 1, &flake), roof = RainPixels(t, 77, 300, 1, 1);
    printf("  tallest: rain %d, snow %d; snow pixels %d, under a roof %d\n", streak, flake, snow, roof);
    CHECK(snow > 300 && flake < streak / 2 && roof < 20);
}
static void test_rain_falls_outside_and_not_under_a_roof() {
    static Targets t = MakeTargets(70, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 70, 256, 256));
    const int open = RainPixels(t, 70, -170, 1), light = RainPixels(t, 71, -170, 0.3f), dry = RainPixels(t, 72, -170, 0), roof = RainPixels(t, 73, 300, 1);
    printf("  pixels changed: open %d, light rain %d, dry %d, under a roof %d\n", open, light, dry, roof);
    CHECK(open > 1500 && light > open / 8 && light < open / 2 && dry < 20 && roof < 20);
}
// Rooms seen through the fog of heavy rain: the haze outside the door hides their dark.
static void test_far_rooms_in_rain_are_not_black() {
    auto w = MakeWorld(74, 10, 0xFFFFFFFF, 0);
    PutTexture(0x2003, 0xFF808080);
    ((WorldGroup*)(w.data() + ((WorldHeader*)w.data())->groupOffset))->lmTexId = 0x2003;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(256, 256, 74);
    p.fog = {1, 0xFF808080, 0, 10};
    uint32_t c[2] = {}; float d = 0;
    for (int i = 0; i < 2; ++i) {
        p.sky = SkyAt(12, (float)i, 0);
        CHECK(g2r::RenderFrame(p));
        CHECK(g2r::ReadBack(128, 128, &c[i], &d));
    }
    printf("  dry %08X rain %08X\n", c[0], c[1]);
    CHECK(Ch(c[0], 1) < 0x40 && Ch(c[1], 1) > 0x60);
}
static void test_vertex_colour_modulates() {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {0x1234, 1, 1, 1, G2TEX_BGRA8, 4};
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    const uint32_t white = 0xFFFFFFFF;
    memcpy(data + sizeof(r), &white, 4);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(4);
    g2r::ConsumeTextures(ring.data());
    CHECK(((TexRingHeader*)ring.data())->readPos == G2TexRecordSize(4));
    CHECK(g2r::HasTexture(0x1234));
    auto w = MakeWorld(2, 10, 0x80404040, 0x1234);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::RenderFrame(Packet(64, 64, 2)));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x40, 2) && Near(Ch(c, 1), 0x40, 2) && Near(Ch(c, 2), 0x40, 2) && Ch(c, 3) == 255);
    printf("  centre %08X\n", c);
}

static void test_fog_linear() {
    auto w = MakeWorld(3, 10, 0xFFFF0000, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 3);
    p.fog = {1, 0xFF0000FF, 0.0f, 20.0f};   // blue fog, the triangle halfway
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x80, 3) && Near(Ch(c, 1), 0, 1) && Near(Ch(c, 2), 0x80, 3));
    printf("  centre %08X\n", c);
}

static void test_generation_reopen() {
    Targets t = MakeTargets(2, 32, 16);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 2, 32, 16));
    CHECK(g2r::TargetWidth() == 32 && g2r::TargetHeight() == 16);
    auto w = MakeWorld(4, 10, 0xFF00FF00, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(32, 16, 4);
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(16, 8, &c, &d));
    CHECK(Ch(c, 1) == 255 && Ch(c, 3) == 255);
    CHECK(!g2r::ReadBack(40, 8, &c, &d));   // outside the new size
    p.worldSeq = 99;                         // a packet for a world not loaded: cleared only
    CHECK(g2r::RenderFrame(p));
    CHECK(g2r::ReadBack(16, 8, &c, &d));
    CHECK(Ch(c, 3) == 0 && d == 1.0f);
}

static void test_torn_world_is_not_loaded() {
    auto w = MakeWorld(5, 10, 0xFFFF0000, 0);
    ((WorldHeader*)w.data())->worldSeq = 0;   // being written
    CHECK(!g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::LoadedWorldSeq() == 4);        // the last good world stays
    ((WorldHeader*)w.data())->worldSeq = 5;
    ((WorldHeader*)w.data())->groupOffset = 1u << 30;   // offsets past the region: refused
    CHECK(!g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::LoadedWorldSeq() == 4);
}

// ---- Task 6: classic lighting
static void PutTexture(uint32_t id, uint32_t argb) {   // one 1x1 BGRA texture through the ring
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {id, 1, 1, 1, G2TEX_BGRA8, 4};
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), &argb, 4);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(4);
    g2r::ConsumeTextures(ring.data());
}
static void PutRecord(uint32_t id, uint32_t w, uint32_t h, uint32_t fmt, const void* texels, uint32_t bytes) {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {id, w, h, 1, fmt, bytes};
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), texels, bytes);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(bytes);
    g2r::ConsumeTextures(ring.data());
}
static void IdentityLut(FramePacket& p) {
    for (int s = 0; s < 2; ++s)
        for (uint32_t i = 0; i < 256; ++i) p.lightLut[s][i] = 0xFF000000u | (i << 16) | (i << 8) | i;
}

static Targets g_lightTargets;
static void test_lightmap_modulates() {
    g_lightTargets = MakeTargets(5, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 5, 64, 64));
    PutTexture(0x2001, 0xFFFFFFFF);   // white material texture
    PutTexture(0x2002, 0xFF808080);   // grey lightmap
    auto w = MakeWorld(10, 10, 0xFFFFFFFF, 0x2001);
    ((WorldGroup*)(w.data() + ((WorldHeader*)w.data())->groupOffset))->lmTexId = 0x2002;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 10);
    IdentityLut(p);
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x80, 2) && Near(Ch(c, 1), 0x80, 2) && Near(Ch(c, 2), 0x80, 2));
    printf("  centre %08X\n", c);
    p.fog = {1, 0xFFC8C8FF, 0.0f, 10.0f};   // indoors, fully fogged: dark, not the bright sky's colour (far doorways glowed)
    CHECK(g2r::RenderFrame(p));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    printf("  far room %08X\n", c);
    CHECK(Ch(c, 2) > 0x20 && Ch(c, 2) < 0x60 && Ch(c, 0) < Ch(c, 2));
    p.darkRooms = 1;                        // the camera is in a room itself
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(32, 32, &c, &d));
    CHECK((c & 0xFFFFFF) == 0);
}

static void test_alpha_test_material_cuts_out() {
    PutTexture(0x2003, 0x00FFFFFF);   // alpha 0 everywhere
    auto w = MakeWorld(11, 10, 0xFFFFFFFF, 0x2003);
    ((WorldMaterial*)(w.data() + ((WorldHeader*)w.data())->matOffset))->alphaMode = WORLD_ALPHA_TEST;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 11);
    IdentityLut(p);
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 3) == 0 && d == 1.0f);
}

// The engine alpha-tests world foliage with ALPHAREF 176 (GREATEREQUAL, session 9 log): texels below it are cut,
// not only those below one half.
static void test_alpha_test_uses_engine_reference() {
    PutTexture(0x2030, 0x9FFFFFFF);   // alpha 159: kept at 0.5, cut at 176
    auto w = MakeWorld(31, 10, 0xFFFFFFFF, 0x2030);
    ((WorldMaterial*)(w.data() + ((WorldHeader*)w.data())->matOffset))->alphaMode = WORLD_ALPHA_TEST;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 31);
    IdentityLut(p);
    p.alphaRef = 176;
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 3) == 0 && d == 1.0f);
}

// Final review: a new world drops the textures only the previous world used (each level change would otherwise
// take ~1100 more of the 8192 descriptor slots until the world renders untextured) and their slots are reused.
static void test_new_world_evicts_textures_it_does_not_use() {
    PutTexture(0x300C, 0xFFFFFFFF);
    auto a = MakeWorld(40, 10, 0xFFFFFFFF, 0x300C);
    CHECK(g2r::LoadWorld(a.data(), a.size()));
    CHECK(g2r::HasTexture(0x300C));
    PutTexture(0x3002, 0xFFFFFFFF);            // the next world's texture (the DLL sends them after publishing)
    const uint32_t before = g2r::TextureSlotsInUse();
    auto b = MakeWorld(41, 10, 0xFFFFFFFF, 0x3002);
    CHECK(g2r::LoadWorld(b.data(), b.size()));
    CHECK(!g2r::HasTexture(0x300C));           // only world 40 used it
    CHECK(g2r::HasTexture(0x3002));
    CHECK(g2r::TextureSlotsInUse() < before);
    PutTexture(0x300E, 0xFFFFFFFF);            // reuses the freed slot
    CHECK(g2r::TextureSlotsInUse() == before);
}

// A sea bed that slopes from 50 above the water in front of the camera to 13 m below it, and water at height 0.
static std::vector<uint8_t> MakeSea(uint32_t seq, uint32_t kind, float amp, uint32_t bed) {
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = seq;
    h.vtxCount = 4; h.idxCount = 6; h.matCount = 1; h.groupCount = 1;
    h.waterVtxCount = 4; h.waterIdxCount = 6; h.waterBodyCount = 1;
    uint64_t at = 256;
    auto take = [&](uint64_t bytes) { const uint64_t r = at; at += (bytes + 15) & ~15ull; return r; };
    h.vtxOffset = take(4 * sizeof(WorldVertex)); h.idxOffset = take(24); h.matOffset = take(sizeof(WorldMaterial)); h.groupOffset = take(sizeof(WorldGroup));
    h.waterVtxOffset = take(4 * sizeof(WaterVertex)); h.waterIdxOffset = take(24); h.waterBodyOffset = take(sizeof(WaterBody));
    std::vector<uint8_t> b((size_t)at, 0);
    memcpy(b.data(), &h, sizeof(h));
    WorldVertex* v = (WorldVertex*)(b.data() + h.vtxOffset);
    WaterVertex* w = (WaterVertex*)(b.data() + h.waterVtxOffset);
    const uint32_t ix[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 4; ++i) {
        const float x = i == 0 || i == 3 ? -9000.0f : 9000.0f, z = i < 2 ? 200.0f : 9200.0f;
        v[i].pos[0] = w[i].pos[0] = x; v[i].pos[2] = w[i].pos[2] = z;
        v[i].pos[1] = 50 - (z - 200) * 0.15f;
        v[i].nrm[1] = 0.995f; v[i].nrm[2] = 0.0995f;
        v[i].color = bed; w[i].color = 0xFFC0C0C0;
    }
    memcpy(b.data() + h.idxOffset, ix, 24);
    memcpy(b.data() + h.waterIdxOffset, ix, 24);
    WorldMaterial m = {0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0};
    memcpy(b.data() + h.matOffset, &m, sizeof(m));
    WorldGroup g = {0, 0, 0, 6};
    memcpy(b.data() + h.groupOffset, &g, sizeof(g));
    WaterBody wb = {};
    wb.indexCount = 6; wb.kind = kind; wb.waveAmp = amp;
    memcpy(b.data() + h.waterBodyOffset, &wb, sizeof(wb));
    return b;
}
// Two sheets of one waterfall side by side, 4 m wide and 6 m high in all, seen from -z; the left one is cut in half where the right one
// is not, and its texture starts anew. A pool lies at y = 20.
struct FallScene { std::vector<WaterVertex> v; std::vector<uint32_t> i; std::vector<WaterBody> b; };
static FallScene MakeFall(bool pool = true, float z = 1000, float skirt = -1e9f) {   // skirt: the game's collar of painted foam before it, from this height
    FallScene s;
    auto quad = [&](const float (&p)[4][3], const float (&uv)[4][2]) {
        const uint32_t at = (uint32_t)s.v.size();
        for (int k = 0; k < 4; ++k) s.v.push_back({{p[k][0], p[k][1], p[k][2]}, {uv[k][0], uv[k][1]}, 0xFFC0C0C0});
        for (uint32_t k : {0u, 2u, 1u, 0u, 3u, 2u}) s.i.push_back(at + k);   // wound as the level is
    };
    auto body = [&](uint32_t kind, uint32_t from, float level) {
        WaterBody b = {};
        b.kind = kind; b.firstIndex = from; b.indexCount = (uint32_t)s.i.size() - from; b.level = level;
        for (int k = 0; k < 3; ++k) { b.boundsMin[k] = 3e38f; b.boundsMax[k] = -3e38f; }
        for (uint32_t i = from; i < s.i.size(); ++i)
            for (int k = 0; k < 3; ++k) { b.boundsMin[k] = (std::min)(b.boundsMin[k], s.v[s.i[i]].pos[k]); b.boundsMax[k] = (std::max)(b.boundsMax[k], s.v[s.i[i]].pos[k]); }
        s.b.push_back(b);
    };
    auto sheet = [&](float x0, float x1, float y0, float y1, float u0) {   // v grows downwards, 0.1 a metre
        quad({{x0, y0, z}, {x0, y1, z}, {x1, y1, z}, {x1, y0, z}},
             {{u0 + x0 / 1000, -y0 / 1000}, {u0 + x0 / 1000, -y1 / 1000}, {u0 + x1 / 1000, -y1 / 1000}, {u0 + x1 / 1000, -y0 / 1000}});
    };
    sheet(-200, 0, 0, 300, 0); sheet(-200, 0, 300, 600, 3);
    body(WATER_FALL, 0, 300);
    const uint32_t second = (uint32_t)s.i.size();
    sheet(0, 200, 0, 600, 7.4f);
    body(WATER_FALL, second, 300);
    if (pool) {
        const uint32_t third = (uint32_t)s.i.size();
        quad({{-3000, 20, 0}, {-3000, 20, z + 50}, {3000, 20, z + 50}, {3000, 20, 0}}, {{0, 0}, {0, 1}, {1, 1}, {1, 0}});
        body(WATER_POND, third, 20);
    }
    if (skirt > -1e8f) {
        const uint32_t from = (uint32_t)s.i.size();
        quad({{-230, skirt, z - 60}, {-230, skirt + 150, z - 40}, {230, skirt + 150, z - 40}, {230, skirt, z - 60}}, {{0, 1}, {0, 0}, {2, 0}, {2, 1}});
        body(WATER_SPLASH, from, skirt);
    }
    return s;
}
static void test_falls_know_their_sides_and_their_pool() {
    const FallScene s = MakeFall();
    g2r::FallMesh m;
    g2r::BuildFalls(s.v.data(), s.i.data(), s.b.data(), (uint32_t)s.b.size(), &m);
    uint32_t sheets = 0, froth = 0;
    float area = 0;
    for (const g2r::FallPart& p : m.parts) {
        sheets += p.kind == g2r::FALL_SHEET; froth += p.kind == g2r::FALL_FROTH;
        for (uint32_t i = p.firstIndex; i < p.firstIndex + p.indexCount; i += 3) {
            const g2r::FallVertex* t[3] = {&m.v[m.idx[i]], &m.v[m.idx[i + 1]], &m.v[m.idx[i + 2]]};
            for (int k = 0; k < 3; ++k) {
                const g2r::FallVertex &a = *t[k], &b = *t[(k + 1) % 3];
                CHECK(sqrtf(powf(a.pos[0] - b.pos[0], 2) + powf(a.pos[1] - b.pos[1], 2) + powf(a.pos[2] - b.pos[2], 2)) <= 46 || p.kind == g2r::FALL_FROTH);
                for (int c = 0; c < 3; ++c) CHECK(a.pos[c] >= p.lo[c] && a.pos[c] <= p.hi[c]);
                if (p.kind != g2r::FALL_SHEET) continue;
                CHECK(a.nrm[2] < -0.99f);
                CHECK(fabsf(a.rim - (200 - fabsf(a.pos[0]))) < 2);         // not from the seam between them, nor from the lip or the foot
                CHECK(fabsf(a.drop - (600 - a.pos[1])) < 1);
                CHECK(fabsf((a.st[1] - b.st[1]) - (b.pos[1] - a.pos[1]) / 100) < 0.02f);
                CHECK(fabsf(fabsf(a.st[0] - b.st[0]) - fabsf(a.pos[0] - b.pos[0]) / 100) < 0.02f);
            }
            if (p.kind == g2r::FALL_SHEET)
                area += 0.5f * fabsf((t[1]->pos[0] - t[0]->pos[0]) * (t[2]->pos[1] - t[0]->pos[1]) - (t[2]->pos[0] - t[0]->pos[0]) * (t[1]->pos[1] - t[0]->pos[1]));
        }
    }
    CHECK(sheets >= 1 && froth == 1 && fabsf(area - 240000) < 100);
    float st[2][2] = {};   // no jump where the two textures meet
    for (const g2r::FallVertex& v : m.v) if (v.nrm[2] < -0.99f && fabsf(v.pos[0]) < 0.1f && fabsf(v.pos[1] - 300) < 60) {
        const float x = v.st[0], y = v.st[1] + v.pos[1] / 100;
        if (!st[1][0]) { st[0][0] = x; st[0][1] = y; st[1][0] = 1; }
        CHECK(fabsf(x - st[0][0]) < 0.05f && fabsf(y - st[0][1]) < 0.05f);
    }
    CHECK(m.bases.size() >= 4 && m.bases.size() <= 7);
    for (const g2r::FallBase& b : m.bases) CHECK(fabsf(b.pos[1] - 20) < 1 && fabsf(b.pos[2] - 1000) < 1 && fabsf(b.pos[0]) <= 200 && b.dir[1] < -0.99f);
    int behind = 0;
    for (const g2r::FallPart& p : m.parts) if (p.kind == g2r::FALL_FROTH)
        for (uint32_t i = p.firstIndex; i < p.firstIndex + p.indexCount; ++i) {
            const g2r::FallVertex& v = m.v[m.idx[i]];
            CHECK(v.pos[1] > 20 && v.pos[1] < 40 && v.rim < g2r::kFrothReach + 150);
            if (v.pos[2] > 1045 && fabsf(v.pos[0]) < 150) { ++behind; CHECK(v.rim > 130); }   // it drifts away in front, and does not gather behind
        }
    CHECK(behind > 0);
    FallScene stands = MakeFall();                      // its foot just touches the pool, as the game's do
    for (WaterVertex& v : stands.v) if (v.pos[1] == 20) v.pos[1] = 0;
    g2r::BuildFalls(stands.v.data(), stands.i.data(), stands.b.data(), (uint32_t)stands.b.size(), &m);
    CHECK(m.bases.size() >= 4 && m.bases.size() <= 7);
    for (const g2r::FallBase& b : m.bases) CHECK(fabsf(b.pos[1]) < 1);
    FallScene odd = MakeFall();                         // a texture hung upside down: the water still runs down
    for (WaterVertex& v : odd.v) v.uv[1] = -v.uv[1];
    g2r::BuildFalls(odd.v.data(), odd.i.data(), odd.b.data(), (uint32_t)odd.b.size(), &m);
    for (const g2r::FallPart& p : m.parts) if (p.kind == g2r::FALL_SHEET)
        for (uint32_t i = p.firstIndex; i + 1 < p.firstIndex + p.indexCount; ++i) {
            const g2r::FallVertex &a = m.v[m.idx[p.firstIndex]], &b = m.v[m.idx[i + 1]];
            CHECK(fabsf((b.st[1] - a.st[1]) - (a.pos[1] - b.pos[1]) / 100) < 0.05f);
        }
    const FallScene skirted = MakeFall(true, 1000, 0);  // the painted foam is not drawn: soft particles rise where it stands
    g2r::BuildFalls(skirted.v.data(), skirted.i.data(), skirted.b.data(), (uint32_t)skirted.b.size(), &m);
    for (const g2r::FallPart& p : m.parts) CHECK(p.kind == g2r::FALL_SHEET || p.kind == g2r::FALL_FROTH);
    for (const g2r::FallVertex& v : m.v) CHECK(fabsf(v.nrm[1]) < 0.05f && (v.pos[2] > 999 || v.pos[1] < 40));
    CHECK(m.bases.size() >= 5);
    for (const g2r::FallBase& b : m.bases) CHECK(b.force > 0.9f && b.force <= 1 && b.color == 0xFFC0C0C0);
    const FallScene ledge = MakeFall(true, 1000, 250);  // it falls on a rock on its way: mist there too
    g2r::BuildFalls(ledge.v.data(), ledge.i.data(), ledge.b.data(), (uint32_t)ledge.b.size(), &m);
    int high = 0;
    for (const g2r::FallBase& b : m.bases) if (fabsf(b.pos[1] - 250) < 1) { ++high; CHECK(b.dir[1] < -0.9f && b.force > 0.4f && b.force < 0.7f); }
    printf("  %d places on the ledge, %zu in all\n", high, m.bases.size());
    CHECK(high >= 4 && high <= 7);
    const FallScene dry = MakeFall(false);
    g2r::BuildFalls(dry.v.data(), dry.i.data(), dry.b.data(), (uint32_t)dry.b.size(), &m);
    CHECK(m.bases.empty() && !m.parts.empty());
    g2r::BuildFalls(s.v.data(), s.i.data(), s.b.data() + 2, 1, &m);
    CHECK(m.v.empty() && m.parts.empty());
}
// The same waterfall before a dark red wall, all of it in a level; the wall and the bed of the pool are the level's.
static std::vector<uint8_t> MakeFallWorld(uint32_t seq, bool fall = true, bool onlyFoam = false, uint32_t light = 0xFFC0C0C0) {
    FallScene s = onlyFoam ? MakeFall(false, 900, 0) : MakeFall(true, 900);
    if (onlyFoam) s.b.erase(s.b.begin(), s.b.begin() + 2);
    for (WaterVertex& v : s.v) v.color = light;
    if (!fall && !onlyFoam) s.b.erase(s.b.begin(), s.b.begin() + 2);
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = seq;
    h.vtxCount = 12; h.idxCount = 18; h.matCount = 2; h.groupCount = 2;
    h.waterVtxCount = (uint32_t)s.v.size(); h.waterIdxCount = (uint32_t)s.i.size(); h.waterBodyCount = (uint32_t)s.b.size();
    uint64_t at = 256;
    auto take = [&](uint64_t bytes) { const uint64_t r = at; at += (bytes + 15) & ~15ull; return r; };
    h.vtxOffset = take(12 * sizeof(WorldVertex)); h.idxOffset = take(72); h.matOffset = take(2 * sizeof(WorldMaterial)); h.groupOffset = take(2 * sizeof(WorldGroup));
    h.waterVtxOffset = take(s.v.size() * sizeof(WaterVertex)); h.waterIdxOffset = take(s.i.size() * 4); h.waterBodyOffset = take(s.b.size() * sizeof(WaterBody));
    std::vector<uint8_t> b((size_t)at, 0);
    memcpy(b.data(), &h, sizeof(h));
    WorldVertex* v = (WorldVertex*)(b.data() + h.vtxOffset);
    uint32_t* ix = (uint32_t*)(b.data() + h.idxOffset);
    const float q[3][4][3] = {{{-3000, -200, 1100}, {-3000, 2000, 1100}, {3000, 2000, 1100}, {3000, -200, 1100}},
                              {{-3000, -200, 0}, {-3000, -200, 1100}, {3000, -200, 1100}, {3000, -200, 0}},
                              {{-200, 0, 950}, {-200, 600, 950}, {200, 600, 950}, {200, 0, 950}}};   // the game's own solid sheet
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 4; ++i) {
            memcpy(v[k * 4 + i].pos, q[k][i], 12);
            v[k * 4 + i].nrm[1] = k == 1 ? 1.0f : 0.0f; v[k * 4 + i].nrm[2] = k == 1 ? 0.0f : -1.0f;
            v[k * 4 + i].color = k == 2 ? 0xFF00FF00 : 0xFF702020;
        }
        int n = 0;
        for (uint32_t i : {0u, 2u, 1u, 0u, 3u, 2u}) ix[k * 6 + n++] = k * 4 + i;
    }
    WorldMaterial m[2] = {{0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0}, {0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0}};
    m[1].fall = 1;
    memcpy(b.data() + h.matOffset, m, sizeof(m));
    const WorldGroup g[2] = {{0, 0, 0, 12}, {1, 0, 12, fall ? 6u : 0u}};
    memcpy(b.data() + h.groupOffset, g, sizeof(g));
    memcpy(b.data() + h.waterVtxOffset, s.v.data(), s.v.size() * sizeof(WaterVertex));
    memcpy(b.data() + h.waterIdxOffset, s.i.data(), s.i.size() * 4);
    memcpy(b.data() + h.waterBodyOffset, s.b.data(), s.b.size() * sizeof(WaterBody));
    return b;
}
static FramePacket FallPacket(uint32_t seq) {   // 3 m up, looking straight at it
    FramePacket p = Packet(256, 256, seq);
    p.view[13] = -300;
    p.water = 1;
    p.farPlane = 20000;
    p.proj[10] = 20000.0f / 19990; p.proj[14] = -10 * p.proj[10];
    return p;
}
static void test_waterfall_is_white_water_that_runs() {
    Targets t = MakeTargets(6404, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6404, 256, 256));
    auto w = MakeFallWorld(6404);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = FallPacket(6404);
    float d;
    p.water = 0;                                        // the original water: the level's own sheet
    uint32_t old = 0;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(128, 128, &old, &d));
    CHECK(Ch(old, 1) > 200 && Ch(old, 0) < 60);
    for (int rays = 0; rays <= (g2r::RtAvailable() ? 1 : 0); ++rays) {
        p.water = 1; p.rays = rays;
        p.sky.on = 1; p.sky.sunDir[0] = 0.2f; p.sky.sunDir[1] = 0.6f; p.sky.sunDir[2] = -0.77f;
        std::vector<uint32_t> pic[2];
        for (int k = 0; k < 2; ++k) {
            for (int f = 0; f < 3; ++f) CHECK(g2r::RenderFrame(p));
            for (int y = 40; y < 200; y += 4) for (int x = 40; x < 216; x += 4) { uint32_t c = 0; CHECK(g2r::ReadBack(x, y, &c, &d)); pic[k].push_back(c); }
            Sleep(150);
        }
        int white = 0, green = 0, moved = 0, broken = 0, at = 0, sides = 0, wall = 0;
        for (int y = 40; y < 200; y += 4) for (int x = 40; x < 216; x += 4, ++at) {
            const uint32_t c = pic[0][at];
            const bool inside = abs(x - 128) < 20 && y > 90 && y < 150;
            const bool pale = Ch(c, 1) > Ch(c, 0) * 0.6f && Ch(c, 2) > Ch(c, 0) * 0.6f;
            green += Ch(c, 1) > Ch(c, 2) + 60;
            broken += Ch(c, 3) != 255;
            if (inside) { white += pale; moved += abs((int)Ch(c, 1) - (int)Ch(pic[1][at], 1)) > 6; }
            if (abs(x - 128) < 27 && abs(x - 128) > 23 && y > 90 && y < 150) sides += pale ? 1 : 0;
            if (abs(x - 128) > 50 && y < 110) wall += pale;
        }
        printf("  rays %d: %d pale, %d moved, %d green, %d pale at its sides, %d on the wall\n", rays, white, moved, green, sides, wall);
        CHECK(white > 80 && moved > 40 && green == 0 && broken == 0 && (rays || wall == 0));   // by rays the wall is white, too
    }
}
static void test_mist_stands_at_the_foot_of_a_waterfall() {   // soft, and past the sides of the sheet
    Targets t = MakeTargets(6408, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6408, 256, 256));
    FramePacket p = FallPacket(6408);
    for (int rays = 0; rays <= (g2r::RtAvailable() ? 1 : 0); ++rays) {
        p.rays = rays;
        p.sky.on = 1; p.sky.sunDir[1] = 0.6f; p.sky.sunDir[2] = 0.8f;   // from behind the wall, or by rays all is white
        int low = 0, high = 0, of = 0, steps = 0, moved = 0;
        std::vector<uint32_t> bare, was;
        for (int k = 0; k < 4; ++k) {
            auto w = MakeFallWorld(6408 + (k > 0), k > 0);
            p.worldSeq = 6408 + (k > 0);
            if (k < 2) CHECK(g2r::LoadWorld(w.data(), w.size()));
            for (int f = 0; f < (k < 2 ? 3 : 1); ++f) CHECK(g2r::RenderFrame(p));
            size_t at = 0;
            std::vector<uint32_t> now;
            for (int y : {104, 110, 116, 158, 161, 164}) {
                int last = -1;
                for (int s : {-1, 1}) for (int x = 30; x < 36; ++x, ++at) {
                    uint32_t c = 0; float d;
                    CHECK(g2r::ReadBack(128 + s * x, y, &c, &d));
                    now.push_back(c);
                    if (!k) { bare.push_back(c); continue; }
                    const int more = (int)Ch(c, 1) - (int)Ch(bare[at], 1);
                    if (y < 120) high += abs(more) > 12; else { low += abs(more) > (rays ? 2 : 8); ++of; if (x > 30 && last >= 0) steps += abs((int)Ch(c, 1) - last) > 60; }
                    last = Ch(c, 1);
                    if (k > 1 && y > 120) moved += abs((int)Ch(c, 1) - (int)Ch(was[at], 1)) > 2;
                }
            }
            was.swap(now);
            Sleep(250);
        }
        printf("  bare %08X, with it %08X\n", bare[40], was[40]);
        printf("  rays %d: mist on %d of %d pixels beside the foot, %d higher up, %d hard steps, %d moved\n", rays, low, of, high, steps, moved);
        CHECK(low > of * (rays ? 0.3f : 0.7f) && steps < of / 10 && moved > of / 4 && (rays || high == 0));
    }
}
static void test_mist_is_as_dark_as_its_place() {       // a dark gorge without rays; and a level with painted foam but no pool or sheet
    Targets t = MakeTargets(6409, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6409, 256, 256));
    FramePacket p = FallPacket(6409);
    p.rays = 0; p.sky.on = 1; p.sky.sunDir[1] = 0.6f; p.sky.sunDir[2] = 0.8f;
    int green[3] = {};
    for (int k = 0; k < 3; ++k) {
        auto w = MakeFallWorld(6410 + k, k < 2, k == 2, k == 1 ? 0xFF181818 : 0xFFC0C0C0);
        p.worldSeq = 6410 + k;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        for (int f = 0; f < 3; ++f) CHECK(g2r::RenderFrame(p));
        for (int y : {158, 161, 164}) for (int s : {-1, 1}) for (int x = 24; x < 34; ++x) {
            uint32_t c = 0; float d;
            CHECK(g2r::ReadBack(128 + s * x, y, &c, &d));
            green[k] += (int)Ch(c, 1);
        }
    }
    printf("  mist, green: %d in the light, %d in the dark, %d over painted foam alone\n", green[0] / 60, green[1] / 60, green[2] / 60);
    CHECK(green[1] < green[0] * 0.8f);
    CHECK(green[2] > 60 * 36);                          // the wall has 32
}
static void test_diver_sees_no_end_of_a_waterfall() {   // the sheet goes 20 cm under the surface
    Targets t = MakeTargets(6407, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6407, 256, 256));
    FramePacket p = FallPacket(6407);
    p.view[13] = 100;                                   // 1.2 m under it
    p.sky.on = 0; p.fog = {}; p.fog.enabled = 1; p.fog.color = 0xFF204040; p.fog.start = 100; p.fog.end = 4000;
    p.sky.sunDir[1] = 0.8f; p.sky.sunDir[2] = -0.6f;
    uint32_t at[2][3] = {};
    float d;
    for (int k = 0; k < 2; ++k) {
        auto w = MakeFallWorld(6407 + k, k == 1);
        p.worldSeq = 6407 + k;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        for (int f = 0; f < 3; ++f) CHECK(g2r::RenderFrame(p));
        for (int i = 0; i < 3; ++i) CHECK(g2r::ReadBack(118 + i * 10, 128 - 14, &at[k][i], &d));   // 10 cm under the surface
    }
    printf("  under water, without and with a fall: %08X %08X, %08X %08X, %08X %08X\n", at[0][0], at[1][0], at[0][1], at[1][1], at[0][2], at[1][2]);
    for (int i = 0; i < 3; ++i) for (int c = 0; c < 3; ++c) CHECK(abs((int)Ch(at[0][i], c) - (int)Ch(at[1][i], c)) < 12);
}
static void test_pool_mirrors_its_waterfall() {
    Targets t = MakeTargets(6405, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6405, 256, 256));
    FramePacket p = FallPacket(6405);
    p.view[13] = -120;                                  // 1 m over the pool
    int pale[2] = {};
    for (int k = 0; k < 2; ++k) {
        auto w = MakeFallWorld(6405 + k, k == 1);
        p.worldSeq = 6405 + k;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        for (int f = 0; f < 3; ++f) CHECK(g2r::RenderFrame(p));
        float d;
        for (int y = 148; y < 184; y += 2) for (int x = 118; x < 138; x += 2) { uint32_t c = 0; CHECK(g2r::ReadBack(x, y, &c, &d)); pale[k] += (int)Ch(c, 2); }
    }
    printf("  blue in the pool: %d without the fall, %d with it\n", pale[0], pale[1]);
    CHECK(pale[1] > pale[0] * 1.05f);
}
static FramePacket SeaPacket(uint32_t seq) {   // 300 above the water, looking down at 30 degrees
    FramePacket p = Packet(128, 128, seq);
    const float s = 0.5f, c = 0.8660254f;
    p.view[5] = c; p.view[6] = -s; p.view[9] = s; p.view[10] = c;   // rows: x, y, z axes in view space
    p.view[13] = -300 * c; p.view[14] = 300 * s;
    p.water = 1;
    p.farPlane = 20000;
    p.proj[10] = 20000.0f / 19990; p.proj[14] = -10 * p.proj[10];
    return p;
}
static void test_water_covers_deep_ground_and_leaves_the_shore() {
    Targets t = MakeTargets(94, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 94, 128, 128));
    auto w = MakeSea(94, WATER_LAKE, 0, 0xFFFF2020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(94);
    uint32_t dry = 0, deep = 0, near1 = 0, off = 0; float d = 0;
    p.water = 0;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &off, &d));
    p.water = 1;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &deep, &d) && g2r::ReadBack(64, 75, &dry, &d));
    const float shown = d;
    CHECK(g2r::ReadBack(64, 54, &near1, &d));
    printf("  bed %08X, under deep water %08X, shallow %08X, dry %08X\n", off, deep, near1, dry);
    CHECK(Ch(off, 0) > 230 && Ch(deep, 0) < 170 && Ch(dry, 0) > 230 && Ch(dry, 3) == 255 && shown < 1);
}
static FramePacket Next(FramePacket p);
static void test_clearer_water_shows_more_of_its_bed() {   // user 2026-12-27
    Targets t = MakeTargets(94, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 94, 128, 128));
    auto w = MakeSea(94, WATER_LAKE, 0, 0xFFFF2020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(94);
    uint32_t c[4] = {}; float d;
    const float clear[4] = {0.4f, 1, 3, 0};
    for (int i = 0; i < 4; ++i) { p.waterClear = clear[i]; CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 52, &c[i], &d)); }
    printf("  red bed through water of clarity 0.4: %08X, 1: %08X, 3: %08X\n", c[0], c[1], c[2]);
    auto red = [&](int i) { return (int)Ch(c[i], 0) - (int)Ch(c[i], 2); };
    CHECK(red(1) > red(0) + 15 && red(2) > red(1) + 15 && c[3] == c[1]);
}
// Under water: what is farther away fades into the water's own colour, there is no hole where nothing solid is, and it is brighter above
static void test_view_under_water() {
    static Targets t = MakeTargets(6402, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6402, 128, 128));
    auto w = MakeSea(94, WATER_LAKE, 0, 0xFFFF2020);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WaterBody* b = (WaterBody*)(w.data() + h.waterBodyOffset);
    const uint32_t both[12] = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};   // as the level: the underside too
    h.waterIdxOffset = w.size(); h.waterIdxCount = b->indexCount = 12;
    ((WorldMaterial*)(w.data() + h.matOffset))->texId = 0x6014;
    b->boundsMin[0] = -9000; b->boundsMin[2] = 200; b->boundsMax[0] = 9000; b->boundsMax[2] = 9200;
    memcpy(w.data(), &h, sizeof(h));
    w.insert(w.end(), (const uint8_t*)both, (const uint8_t*)(both + 12));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6014, 0xFFFF2020);
    for (int run = 0; run < (g2r::RtAvailable() ? 3 : 1); ++run) {
        const int rays = run ? 2 : 0;
        FramePacket p = Packet(128, 128, 94);
        p.pureRays = run == 2;
        p.proj[10] = 20000.0f / 19990; p.proj[14] = -10 * p.proj[10];
        p.view[13] = 700; p.view[14] = -5600;                      // 7 m deep, the bed 0.6 m below and falling away to the front
        p.water = 1; p.rays = rays;
        p.sky = SkyAt(12); p.sky.on = 0;                           // as the game says it
        p.fog = {1, 0xFF204040, 100, 3000};
        uint32_t near_ = 0, far_ = 0, open = 0, up = 0, dry = 0; float d;
        for (int i = 0; i < 6; ++i) CHECK(g2r::RenderFrame(Next(p)));
        CHECK(g2r::ReadBack(64, 124, &near_, &d) && g2r::ReadBack(64, 82, &far_, &d) && g2r::ReadBack(64, 64, &open, &d) && g2r::ReadBack(64, 3, &up, &d));
        printf("  rays %d: bed near %08X, far %08X, nothing %08X, upwards %08X\n", rays, near_, far_, open, up);
        auto red = [](uint32_t c) { return (int)Ch(c, 0) - (int)Ch(c, 2); };
        CHECK(Ch(open, 3) == 255 && Ch(up, 3) == 255 && (open & 0xFFFFFF) != 0);
        int bed[2] = {}, n = 0;                                     // the light on the bed moves: single pixels swing by 70, their mean by 10
        for (int x = 12; x < 120; x += 6, ++n) for (int k = 0; k < 2; ++k) { uint32_t c = 0; CHECK(g2r::ReadBack(x, k ? 82 : 124, &c, &d)); bed[k] += red(c); }
        printf("  mean red of the bed: near %d, far %d\n", bed[0] / n, bed[1] / n);
        CHECK(bed[0] / n > bed[1] / n + 30 && abs(bed[1] / n - red(open)) < abs(bed[0] / n - red(open)));
        CHECK(Ch(up, 1) > Ch(open, 1) + 8);
        p.sky.on = 1; p.view[13] = -700;                           // above it all stays
        CHECK(g2r::RenderFrame(Next(p)) && g2r::ReadBack(64, 3, &dry, &d));
        uint32_t sea = 0, bare = 0;
        CHECK(g2r::ReadBack(64, 100, &sea, &d));
        FramePacket q = p;
        q.water = 0;
        CHECK(g2r::RenderFrame(Next(q)) && g2r::ReadBack(64, 3, &up, &d) && g2r::ReadBack(64, 100, &bare, &d));
        printf("  above: water %08X, without %08X\n", sea, bare);
        CHECK(dry == up && sea != bare && (sea & 0xFFFFFF) != 0);
    }
}
static void test_surface_above_a_diver_in_a_falling_river() {
    auto w = MakeSea(95, WATER_RIVER, 0, 0xFF808080);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WaterVertex* v = (WaterVertex*)(w.data() + h.waterVtxOffset);
    v[2].pos[1] = v[3].pos[1] = -900;                              // 0 at z 200, 9 m lower at z 9200
    WaterBody* b = (WaterBody*)(w.data() + h.waterBodyOffset);
    b->level = -450; b->boundsMin[0] = -9000; b->boundsMin[1] = -900; b->boundsMin[2] = 200; b->boundsMax[0] = 9000; b->boundsMax[2] = 9200;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const float high[3] = {100, -190, 1200}, low[3] = {100, -900, 8200}, out[3] = {100, -900, 20000}, over[3] = {100, 400, 1200};
    CHECK(fabsf(g2r::WaterAbove(high) + 100) < 1 && fabsf(g2r::WaterAbove(low) + 800) < 1);
    CHECK(g2r::WaterAbove(out) == -700 && g2r::WaterAbove(over) == 600);   // none there: 2 m above
}
static void test_the_game_gets_the_waters_depth() {   // what the game still draws under the surface must not show on top of it
    Targets t = MakeTargets(94, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 94, 128, 128));
    auto w = MakeSea(94, WATER_LAKE, 0, 0xFF808080);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(94);
    uint32_t c; float bed = 0, water = 0, dry = 0, dryWith = 1;
    p.water = 0;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &c, &bed) && g2r::ReadBack(64, 75, &c, &dry));
    p.water = 1;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &c, &water) && g2r::ReadBack(64, 75, &c, &dryWith));
    const float y = (1 - 2 * 46.5f / 128) / p.proj[5];                 // the pixel's ray, 30 degrees down
    const float z = 300 / (0.5f - 0.8660254f * y);                     // where it meets the water, 300 below
    printf("  depth: bed %.6f, with water %.6f (expected %.6f), dry %.6f %.6f\n", bed, water, p.proj[10] + p.proj[14] / z, dry, dryWith);
    CHECK(water < bed && fabsf(water - (p.proj[10] + p.proj[14] / z)) < 1e-4f && fabsf(dry - dryWith) < 1e-6f);
}
static void test_water_seen_from_above_hides_its_underside() {   // the level has both, in one plane, the underside dark
    auto w = MakeSea(100, WATER_LAKE, 0, 0xFFFFFFFF);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    uint32_t* ix = (uint32_t*)(w.data() + h.waterIdxOffset);
    const uint32_t under[6] = {0, 2, 1, 0, 3, 2};
    memcpy(ix, under, 24);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    uint32_t with = 0, without = 1; float d = 0;
    FramePacket p = SeaPacket(100);
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &with, &d));
    p.water = 0;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &without, &d));
    CHECK(with == without);
}
static void test_water_has_no_broken_pixels_in_any_light() {   // not a number shows as black or white specks
    static Targets t = MakeTargets(6403, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6403, 128, 128));
    const uint32_t kinds[4] = {WATER_SEA, WATER_LAKE, WATER_RIVER, WATER_POND};
    for (int k = 0; k < 4; ++k) {
        auto w = MakeSea(95 + k, kinds[k], kinds[k] == WATER_SEA ? 30.0f : 0, 0xFF808080);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        for (int hour = 0; hour < 3; ++hour) {
            FramePacket p = SeaPacket(95 + k);
            p.sky.on = hour < 2; p.sky.sunDir[1] = hour ? -1.0f : 0.6f; p.sky.sunDir[2] = hour ? 0 : 0.8f; p.sky.moonDir[1] = hour ? 0.7f : -1; p.sky.moonDir[2] = 0.7f;
            p.sky.rain = hour == 1 ? 1.0f : 0; p.sky.clouds = 1; p.sky.time = hour * 0.5f;
            p.fog = {}; p.fog.enabled = 1; p.fog.color = 0x8090A0; p.fog.start = 4000; p.fog.end = 9000;
            for (int pure = 0; pure <= (g2r::RtAvailable() ? 1 : 0); ++pure) {   // 1: rays, and only what they find
            if (pure) { p.rays = 2; p.pureRays = 1; for (int i = 0; i < 4; ++i) g2r::RenderFrame(Next(p)); }
            CHECK(g2r::RenderFrame(Next(p)));
            int odd = 0;
            for (uint32_t y = 36; y < 92; y += 8) for (uint32_t x = 3; x < 128; x += 23) { uint32_t c; float d; g2r::ReadBack(x, y, &c, &d); odd += (c & 0xFFFFFF) == 0; }
            if (odd) printf("  kind %u light %d pure %d: %d black\n", kinds[k], hour, pure, odd);
            CHECK(odd == 0);
            }
        }
    }
}
static void test_shore_points_and_occasional_bursts() {
    auto w = MakeSea(99, WATER_SEA, 30, 0xFF808080);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    std::vector<g2r::ShorePoint> s;
    auto find = [&] { g2r::FindShore((WaterVertex*)(w.data() + h.waterVtxOffset), 4, (uint32_t*)(w.data() + h.waterIdxOffset), (WaterBody*)(w.data() + h.waterBodyOffset), 1,
                                     (WorldVertex*)(w.data() + h.vtxOffset), 4, (uint32_t*)(w.data() + h.idxOffset), 6, &s); };
    find();
    CHECK(s.size() > 100 && s.size() < 130);          // 180 m of shore
    for (auto& p : s) if (!(fabsf(p.pos[2] - 533.3f) < 1 && p.dir[1] > 0.99f && p.steep < 0.2f)) { CHECK(false); break; }
    const float cam[3] = {0, 200, 0}, away[3] = {0, 200, -90000};
    g2r::SprayBurst b[g2r::kMaxBursts];
    uint32_t onBeach = 0;
    for (int i = 0; i < 600; ++i) onBeach += g2r::ShoreBursts(s, cam, i * 0.1, b, g2r::kMaxBursts);
    CHECK(onBeach == 0);
    for (auto& p : s) p.steep = 1;                      // a cliff
    int most = 0, sum = 0;
    for (int i = 0; i < 600; ++i) { const int n = (int)g2r::ShoreBursts(s, cam, i * 0.1, b, g2r::kMaxBursts); sum += n; most = n > most ? n : most; }
    printf("  %zu points, %.1f bursts in the air on average, at most %d\n", s.size(), sum / 600.0, most);
    CHECK(sum > 600 && most < 60 && g2r::ShoreBursts(s, away, 5, b, g2r::kMaxBursts) == 0);
    bool together = false;                              // one wave throws spray along a stretch of shore
    for (int i = 0; i < 600 && !together; ++i) {
        const int n = (int)g2r::ShoreBursts(s, cam, i * 0.1, b, g2r::kMaxBursts);
        for (int k = 0; k + 2 < n; ++k) together |= fabsf(b[k].pos[0] - b[k + 2].pos[0]) < 310 && fabsf(b[k].age - b[k + 2].age) < 0.4f;
    }
    CHECK(together);
    ((WaterBody*)(w.data() + h.waterBodyOffset))->kind = WATER_LAKE;
    find();
    CHECK(s.empty());
}
static void test_light_grid_finds_each_light() {
    const float cam[3] = {53000, 100, -21000};
    WorldLight l[3] = {{{53100, 0, -21000}, 500, {1, 1, 1}, 1}, {{53100, 0, -21000}, 10, {1, 1, 1}, 2}, {{99000, 0, 99000}, 500, {1, 1, 1}, 3}};   // the last: off the grid
    std::vector<uint32_t> w(g2r::kLightWords);
    const uint32_t used = g2r::BuildLightGrid(l, 3, cam, w.data());
    CHECK(used >= g2r::kLightListAt && used <= g2r::kLightWords && w[3] == 3);
    float o[3]; memcpy(o, w.data(), 12);
    auto at = [&](float x, float z) {   // the lights of the cell there, as a bit mask
        const int cx = (int)floorf((x - o[0]) / o[2]), cz = (int)floorf((z - o[1]) / o[2]);
        if (cx < 0 || cz < 0 || cx >= (int)g2r::kLightCells || cz >= (int)g2r::kLightCells) return -1;
        const uint32_t c = w[g2r::kLightHead + cz * g2r::kLightCells + cx];
        int m = 0;
        for (uint32_t i = 0; i < (c & 255); ++i) m |= 1 << w[g2r::kLightListAt + (c >> 8) + i];
        return m;
    };
    CHECK((at(53100, -21000) & 3) == 3 && (at(53590, -21000) & 1) == 1 && (at(53100, -21490) & 1) == 1);
    CHECK(at(53000 + 5000, -21000) == 0 && at(53000 + 17000, -21000) >= 0 && at(53000 - 17000, -21000) >= 0);
}
static void test_lamp_lights_the_level_around_it() {
    auto w = MakeWorld(17, 100, 0xFF202020, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    WorldLight* l = (WorldLight*)G2SlotLights(slot.data());
    l[0] = {{0, 0, 80}, 60, {0.8f, 0.4f, 0}, 1};   // 20 in front of the wall
    FramePacket p = Packet(64, 64, 17);
    uint32_t dark = 0, lit = 0, edge = 0, behind = 0; float d = 0;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, nullptr, slot.data()) && g2r::ReadBack(32, 32, &dark, &d));
    p.lightCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, nullptr, slot.data()) && g2r::ReadBack(32, 32, &lit, &d) && g2r::ReadBack(32, 45, &edge, &d));
    l[0].pos[2] = 120;                             // behind the wall: its front stays dark
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, nullptr, slot.data()) && g2r::ReadBack(32, 32, &behind, &d));
    printf("  dark %08X lit %08X towards the edge %08X from behind %08X\n", dark, lit, edge, behind);
    CHECK(Near(Ch(dark, 0), 0x20, 1) && Ch(lit, 0) > 0x60 && Ch(lit, 0) > Ch(lit, 1) + 0x10 && Near(Ch(lit, 2), 0x20, 1));
    CHECK(Ch(edge, 0) < Ch(lit, 0) - 8 && behind == dark);
}
static void test_level_polygon_hides_its_back() {   // waterfalls are modelled twice, back to back, with different light
    auto w = MakeWorld(15, 10, 0xFF404040, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    uint32_t front = 0, back = 0; float d = 0;
    CHECK(g2r::RenderFrame(Packet(64, 64, 15)) && g2r::ReadBack(32, 32, &front, &d));
    uint32_t* ix = (uint32_t*)(w.data() + ((WorldHeader*)w.data())->idxOffset);
    ix[1] = 1; ix[2] = 2;
    ((WorldHeader*)w.data())->worldSeq = 16;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::RenderFrame(Packet(64, 64, 16)) && g2r::ReadBack(32, 32, &back, &d));
    CHECK(Near(Ch(front, 0), 0x40, 2) && Ch(front, 3) == 255);
    CHECK(d == 1.0f);   // nothing there
}

static void test_light_lut_maps_vertex_intensity() {
    PutTexture(0x2004, 0xFFFFFFFF);
    auto w = MakeWorld(12, 10, 0xFF404040, 0x2004);   // lightStat intensity 0x40
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 12);
    IdentityLut(p);
    p.lightLut[0][0x40] = 0xFFFF8000;                 // the day's colour for intensity 0x40 (vertex-lit)
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0xFF, 1) && Near(Ch(c, 1), 0x80, 2) && Near(Ch(c, 2), 0x00, 1));
    printf("  centre %08X\n", c);
}

static void test_sunless_vertex_light_skips_the_day_table() {   // alpha 0: a constant light (stained-glass windows)
    auto w = MakeWorld(14, 10, 0x00404040, 0x2004);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 14);
    IdentityLut(p);
    p.lightLut[0][0x40] = 0xFF101020;
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x40, 2) && Near(Ch(c, 2), 0x40, 2));
}

static void test_texop_modulate2x() {
    auto w = MakeWorld(13, 10, 0xFF404040, 0x2004);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 13);
    IdentityLut(p);
    p.texOp[0][0] = 5;   // D3DTOP_MODULATE2X on stage 0 of vertex-lit world draws
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x80, 2) && Near(Ch(c, 1), 0x80, 2));
    printf("  centre %08X\n", c);
}

// Lightmapped polygons as the engine sets them up (session 4 log): stage 0 = lightmap (coords 1) ADD diffuse,
// stage 1 = material texture (coords 0) MODULATE current: texture * (lightmap + vertex light).
static void test_lightmapped_stages_add_lightmap_and_vertex_light() {
    PutTexture(0x2020, 0xFFFFFFFF);   // material: white
    PutTexture(0x2021, 0xFF404040);   // lightmap: 0.25
    auto w = MakeWorld(30, 10, 0xFF404040, 0x2020);   // vertex light 0.25
    ((WorldGroup*)(w.data() + ((WorldHeader*)w.data())->groupOffset))->lmTexId = 0x2021;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 30);
    IdentityLut(p);
    p.texOp[1][0] = 7; p.texSrc[1][0] = 2;   // D3DTOP_ADD, lightmap
    p.texOp[1][1] = 4; p.texSrc[1][1] = 1;   // D3DTOP_MODULATE, material
    CHECK(g2r::RenderFrame(p));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Near(Ch(c, 0), 0x80, 2) && Near(Ch(c, 1), 0x80, 2) && Near(Ch(c, 2), 0x80, 2));
    printf("  centre %08X\n", c);
}

// Foliage: the texture's own texels decide the cut-out, whatever the material's flag says (session 3: tree cards
// drew their transparent texels black).
static bool CutsOut(uint32_t texId, uint32_t worldSeq) {
    auto w = MakeWorld(worldSeq, 10, 0xFFFFFFFF, texId);   // material flagged opaque
    if (!g2r::LoadWorld(w.data(), w.size())) return false;
    FramePacket p = Packet(64, 64, worldSeq);
    IdentityLut(p);
    if (!g2r::RenderFrame(p)) return false;
    uint32_t c = 0; float d = 0;
    if (!g2r::ReadBack(32, 32, &c, &d)) return false;
    return Ch(c, 3) == 0 && d == 1.0f;
}
static void test_transparent_texels_cut_out_without_material_flag() {
    PutTexture(0x2010, 0x00000000);                    // BGRA, alpha 0
    CHECK(CutsOut(0x2010, 20));
    const uint8_t bc1[8] = {0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};   // c0 <= c1: index 3 = transparent
    PutRecord(0x2011, 4, 4, G2TEX_BC1, bc1, 8);
    CHECK(CutsOut(0x2011, 21));
    const uint8_t bc1Opaque[8] = {0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF};   // c0 > c1: 4 colours, opaque
    PutRecord(0x2012, 4, 4, G2TEX_BC1, bc1Opaque, 8);
    CHECK(!CutsOut(0x2012, 22));
    PutTexture(0x2013, 0xFF000000);                    // opaque black stays drawn
    CHECK(!CutsOut(0x2013, 23));
}

// ---- Phase 1C Task 2: meshes through the mesh ring
// A one-quad mesh (2 triangles, 4 vertices, 100x100 at z = 0 in object space) with one submesh of texture texId.
static std::vector<uint8_t> MeshPayload(uint32_t texId, uint32_t alphaMode, MeshRecord* r, uint32_t id, uint32_t worldSeq) {
    MeshVertex v[4] = {};
    const float p[4][2] = {{-50, -50}, {-50, 50}, {50, 50}, {50, -50}};
    for (int i = 0; i < 4; ++i) { v[i].pos[0] = p[i][0]; v[i].pos[1] = p[i][1]; v[i].nrm[2] = -1; v[i].uv[0] = (float)(i >= 2); v[i].uv[1] = (float)(i == 1 || i == 2); }
    const bool flip = alphaMode == WORLD_BLEND;            // the engine's front faces run counter-clockwise on screen
    const uint32_t ix[6] = {0, flip ? 2u : 1u, flip ? 1u : 2u, 0, flip ? 3u : 2u, flip ? 2u : 3u};
    const MeshSub sub = {texId, alphaMode, 0, 6, 0.25f};   // opacity: only for WORLD_BLEND
    std::vector<uint8_t> b(sizeof(v) + sizeof(ix) + sizeof(sub));
    memcpy(b.data(), v, sizeof(v));
    memcpy(b.data() + sizeof(v), ix, sizeof(ix));
    memcpy(b.data() + sizeof(v) + sizeof(ix), &sub, sizeof(sub));
    *r = {id, worldSeq, 4, 6, 1, (uint32_t)b.size(), MESH_STATIC, 0};
    return b;
}
static void PutMesh(uint32_t id, uint32_t worldSeq, uint32_t texId, uint32_t alphaMode = WORLD_OPAQUE, float scale = 1) {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    MeshRecord r;
    auto pay = MeshPayload(texId, alphaMode, &r, id, worldSeq);
    for (int i = 0; i < 4; ++i) for (float& c : ((MeshVertex*)pay.data())[i].pos) c *= scale;
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
    CHECK(((TexRingHeader*)ring.data())->readPos == G2MeshRecordSize(r.bytes));
}

static void test_mesh_ring_loads_mesh() {
    auto a = MakeWorld(50, 10, 0xFFFFFFFF, 0x300C);
    CHECK(g2r::LoadWorld(a.data(), a.size()));
    PutTexture(0x500C, 0xFFFFFFFF);
    PutMesh(0x7001, 50, 0x500C);
    CHECK(g2r::HasMesh(0x7001));
    CHECK(!g2r::HasMesh(0x7002));
    PutTexture(0x5002, 0xFFFFFFFF);
    PutMesh(0x7002, 51, 0x5002);                // the next world's mesh arrives before that world is loaded
    auto b = MakeWorld(51, 10, 0xFFFFFFFF, 0x300C);
    CHECK(g2r::LoadWorld(b.data(), b.size()));
    CHECK(!g2r::HasMesh(0x7001));               // world 50's mesh is gone
    CHECK(g2r::HasMesh(0x7002));
    CHECK(!g2r::HasTexture(0x500C));            // only world 50's mesh used it
    CHECK(g2r::HasTexture(0x5002));             // world 51's mesh uses it
}

// ---- Phase 1C Task 4: vob instances
static float DepthAt(float z) { return (z * kFar / (kFar - kNear) - kNear * kFar / (kFar - kNear)) / z; }
// The quad mesh (+-50 in x/y, normal -z) at (0, 0, z): with the test camera it covers the centre of the screen.
static VobInstance InstanceAt(uint32_t meshId, float z, uint32_t ambient) {
    VobInstance in = {};
    in.meshId = meshId;
    in.ambient = ambient;
    in.world[0] = in.world[5] = in.world[10] = in.world[15] = 1;
    in.world[14] = z;
    return in;
}
static FramePacket VobPacket(uint32_t seq, uint32_t n) {
    FramePacket p = Packet(64, 64, seq);
    IdentityLut(p);
    p.instanceCount = n;
    return p;
}

static void test_vob_instance_drawn_at_world_matrix() {
    PutTexture(0x6001, 0xFFFFFFFF);
    auto w = MakeWorld(60, 90, 0xFF0000FF, 0);   // world behind the vob
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0x8001, 60, 0x6001);
    VobInstance in = InstanceAt(0x8001, 80, 0xFFFFFFFF);   // full ambient: white
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) == 255 && Ch(c, 1) == 255 && Ch(c, 2) == 255 && Ch(c, 3) == 255);
    CHECK(fabsf(d - DepthAt(80)) < 1e-5f);
    printf("  centre %08X depth %.6f (want %.6f)\n", c, d, DepthAt(80));
    CHECK(g2r::ReadBack(32, 4, &c, &d));          // above the quad (it ends at y = 50/80 of the half height)
    CHECK(fabsf(d - DepthAt(80)) > 1e-4f);
    in.world[12] = 1000;                           // moved far off to the side: not on screen
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(d - DepthAt(90)) < 1e-5f);         // the world triangle
    in = InstanceAt(0x8999, 80, 0xFFFFFFFF);       // a mesh g2render does not have: skipped
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(d - DepthAt(90)) < 1e-5f);
}

// ---- Phase 4B: detailed models
static void PutNamedMesh(uint32_t id, uint32_t worldSeq, uint32_t texId, const char* name, uint32_t kind = MESH_STATIC) {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    MeshRecord r;
    auto pay = MeshPayload(texId, WORLD_OPAQUE, &r, id, worldSeq);
    strcpy_s(r.name, name);
    r.kind = kind;
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
}
static void test_hd_pick_is_continuous() {
    const std::vector<float> until = {1200, 3500, 9000, 1e9f};
    std::vector<float> was;
    float jump = 0;
    bool whole = true;
    for (int d = 0; d < 20000; ++d) {
        const g2r::HdPick k = g2r::HdPickLod(until, (float)d);
        std::vector<float> now(4, 0.0f);
        now[k.lod] += k.in;
        if (k.other >= 0) now[k.other] += 1 - k.in; else whole = whole && k.in == 1;
        for (int i = 0; i < 4 && !was.empty(); ++i) jump = (std::max)(jump, fabsf(now[i] - was[i]));
        was = now;
    }
    CHECK(whole && jump < 0.02f);
    CHECK(g2r::HdPickLod({1000, 1e9f}, 800).other == 1);   // the last quarter: slow enough not to be noticed
    CHECK(g2r::HdPickLod(until, 100).lod == 0 && g2r::HdPickLod(until, 19999).lod == 3 && g2r::HdPickLod({1e9f}, 5).lod == 0);
}
// ---- finding the level's firs. A made-up one: 32 needle triangles around a trunk of 8, 1000 high, 500 wide
static g2r::HdModel MadeFir(const char* name, float high, float wide, uint32_t seed, uint32_t foliage = WORLD_NEEDLES) {
    g2r::HdModel m;
    m.name = name;
    m.foliage = foliage; m.foliageTris = 32;
    srand(seed);
    auto rnd = [] { return rand() / (float)RAND_MAX; };
    for (int t = 0; t < 40; ++t) {
        const float a = t * 2.4f, y = t < 32 ? 100 + (high - 100) * t / 31.0f : high * 0.7f * (t - 32) / 8, r = t < 32 ? wide / 2 * (1 - 0.9f * t / 31) : 12;
        const float c[3] = {cosf(a) * r, y, sinf(a) * r};
        for (int k = 0; k < 3; ++k) {
            const float in = t < 32 ? (k == 0 ? 1.0f : 0.3f) : 1, turn = k == 2 ? 0.5f : k == 1 ? -0.5f : 0;
            const float v[5] = {c[0] * in * cosf(turn) - c[2] * in * sinf(turn), k == 0 ? y : (std::max)(0.0f, y - 40), c[0] * in * sinf(turn) + c[2] * in * cosf(turn), rnd(), rnd()};
            m.orig.insert(m.orig.end(), v, v + 5);
        }
    }
    return m;
}
static void Plant(std::vector<g2r::TreeTri>* to, const g2r::HdModel& m, float yaw, float size, float x, float y, float z, uint32_t tree, float squeeze = 1, bool otherUv = false) {
    for (size_t t = 0; t < m.orig.size() / 15; ++t) {
        g2r::TreeTri q = {};
        for (int k = 0; k < 3; ++k) {
            const float* v = &m.orig[t * 15 + k * 5];
            q.pos[k][0] = (v[0] * cosf(yaw) + v[2] * sinf(yaw)) * size * squeeze + x;
            q.pos[k][1] = v[1] * size + y;
            q.pos[k][2] = (v[2] * cosf(yaw) - v[0] * sinf(yaw)) * size * squeeze + z;
            q.uv[k][0] = v[3] + 2 + (otherUv ? 0.37f * k : 0); q.uv[k][1] = v[4] - 1;   // whole turns of the texture do not matter
        }
        q.first = (uint32_t)to->size() * 3; q.tree = tree; q.color = 0xFF204060; q.part = t < 32 ? m.foliage : WORLD_BARK;
        to->push_back(q);
    }
}
static const std::atomic<bool> g_go{false};
static float Off(const g2r::FoundTree& t, float x, float y, float z) { return sqrtf(powf(t.world[12] - x, 2) + powf(t.world[13] - y, 2) + powf(t.world[14] - z, 2)); }
static size_t Gone(const g2r::TreeMatch& m) { size_t n = 0; for (uint8_t g : m.gone) n += g; return n; }
static void test_match_turned_and_scaled() {
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1), b = MadeFir("B", 2000, 600, 2);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, b, 1.2217f, 1.3f, 5000, -300, 70000, 7);
    const auto m = g2r::MatchTrees(tris, {&a, &b}, g_go);
    CHECK(m.trees.size() == 1 && Gone(m) == 40);
    if (m.trees.size() != 1) return;
    const g2r::FoundTree& t = m.trees[0];
    const float size = sqrtf(t.world[0] * t.world[0] + t.world[1] * t.world[1] + t.world[2] * t.world[2]);
    CHECK(t.model == 1 && t.exact && t.tree == 7 && Off(t, 5000, -300, 70000) < 2 && fabsf(size - 1.3f) < 0.013f);
    CHECK(fabsf(t.world[0] / size - cosf(1.2217f)) < 0.01f && t.color == 0xFF204060 && t.minY == 0 && fabsf(t.maxY - 2000) < 1);
}
static void test_match_two_touching() {   // one WorldTree for both
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, a, 0.4f, 1, 0, 0, 0, 3);
    Plant(&tris, a, 2.0f, 0.8f, 260, 20, 100, 3);
    const auto m = g2r::MatchTrees(tris, {&a}, g_go);
    CHECK(m.trees.size() == 2 && Gone(m) == 80);
    if (m.trees.size() == 2) CHECK((std::min)(Off(m.trees[0], 0, 0, 0), Off(m.trees[1], 0, 0, 0)) < 2 && (std::min)(Off(m.trees[0], 260, 20, 100), Off(m.trees[1], 260, 20, 100)) < 2);
}
static void test_firs_that_touch() {   // the level counts the lower branches of the second as the first's
    const g2r::HdModel fir = MadeFir("FIR", 1000, 500, 1);
    g2r::HdModel pine = MadeFir("PINE", 1000, 500, 2);
    for (size_t i = 0; i < 32 * 15; i += 5) pine.orig[i + 1] = 600 + 0.4f * pine.orig[i + 1];
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, fir, 1, 1, 0, 0, 0, 4, 0.95f, true);
    Plant(&tris, fir, 2, 1, 450, 30, 0, 5, 0.95f, true);
    for (int i = 40; i < 56; ++i) tris[i].tree = 4;
    const auto m = g2r::MatchTrees(tris, {&pine, &fir}, g_go);
    CHECK(m.trees.size() == 2 && Gone(m) == 80);
    for (const g2r::FoundTree& t : m.trees) {
        const float high = t.world[5], wide = sqrtf(t.world[0] * t.world[0] + t.world[2] * t.world[2]);
        printf("  model %d of tree %u, %.2f high, %.2f wide\n", t.model, t.tree, high, wide);
        CHECK(t.model == 1 && fabsf(high - 1) < 0.1f && fabsf(wide - 0.95f) < 0.15f && t.tree == (t.world[12] < 200 ? 4u : 5u));
    }
}
static void test_unmatched_fir_stays_a_fir() {   // a pine as high and wide, but bare below, is no stand-in
    const g2r::HdModel fir = MadeFir("FIR", 1000, 500, 1);
    g2r::HdModel pine = MadeFir("PINE", 1000, 500, 2);
    for (size_t i = 0; i < 32 * 15; i += 5) pine.orig[i + 1] = 600 + 0.4f * pine.orig[i + 1];
    for (int which = 0; which < 2; ++which)
        for (int order = 0; order < 2; ++order) {
            std::vector<g2r::TreeTri> tris;
            Plant(&tris, which ? pine : fir, 1, 1.5f, 900, 40, 800, 4, 0.9f, true);
            const auto m = order ? g2r::MatchTrees(tris, {&fir, &pine}, g_go) : g2r::MatchTrees(tris, {&pine, &fir}, g_go);
            CHECK(m.trees.size() == 1);
            if (m.trees.size() == 1) CHECK(!m.trees[0].exact && (m.trees[0].model == order) == (which == 1));
        }
}
static void test_unmatched_gets_same_size() {   // nobody's texture coordinates: a fir of that height and width stands there
    g2r::HdModel a = MadeFir("A", 1000, 500, 1), slim = MadeFir("B", 1000, 250, 2), grove = MadeFir("C", 1000, 340, 3);
    grove.trees = 3;
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, a, 1, 1.5f, 900, 40, 800, 4, 0.7f, true);   // 1500 high, 525 wide
    const auto m = g2r::MatchTrees(tris, {&a, &slim, &grove}, g_go);
    CHECK(m.trees.size() == 1 && Gone(m) == 40);
    if (m.trees.size() != 1) return;
    const g2r::FoundTree& t = m.trees[0];
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    const g2r::HdModel& k = t.model == 0 ? a : slim;
    float reach = 0;
    for (size_t i = 0; i < k.orig.size(); i += 5)
        for (int c = 0; c < 3; ++c) {
            const float p = k.orig[i] * t.world[c] + k.orig[i + 1] * t.world[4 + c] + k.orig[i + 2] * t.world[8 + c] + t.world[12 + c];
            lo[c] = (std::min)(lo[c], p); hi[c] = (std::max)(hi[c], p);
            if (c == 2) reach = (std::max)(reach, hypotf(k.orig[i] * t.world[0] + k.orig[i + 2] * t.world[8], p - t.world[14]));
        }
    printf("  model %d, %.0f high, reaches %.0f\n", t.model, hi[1] - lo[1], reach);
    CHECK(!t.exact && t.model != 2 && fabsf(hi[1] - lo[1] - 1500) < 75 && fabsf(reach - 262.5f) < 30);
    CHECK(fabsf(lo[1] - 40) < 5 && fabsf(t.world[12] - 900) < 30 && fabsf(t.world[14] - 800) < 30);
}
static void test_unmatched_ignores_a_stray_branch() {   // one long branch does not make the whole tree wide
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, a, 1, 1, 900, 40, 800, 4, 1, true);
    for (int k = 0; k < 3; ++k) tris[3].pos[k][0] += 900;
    const auto m = g2r::MatchTrees(tris, {&a}, g_go);
    CHECK(m.trees.size() == 1);
    if (m.trees.size() == 1) { const float* w = m.trees[0].world; const float wide = hypotf(w[0], w[2]); printf("  %.2f times as wide\n", wide); CHECK(wide > 0.85f && wide < 1.2f); }
}
static void test_match_leaves_others() {   // broad leaves in the same tree, and the bark they may hang on, stay
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1), oak = MadeFir("O", 900, 700, 9);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, a, 0.4f, 1, 0, 0, 0, 3);
    Plant(&tris, oak, 0, 1, 300, 0, 0, 3);
    for (size_t i = 40; i < 72; ++i) tris[i].part = WORLD_LEAVES;
    const auto m = g2r::MatchTrees(tris, {&a}, g_go);
    CHECK(m.trees.size() == 1 && Gone(m) == 40);
    for (size_t i = 40; i < 80; ++i) CHECK(!m.gone[i]);
}
static void test_match_each_to_its_kind() {   // one shape in three kinds, close together: each stays what it is
    const g2r::HdModel fir = MadeFir("A", 1000, 500, 1), dark = MadeFir("M", 1000, 500, 1, WORLD_CROWN), sunny = MadeFir("S", 1000, 500, 1, WORLD_CROWN_SUNNY);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, sunny, 0.4f, 1, 0, 0, 0, 3);
    Plant(&tris, fir, 1.4f, 1, 300, 0, 0, 3);
    Plant(&tris, dark, 2.4f, 1, 0, 0, 300, 3);
    const auto m = g2r::MatchTrees(tris, {&fir, &dark, &sunny}, g_go);
    CHECK(m.trees.size() == 3 && Gone(m) == 120);
    for (auto& t : m.trees) CHECK(t.exact && Off(t, t.model == 0 ? 300.0f : 0, 0, t.model == 1 ? 300.0f : 0) < 2);
}
static void test_unmatched_crown_and_bush() {   // a crown no model has: one as high and wide; a bush beside it stays; no fir instead
    const g2r::HdModel fir = MadeFir("A", 1000, 500, 1), dark = MadeFir("M", 1000, 500, 2, WORLD_CROWN), bush = MadeFir("B", 200, 200, 5, WORLD_LEAVES);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, dark, 1, 1.2f, 900, 40, 800, 4, 1, true);
    Plant(&tris, bush, 0, 1, 3000, 0, 0, 5);
    const auto m = g2r::MatchTrees(tris, {&fir, &dark}, g_go);
    CHECK(m.trees.size() == 1 && Gone(m) == 40);
    if (m.trees.size() == 1) CHECK(m.trees[0].model == 1 && !m.trees[0].exact);
    const auto none = g2r::MatchTrees(tris, {&fir}, g_go);
    CHECK(none.trees.empty() && Gone(none) == 0);
}
static float HighOf(const g2r::FoundTree& t) { return (t.maxY - t.minY) * t.world[5]; }
static const g2r::FoundTree* TreeAt(const g2r::TreeMatch& m, float x, float y, float z) {
    for (auto& t : m.trees) if (Off(t, x, y, z) < 30) return &t;
    return nullptr;
}
static void test_unmatched_crown_with_a_bush_in_its_tree() {   // the new one stands on the trunk's foot, and the old trunk goes
    const g2r::HdModel dark = MadeFir("M", 1000, 500, 2, WORLD_CROWN), bush = MadeFir("B", 200, 200, 5, WORLD_LEAVES);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, dark, 1, 1.2f, 900, 40, 800, 4, 1, true);
    Plant(&tris, bush, 0, 1, 1150, 40, 800, 4);
    for (size_t i = 72; i < 80; ++i) tris[i].part = WORLD_LEAVES;   // no wood of its own
    const auto m = g2r::MatchTrees(tris, {&dark}, g_go);
    const g2r::FoundTree* t = TreeAt(m, 900, 40, 800);
    CHECK(m.trees.size() == 1 && t && fabsf(HighOf(*t) - 1200) < 60 && Gone(m) == 40);
    for (size_t i = 40; i < 80; ++i) CHECK(!m.gone[i]);
}
static void test_two_unmatched_kinds_in_one_tree() {   // each on its own trunk
    const g2r::HdModel fir = MadeFir("A", 1000, 500, 1), dark = MadeFir("M", 1000, 500, 2, WORLD_CROWN);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, fir, 1, 1.2f, 0, 0, 0, 4, 1, true);
    Plant(&tris, dark, 2, 0.9f, 700, 10, 0, 4, 1, true);
    const auto m = g2r::MatchTrees(tris, {&fir, &dark}, g_go);
    const g2r::FoundTree *a = TreeAt(m, 0, 0, 0), *b = TreeAt(m, 700, 10, 0);
    CHECK(m.trees.size() == 2 && a && b && Gone(m) == 80);
    if (a && b) CHECK(a->model == 0 && b->model == 1 && fabsf(HighOf(*a) - 1200) < 60 && fabsf(HighOf(*b) - 900) < 45);
}
static void test_leaves_beside_a_found_tree_make_no_other() {   // a neighbour's twigs, no wood below: no tree in mid-air
    for (uint32_t kind : {WORLD_NEEDLES, WORLD_CROWN}) {
        const g2r::HdModel a = MadeFir("A", 1000, 500, 1, kind), other = MadeFir("O", 1000, 500, 8, kind);
        std::vector<g2r::TreeTri> tris;
        Plant(&tris, a, 0.4f, 1, 0, 0, 0, 3);
        Plant(&tris, other, 0, 1, 600, 300, 0, 3);
        tris.resize(72);                       // its leaves only
        const auto m = g2r::MatchTrees(tris, {&a}, g_go);
        CHECK(m.trees.size() == 1 && m.trees[0].exact && Gone(m) == 40);
    }
}
static void test_unlike_crown_stays() {   // the same leaves on another kind of tree: much more wood, or few leaves
    const g2r::HdModel dark = MadeFir("M", 1000, 500, 2, WORLD_CROWN);
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, dark, 1, 1.2f, 0, 0, 0, 4, 1, true);
    for (int k = 0; k < 4; ++k) for (size_t i = 32; i < 40; ++i) { auto t = tris[i]; for (auto& p : t.pos) p[1] += 10.0f * (k + 1); tris.push_back(t); }
    const size_t first = tris.size();
    Plant(&tris, dark, 1, 1.2f, 5000, 0, 0, 5, 1, true);
    tris.erase(tris.begin() + first + 14, tris.begin() + first + 32);
    const auto m = g2r::MatchTrees(tris, {&dark}, g_go);
    CHECK(m.trees.empty() && Gone(m) == 0);
}
static void test_match_no_firs() {
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1);
    CHECK(g2r::MatchTrees({}, {&a}, g_go).trees.empty());
    std::vector<g2r::TreeTri> tris;
    Plant(&tris, a, 0, 1, 0, 0, 0, 3);
    const auto m = g2r::MatchTrees(tris, {}, g_go);
    CHECK(m.trees.empty() && Gone(m) == 0 && m.gone.size() == 40);
}
static void test_match_many_and_stop() {   // a level's worth: soon enough, and at once when the level goes away
    const g2r::HdModel a = MadeFir("A", 1000, 500, 1), b = MadeFir("B", 2000, 600, 2);
    std::vector<g2r::TreeTri> tris;
    for (int i = 0; i < 1000; ++i) Plant(&tris, i & 1 ? a : b, i * 0.7f, 0.7f + i % 7 * 0.1f, (i % 40) * 450.0f, i % 5 * 30.0f, (i / 40) * 450.0f, 1 + i);
    ULONGLONG t0 = GetTickCount64();
    const auto m = g2r::MatchTrees(tris, {&a, &b}, g_go);
    size_t exact = 0;
    for (auto& t : m.trees) exact += t.exact;
    printf("  %zu of 1000 exact, %llu ms\n", exact, GetTickCount64() - t0);
    CHECK(exact >= 990 && m.trees.size() <= 1005);
    const std::atomic<bool> stop{true};
    t0 = GetTickCount64();
    CHECK(g2r::MatchTrees(tris, {&a, &b}, stop).trees.empty() && GetTickCount64() - t0 < 50);
}
struct HdScene {                         // world 6100: blue far behind; a green quad named `name`, and a pack that has it in red
    VobInstance in;
    double clock = 5000;
    float seeTo = 0;                     // 0: as in the other tests
    uint32_t upscale = 0, rays = 0;
    std::function<bool(FramePacket&, const VobInstance&)> hung;   // draws it hung on a model instead
    HdScene(const char* name, const std::vector<g2r::HdLod>& lods, uint32_t origVtx = 4, uint32_t origIdx = 6, float wall = 90) {
        const std::string tex = std::string(name) + "_RED";
        const std::wstring d = HdFolder();
        const std::string n = name;
        Put(d + L"\\meshes\\" + std::wstring(n.begin(), n.end()) + L".g2hd", HdFile(name, origVtx, origIdx, lods, tex.c_str()));
        Put(d + L"\\textures\\" + std::wstring(tex.begin(), tex.end()) + L".g2t", HdTexFile(tex.c_str(), 0xFFFF0000));
        g2r::HdOpen(d.c_str());
        auto w = MakeWorld(6100, wall, 0xFF0000FF, 0);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        PutTexture(0x6104, 0xFF00FF00);
        PutNamedMesh(0x8101, 6100, 0x6104, name);
        in = InstanceAt(0x8101, 80, 0xFFFFFFFF);
    }
    ~HdScene() { g2r::SetClock(-1); g2r::HdClose(); }
    uint32_t Draw(bool on, double step = 1.0 / 60) {
        clock += step;
        g2r::SetClock(clock);
        FramePacket p = VobPacket(6100, 1);
        if (seeTo) { p.farPlane = seeTo; p.proj[10] = seeTo / (seeTo - 1); p.proj[14] = -p.proj[10]; }
        p.upscale = upscale;
        if (rays) { p.rays = rays; p.sky = SkyAt(14); const float s[3] = {0.3f, 0.5f, -0.812404f}; memcpy(p.sky.sunDir, s, 12); }
        static uint32_t seq = 700000;
        if (upscale) { p.frameSeq = ++seq; p.viewport[2] = p.viewport[3] = 256; }
        p.highDetail = on;
        CHECK(hung ? hung(p, in) : g2r::RenderFrame(p, &in));
        uint32_t c = 0; float d;
        g2r::ReadBack(32, 32, &c, &d);
        return c;
    }
    bool Settle(bool on, int wantRed) {  // until the pack's file has been read, and a second more
        for (int i = 0; i < 200; ++i, Sleep(5)) if ((Ch(Draw(on), 0) > 200) == (wantRed != 0)) { Draw(on, 1); return (Ch(Draw(on), 0) > 200) == (wantRed != 0); }
        return false;
    }
    void Count(const Targets& t, int* red, int* green) {
        *red = *green = 0;
        for (uint32_t c : ReadImage(t, 64, 64)) { *red += Ch(c, 0) > 200 && Ch(c, 1) < 50; *green += Ch(c, 1) > 200 && Ch(c, 0) < 50; }
    }
};
static void test_hd_versions_change_far_away() {   // the user sees the change at 3-6 m: the pack's distances are stretched, heavy versions less
    CHECK(g2r::HdReach(1200, 12000) == 3000 && g2r::HdReach(1200, 30000) == 2400 && g2r::HdReach(1200, 60000) == 1800);
    CHECK(g2r::HdReach(1e7f, 100) == 1e7f);
}
static Targets g_hdTargets;
// ---- Phase 4C: enlarged textures
static void PutNamedTexture(uint32_t id, const char* name, uint32_t argb) {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {id, 2, 2, 1, G2TEX_BGRA8, 16};
    strcpy_s(r.name, name);
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    for (int i = 0; i < 4; ++i) memcpy(data + sizeof(r) + 4 * i, &argb, 4);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(16);
    g2r::ConsumeTextures(ring.data());
}
static std::vector<uint8_t> BigTexFile(const char* name, const std::vector<uint32_t>& levels) {   // 8x8 and smaller, one colour each
    std::vector<uint8_t> p;
    TexRecord r = {};
    r.w = r.h = 8; r.levels = (uint32_t)levels.size(); r.fmt = G2TEX_BGRA8;
    for (uint32_t l = 0; l < r.levels; ++l) r.bytes += (8 >> l) * (8 >> l) * 4;
    strcpy_s(r.name, name);
    Add(p, r);
    for (uint32_t l = 0; l < r.levels; ++l) for (int i = 0; i < (8 >> l) * (8 >> l); ++i) Add(p, levels[l]);
    return Packed(g2r::kHdTexMagic, p);
}
struct BigScene {                        // a green wall texture; the pack's enlarged one is red in its finest level, green in the rest
    VobInstance in;
    double clock = 8000;
    std::wstring dir = HdFolder();
    BigScene(const char* name, bool broken = false) {
        const std::string n = name;
        Put(dir + L"\\textures\\" + std::wstring(n.begin(), n.end()) + L".g2t", BigTexFile(name, {0xFFFF0000, 0xFF808000, 0xFF00FF00, 0xFF00FF00}), broken ? 200 : ~(size_t)0);
        g2r::HdTexOpen(dir.c_str());
        auto w = MakeWorld(6300, 90, 0xFF0000FF, 0);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        PutNamedTexture(0x6304, name, 0xFF00FF00);
        PutNamedMesh(0x8301, 6300, 0x6304, "NO_SUCH_MODEL");
        in = InstanceAt(0x8301, 80, 0xFFFFFFFF);
    }
    ~BigScene() { g2r::SetClock(-1); g2r::WaitIdle(); g2r::HdTexClose(); g2r::HdTexLimit(0); }
    uint32_t Draw(bool on, double step = 1.0 / 60) {
        clock += step;
        g2r::SetClock(clock);
        FramePacket p = VobPacket(6300, 1);
        p.highDetail = on;
        CHECK(g2r::RenderFrame(p, &in));
        uint32_t c = 0; float d;
        g2r::ReadBack(32, 32, &c, &d);
        return c;
    }
    uint32_t Late(bool on, int ms = 1500) { uint32_t c = 0; for (int i = 0; i < ms / 5; ++i, Sleep(5)) { c = Draw(on); if ((Ch(c, 0) > 250) == on) break; } return c; }
};
static void test_big_texture_comes_and_goes() {
    static const Targets own = MakeTargets(630, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 630, 64, 64));
    BigScene s("WALL_A");
    CHECK(Ch(s.Draw(false), 1) == 255 && Ch(s.Draw(false), 0) == 0);
    int last = 0, jump = 0, steps = 0;
    for (int i = 0; i < 400 && last < 250; ++i, Sleep(2)) {
        const int r = Ch(s.Draw(true), 0);
        jump = (std::max)(jump, abs(r - last));
        steps += r != last;
        last = r;
    }
    printf("  red %d, in %d steps of at most %d\n", last, steps, jump);
    CHECK(last == 255 && steps > 15 && jump < 30);
    uint32_t there; uint64_t bytes; bool busy;
    g2r::HdTexStats(&there, &bytes, &busy);
    CHECK(there == 1 && bytes > 0 && !busy);
    for (int i = 0; i < 40; ++i) { const int r = Ch(s.Draw(false), 0); jump = (std::max)(jump, abs(r - last)); last = r; }
    CHECK(last == 0 && jump < 30);
    for (int i = 0; i < 40; ++i) last = Ch(s.Draw(true), 0);   // still there: not read again
    CHECK(last == 255);
}
static void test_big_texture_address_reused() {   // the game frees a texture and puts another one at the same place
    BigScene s("WALL_B");
    CHECK(Ch(s.Late(true), 0) == 255);
    PutNamedTexture(0x6304, "WALL_ELSE", 0xFF00FF00);
    CHECK(Ch(s.Draw(true), 1) == 255 && Ch(s.Draw(true), 0) == 0);
    PutNamedTexture(0x6304, "WALL_B", 0xFF00FF00);
    CHECK(Ch(s.Draw(true), 0) == 255);
}
static void test_big_texture_broken_or_no_room() {
    { BigScene s("WALL_C", true); CHECK(Ch(s.Late(true, 300), 0) == 0); CHECK(Ch(s.Draw(true, 1), 1) == 255); }
    BigScene s("WALL_D");
    g2r::HdTexLimit(1);
    CHECK(Ch(s.Late(true, 300), 0) == 0);
    g2r::HdTexLimit(0);
    CHECK(Ch(s.Late(true), 0) == 255);
}
// Room for one: the nearer of two gets it, also when the other one is drawn first; coming closer changes that; less room: gone.
static void test_big_texture_near_one_first() {
    BigScene s("WALL_F");                // the mesh of this one is far away, the level behind it farther still
    const std::wstring f = s.dir + L"\\textures\\WALL_G.g2t";
    Put(f, BigTexFile("WALL_G", {0xFFFF0000, 0xFF808000, 0xFF00FF00, 0xFF00FF00}));
    g2r::WaitIdle();
    g2r::HdTexOpen(s.dir.c_str());
    PutNamedTexture(0x6308, "WALL_G", 0xFF00FF00);
    PutNamedMesh(0x8302, 6300, 0x6308, "NO_SUCH_MODEL");
    uint32_t there = 0; uint64_t one = 0; bool busy = true;
    CHECK(Ch(s.Late(true), 0) == 255);
    g2r::HdTexStats(&there, &one, &busy);
    CHECK(there == 1 && one > 0);
    auto run = [&](float zF, float zG, int frames) {   // which of the two is red in the end: 1 F, 2 G
        VobInstance in[2] = {InstanceAt(0x8301, zF, 0xFFFFFFFF), InstanceAt(0x8302, zG, 0xFFFFFFFF)};
        in[0].world[12] = -50.0f; in[1].world[12] = 50.0f;
        uint32_t l = 0, r = 0; float d;
        for (int i = 0; i < frames; ++i, Sleep(1)) {
            g2r::SetClock(s.clock += 1.0 / 60);
            FramePacket p = VobPacket(6300, 2);
            p.highDetail = 1;
            CHECK(g2r::RenderFrame(p, in));
        }
        g2r::ReadBack(26, 32, &l, &d); g2r::ReadBack(38, 32, &r, &d);
        return (Ch(l, 0) > 250 ? 1 : 0) | (Ch(r, 0) > 250 ? 2 : 0);
    };
    CHECK(run(80, 80, 200) == 3);
    g2r::HdTexLimit(one * 3 / 2);
    const int nearG = run(8000, 60, 300);
    CHECK((nearG & 2) == 2);
    for (int i = 0; i < 40 && (g2r::HdTexStats(&there, &one, &busy), there != 1); ++i) run(8000, 60, 50);   // the other one goes when the card is done with it
    CHECK(there == 1);
    run(60, 8000, 300);
    CHECK((run(60, 60, 1) & 3) == 1);
    g2r::HdTexLimit(1);
    run(60, 60, 100);
    g2r::HdTexStats(&there, &one, &busy);
    CHECK(there == 0 && one == 0);
}
static void test_big_texture_given_back_when_off() {
    BigScene s("WALL_H");
    CHECK(Ch(s.Late(true), 0) == 255);
    for (int i = 0; i < 80; ++i) s.Draw(false, 0.1);
    uint32_t there; uint64_t bytes; bool busy;
    g2r::HdTexStats(&there, &bytes, &busy);
    CHECK(there == 0 && bytes == 0);
    CHECK(Ch(s.Late(true), 0) == 255);
}
static void test_big_texture_level_change_and_close() {
    BigScene s("WALL_E");
    for (int i = 0; i < 6; ++i) {        // away and back while it is read
        s.Draw(true);
        auto w = MakeWorld(6301 + i, 90, 0xFF0000FF, 0);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
    }
    g2r::WaitIdle();
    g2r::HdTexClose();                   // with it asked for
    auto w = MakeWorld(6300, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutNamedTexture(0x6304, "WALL_E", 0xFF00FF00);
    PutNamedMesh(0x8301, 6300, 0x6304, "NO_SUCH_MODEL");
    CHECK(Ch(s.Draw(true), 1) == 255);
    g2r::HdTexOpen(s.dir.c_str());
    CHECK(Ch(s.Late(true), 0) == 255);
}
// A white wall straight ahead whose relief leans along u; how bright it is with the sun on one side. mirror: u runs the other way.
static std::vector<uint8_t> LeanFile(const char* name, uint32_t argb) {
    std::vector<uint8_t> p;
    TexRecord r = {};
    r.w = r.h = r.levels = 1; r.fmt = G2TEX_BGRA8; r.bytes = 4;
    strcpy_s(r.name, name);
    Add(p, r); Add(p, argb);
    return Packed(g2r::kHdTexMagic, p);
}
static int LeanBrightness(const char* name, uint32_t lean, float sunX, bool mirror, uint32_t rays, bool indoors = false) {
    static uint32_t seq = 6400;
    ++seq;
    const std::string n = name;
    const std::wstring dir = HdFolder(), w = dir + L"\\textures\\" + std::wstring(n.begin(), n.end());
    Put(w + L".g2t", LeanFile(name, 0xFF808080));
    Put(w + L"#R.g2t", LeanFile((n + "#R").c_str(), lean));
    g2r::WaitIdle();
    g2r::HdTexOpen(dir.c_str());
    auto level = MakeWorld(seq, 9000, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(level.data(), level.size()));
    PutNamedTexture(0x6404, name, 0xFF808080);
    PutNamedMesh(0x8401, seq, 0x6404, "NO_SUCH_MODEL");
    VobInstance in[2] = {InstanceAt(0x8401, 80, 0xFF808080), InstanceAt(0x8401, -30, 0xFF808080)};   // the second: a wall behind the camera
    if (mirror) in[0].world[0] = -1;
    in[1].world[0] = in[1].world[5] = 60;
    FramePacket p = VobPacket(seq, indoors ? 2 : 1);
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    const WorldLight lamp = {{sunX > 0 ? -90.0f : 90.0f, 0, 10}, 600, {0.5f, 0.5f, 0.5f}, 77};   // on the other side than the sun
    if (indoors) { memcpy(G2SlotLights(slot.data()), &lamp, sizeof(lamp)); p.lightCount = 1; }
    p.highDetail = 1; p.rays = rays;
    p.sky = SkyAt(12); p.sky.on = 1;
    const float up = 0.3f, z = -sqrtf(1 - sunX * sunX - up * up), sun[3] = {sunX, up, z};
    memcpy(p.sky.sunDir, sun, 12);
    uint32_t c = 0; float d; uint32_t there = 0; uint64_t bytes; bool busy = true;
    double clock = 9000;
    for (int i = 0; i < 400 && (busy || !there); ++i, Sleep(2)) { g2r::SetClock(clock += 0.02); CHECK(g2r::RenderFrame(p, in, nullptr, nullptr, slot.data())); g2r::HdTexStats(&there, &bytes, &busy); }
    for (int i = 0; i < 48; ++i) { g2r::SetClock(clock += 0.02); CHECK(g2r::RenderFrame(p, in, nullptr, nullptr, slot.data())); }
    CHECK(there == 1 && g2r::ReadBack(32, 32, &c, &d));
    g2r::SetClock(-1); g2r::WaitIdle(); g2r::HdTexClose();
    return (int)Ch(c, 1);
}
static void test_relief_takes_the_light_of_its_side() {
    static const Targets own = MakeTargets(640, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 640, 64, 64));
    const uint32_t flat = 0xFF808000, right = 0xFFC08000;   // R: how far it leans along u
    for (uint32_t rays : {0u, 2u}) {
        if (rays && !g2r::RaysReady()) continue;
        const int plain = LeanBrightness("LEAN_A", flat, 0.6f, false, rays), to = LeanBrightness("LEAN_B", right, 0.6f, false, rays),
                  from = LeanBrightness("LEAN_B", right, -0.6f, false, rays), toMirrored = LeanBrightness("LEAN_B", right, -0.6f, true, rays), fromMirrored = LeanBrightness("LEAN_B", right, 0.6f, true, rays);
        printf("  rays %u: flat %d, towards the sun %d, away %d; mirrored %d, %d\n", rays, plain, to, from, toMirrored, fromMirrored);
        CHECK(to > plain + 6 && from < plain - 6 && abs(toMirrored - to) < 6 && abs(fromMirrored - from) < 6);
    }
}
static void test_relief_indoors_follows_the_lamp() {   // the sun is up, but behind a wall
    if (!g2r::RaysReady()) return;
    const uint32_t flat = 0xFF808000, right = 0xFFC08000;
    const int plain = LeanBrightness("LEAN_D", flat, 0.6f, false, 2, true), away = LeanBrightness("LEAN_E", right, 0.6f, false, 2, true),
              to = LeanBrightness("LEAN_E", right, -0.6f, false, 2, true);
    printf("  flat %d; leaning from the lamp %d, to it %d\n", plain, away, to);
    CHECK(plain > 30 && away < plain - 4 && to > plain + 4);
}
static void test_flat_relief_changes_nothing() {
    for (uint32_t rays : {0u, 2u}) {
        if (rays && !g2r::RaysReady()) continue;
        const int with = LeanBrightness("LEAN_C", 0xFF808000, 0.6f, false, rays);
        const int halfWay = LeanBrightness("LEAN_C", 0xFF818000, 0.6f, false, rays);
        CHECK(abs(with - halfWay) <= 2 && with > 30);
    }
}
// ---- the level's firs: a green one 6 m away before a white wall; the pack has the same shape in red
struct FirScene {
    uint32_t seq;
    double clock = 7000;
    static std::vector<uint8_t> Level(uint32_t seq, const g2r::HdModel& m, bool tree) {
        std::vector<g2r::TreeTri> tris;
        Plant(&tris, m, 0.6f, 1, 0, -500, 600, 1);
        const uint32_t nv = (uint32_t)tris.size() * 3 + 4, ni = (uint32_t)tris.size() * 6 + 12;
        WorldHeader h = {};
        h.magic = G2WORLD_MAGIC; h.worldSeq = seq; h.vtxCount = nv; h.idxCount = ni; h.matCount = 2; h.groupCount = 2; h.treeCount = 2;
        uint64_t at = 256;
        auto take = [&](uint64_t bytes) { const uint64_t r = at; at += (bytes + 15) & ~15ull; return r; };
        h.vtxOffset = take(nv * sizeof(WorldVertex)); h.idxOffset = take(ni * 4); h.matOffset = take(2 * sizeof(WorldMaterial));
        h.groupOffset = take(2 * sizeof(WorldGroup)); h.treeOffset = take(2 * sizeof(WorldTree));
        std::vector<uint8_t> b((size_t)at, 0);
        memcpy(b.data(), &h, sizeof(h));
        WorldVertex* v = (WorldVertex*)(b.data() + h.vtxOffset);
        uint32_t* ix = (uint32_t*)(b.data() + h.idxOffset);
        for (int k = 0; k < 4; ++k) { v[k].pos[0] = k == 1 || k == 2 ? 9000.0f : -9000.0f; v[k].pos[1] = k >= 2 ? 9000.0f : -9000.0f; v[k].pos[2] = 3000; v[k].nrm[2] = -1; v[k].color = 0xFF0000FF; }
        for (uint32_t k : {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2}) *ix++ = k;       // both sides of everything
        for (size_t t = 0; t < tris.size(); ++t) {
            const uint32_t f = 4 + (uint32_t)t * 3;
            for (int k = 0; k < 3; ++k) { WorldVertex& o = v[f + k]; memcpy(o.pos, tris[t].pos[k], 12); memcpy(o.uv, tris[t].uv[k], 8); o.nrm[2] = -1; o.color = 0xFFFFFFFF; o.tree = tree ? 1 : 0; }
            for (uint32_t k : {0, 1, 2, 0, 2, 1}) *ix++ = f + k;
        }
        WorldMaterial* mt = (WorldMaterial*)(b.data() + h.matOffset);
        mt[0] = {0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0, WORLD_NO_TREE};
        mt[1] = {0x6204, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0, WORLD_NEEDLES};
        WorldGroup* g = (WorldGroup*)(b.data() + h.groupOffset);
        g[0] = {0, 0, 0, 12}; g[1] = {1, 0, 12, ni - 12};
        ((WorldTree*)(b.data() + h.treeOffset))[1] = {-500, 500, 80, 0.7f};
        return b;
    }
    void Load(uint32_t s, bool tree = true) {
        seq = s;
        auto w = Level(seq, MadeFir("MADE_FIR", 1000, 500, 1), tree);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        PutTexture(0x6204, 0xFF00FF00);
    }
    explicit FirScene(uint32_t s) {
        const g2r::HdModel m = MadeFir("MADE_FIR", 1000, 500, 1);
        g2r::HdLod l;
        l.until = 1e9f;
        for (size_t i = 0; i < m.orig.size(); i += 5) { MeshVertex v = {}; memcpy(v.pos, &m.orig[i], 12); v.nrm[2] = -1; l.v.push_back(v); l.i.push_back((uint32_t)l.i.size()); }
        l.subs = {{1, WORLD_OPAQUE, 0, (uint32_t)l.i.size(), 1}};
        const std::wstring d = HdFolder();
        Put(d + L"\\meshes\\MADE_FIR.g2hd", HdFile("MADE_FIR", 120, 120, {l}, "FIR_RED", m.orig));
        Put(d + L"\\textures\\FIR_RED.g2t", HdTexFile("FIR_RED", 0xFFFF0000));
        g2r::HdOpen(d.c_str());
        Load(s);
    }
    ~FirScene() { g2r::SetClock(-1); g2r::HdClose(); }
    struct Seen { int red = 0, green = 0, other = 0; std::vector<uint32_t> px; };
    Seen Draw(bool on, double step = 1.0 / 60) {
        clock += step;
        g2r::SetClock(clock);
        FramePacket p = VobPacket(seq, 0);
        p.farPlane = 20000; p.proj[10] = 20000.0f / 19990; p.proj[14] = -10 * p.proj[10];
        p.highDetail = on;
        CHECK(g2r::RenderFrame(p));
        Seen s;
        s.px = ReadImage(g_hdTargets, 64, 64);
        for (uint32_t c : s.px) { const bool r = Ch(c, 0) > 200, g = Ch(c, 1) > 200, b = Ch(c, 2) > 200; s.red += r && !g && !b; s.green += g && !r && !b; s.other += !(r && g && b) && r + g + b != 1; }
        return s;
    }
    bool Settle(bool on) {
        for (int i = 0; i < 300; ++i, Sleep(5)) { const Seen s = Draw(on, 0.02); if (on ? s.red && !s.green : s.green && !s.red) return true; }
        return false;
    }
};
static void test_level_fir_replaced() {
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64));
    FirScene s(6201);
    const auto before = s.Draw(false);
    CHECK(before.green > 70 && before.red == 0 && before.other == 0);
    CHECK(s.Settle(true));
    g2r::SetClock(s.clock);
    const auto after = s.Draw(true, 0), still = s.Draw(true, 0), old = [&] { s.Settle(false); return s.Draw(false, 0); }();
    printf("  green %d -> red %d, green %d, neither %d\n", before.green, after.red, after.green, after.other);
    CHECK(after.green == 0 && after.other == 0 && abs(after.red - before.green) < before.green / 5 && still.red == after.red);
    CHECK(old.green > 70 && old.red == 0);
}
static void test_level_fir_sways_as_before() {   // the same outline at the same moment, whichever is drawn
    FirScene s(6202);
    CHECK(s.Settle(true));
    int most = 0, moves = 0;
    std::vector<uint32_t> last;
    for (double t : {9000.0, 9001.3, 9002.9, 9004.4}) {
        s.clock = t; s.Draw(true, 0);
        s.clock = t - 1; s.Draw(false, 0); s.clock = t; const auto g = s.Draw(false, 0);
        s.clock = t - 1; s.Draw(true, 0); s.clock = t; const auto r = s.Draw(true, 0);
        CHECK(g.red == 0 && r.green == 0);
        int off = 0;
        for (size_t i = 0; i < g.px.size(); ++i) off += (Ch(g.px[i], 2) > 200) != (Ch(r.px[i], 2) > 200);
        most = (std::max)(most, off);
        if (!last.empty()) for (size_t i = 0; i < last.size(); ++i) moves += last[i] != r.px[i];
        last = r.px;
    }
    printf("  outlines differ in %d pixels at most; the wind moved %d\n", most, moves);
    CHECK(most <= 4 && moves > 20);
}
static void test_level_fir_toggled() {
    FirScene s(6203);
    CHECK(s.Settle(true));
    const uint32_t slots = g2r::TextureSlotsInUse();
    int bad = 0, mixed = 0;
    for (int i = 0; i < 20; ++i) for (int k = 0; k < 3; ++k) {
        const auto r = s.Draw(i & 1, 0.1);
        bad += r.other + (r.red + r.green < 60);
        mixed += r.red && r.green;
    }
    CHECK(bad == 0 && mixed > 20);
    CHECK(s.Settle(false) && s.Settle(true) && g2r::TextureSlotsInUse() == slots);
}
static void test_level_without_tree_numbers_keeps_its_firs() {   // [Vegetation] Source=stream: all needles say tree 0
    FirScene s(6240);
    s.Load(6241, false);
    int red = 0, green = 1 << 20;
    for (int i = 0; i < 120; ++i, Sleep(5)) { const auto r = s.Draw(true, 0.05); red = (std::max)(red, r.red); green = (std::min)(green, r.green); }
    printf("  red %d, green %d\n", red, green);
    CHECK(red == 0 && green > 60);
}
static void test_level_change_while_matching() {
    FirScene s(6204);
    for (uint32_t k = 0; k < 12; ++k) { s.Load(6205 + k); for (uint32_t i = 0; i < k; ++i) s.Draw(true); }
    CHECK(s.Settle(true));
    g2r::HdClose();                      // the pack goes
    s.Load(6230);
    for (int i = 0; i < 20; ++i) s.Draw(true);
    CHECK(s.Settle(true));               // the models are in memory already
}
static void GroundDrawnRounded(bool tower) {
    const float to[3] = {tower ? 67698.4f : 0, tower ? 4300.0f : 0, tower ? -21801.5f : 0};
    std::vector<WorldVertex> v; std::vector<uint32_t> ix;
    Hill(&v, &ix, 600, 40);
    const uint32_t ground = (uint32_t)ix.size();
    g2r::HdLod l = HdQuad(1e9f, 45);
    l.subs[0].texId = 0x10000; l.subs[0].indexCount = 3;
    l.subs.push_back({0x10001, WORLD_OPAQUE, 3, 3, 1.0f, 0.0f});
    HdScene s("NW_CITY_WINDOW_WOOD_OUT_01", {l});
    for (WorldVertex& q : v) for (int k = 0; k < 3; ++k) q.pos[k] += to[k];
    if (tower) {                             // the farm tower's corners, and far off a wall that a window opens
        for (int k = 0; k < 8; ++k) for (float y : {4000.0f, 5000.0f}) {
            const float a = (13.524f + 22.5f + 45 * k) * 3.14159265f / 180, r = 476 / cosf(3.14159265f / 8);
            WorldVertex q = {}; q.pos[0] = to[0] + r * cosf(a); q.pos[1] = y; q.pos[2] = to[2] + r * sinf(a); v.push_back(q);
        }
        for (int n = 0; n < 3000; ++n) for (int i : {0, 2, 1}) ix.push_back((uint32_t)v.size() + i);   // as much as in a town: the numbers of the opened copy are others by far
        for (auto& c : {std::array<float, 2>{-400, -400}, {0, 400}, {400, -400}}) { WorldVertex q = {}; q.pos[0] = c[0]; q.pos[1] = c[1]; q.pos[2] = 90; q.nrm[2] = -1; v.push_back(q); }
    }
    const uint32_t seq = 6300 + tower;
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = seq;
    h.vtxCount = (uint32_t)v.size(); h.idxCount = (uint32_t)ix.size(); h.matCount = h.groupCount = tower ? 2 : 1;
    h.vtxOffset = 128; h.idxOffset = h.vtxOffset + v.size() * sizeof(WorldVertex);
    h.matOffset = h.idxOffset + ix.size() * 4; h.groupOffset = h.matOffset + 2 * sizeof(WorldMaterial);
    h.treeOffset = (h.groupOffset + 2 * sizeof(WorldGroup) + 15) & ~(size_t)15;
    const size_t at = (size_t)G2WindowsOffset(h);
    std::vector<uint8_t> w(at + sizeof(WorldWindowTable) + sizeof(WorldWindow), 0);
    memcpy(w.data(), &h, sizeof(h));
    memcpy(w.data() + h.vtxOffset, v.data(), v.size() * sizeof(WorldVertex));
    memcpy(w.data() + h.idxOffset, ix.data(), ix.size() * 4);
    WorldMaterial m[2] = {{0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0}, {0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0}};
    m[0].land = 1;
    memcpy(w.data() + h.matOffset, m, sizeof(m));
    const WorldGroup g[2] = {{0, 0, 0, ground}, {1, 0, ground, h.idxCount - ground}};
    memcpy(w.data() + h.groupOffset, g, sizeof(g));
    const WorldWindowTable wt = {G2WINDOWS_MAGIC, tower ? 1u : 0u, {}};
    const WorldWindow win = {WINDOW_WOOD_OUT, 1, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 80}};
    memcpy(w.data() + at, &wt, sizeof(wt)); memcpy(w.data() + at + sizeof(wt), &win, sizeof(win));
    Targets t = MakeTargets(6300, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6300, 128, 128));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(seq);
    p.water = 0;
    p.view[13] = -2500 * 0.8660254f + 5000 * 0.5f; p.view[14] = 2500 * 0.5f + 5000 * 0.8660254f;   // 25 m up, 50 m away from the hill
    for (int k = 0; k < 3; ++k) p.view[12 + k] -= to[0] * p.view[k] + to[1] * p.view[4 + k] + to[2] * p.view[8 + k];
    p.proj[0] *= 8; p.proj[5] *= 8;                          // through a telescope: the pieces are as fine as the picture needs
    std::vector<float> z[3];
    for (int on = 0; on < 3; ++on) {
        p.highDetail = on == 1;
        for (int i = 0; i < 160; ++i) { CHECK(g2r::RenderFrame(p)); Sleep(10); }
        for (int y = 4; y < 124; y += 4) for (int x = 4; x < 124; x += 4) { uint32_t c = 0; float d = 0; CHECK(g2r::ReadBack(x, y, &c, &d)); z[on].push_back(d); }
    }
    uint32_t holes = 0, other = 0, left = 0;
    for (size_t i = 0; i < z[0].size(); ++i) { holes += z[1][i] >= 1 && z[0][i] < 1; other += z[1][i] != z[0][i]; left += z[2][i] != z[0][i]; }
    const size_t seen = z[0].size() - std::count(z[0].begin(), z[0].end(), 1.0f);
    printf("  %s%zu points, %zu on the ground: %u holes, %u moved, %u left behind\n", tower ? "at a round tower: " : "", z[0].size(), seen, holes, other, left);
    CHECK(seen > 800 && holes == 0 && other > 50 && left == 0);
    CHECK(!tower || g2r::OpeningsNow() == 0);
    p.highDetail = 1;
    CHECK(g2r::RenderFrame(p));
    CHECK(g2r::OpeningsNow() == (tower ? 1u : 0u));   // the copy with the open wall has other numbers than the ground's
}
static void test_ground_is_drawn_rounded() {   // seen from above and aside: no hole anywhere, another shape than the flat one, and back again
    GroundDrawnRounded(false);
    GroundDrawnRounded(true);
}
static void test_window_shows_what_is_behind() {   // the blue wall 10 cm behind a pane: with detail the wall is open there and the pane is glass
    g2r::HdLod l = HdQuad(1e9f, 45);
    l.subs[0].texId = 0x10000; l.subs[0].indexCount = 3;
    l.subs.push_back({0x10001, WORLD_OPAQUE, 3, 3, 1.0f, 0.0f});
    HdScene s("NW_CITY_WINDOW_WOOD_OUT_01", {l});
    auto w = MakeWorld(6101, 90, 0xFF0000FF, 0);
    WorldHeader h;
    memcpy(&h, w.data(), sizeof(h));
    h.treeOffset = (w.size() + 15) & ~(size_t)15; h.treeCount = 0;
    memcpy(w.data(), &h, sizeof(h));
    const size_t at = (size_t)G2WindowsOffset(h);
    w.resize(at + sizeof(WorldWindowTable) + sizeof(WorldWindow), 0);
    const WorldWindowTable t = {G2WINDOWS_MAGIC, 1, {}};
    const WorldWindow win = {WINDOW_WOOD_OUT, 1, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 80}};
    memcpy(w.data() + at, &t, sizeof(t)); memcpy(w.data() + at + sizeof(t), &win, sizeof(win));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    CHECK(g2r::OpeningsNow() == 0);
    s.in.meshId = 0;
    FramePacket p = VobPacket(6101, 0);
    uint32_t c[2] = {}; float d[2] = {};
    for (int on = 0; on < 2; ++on) {
        p.highDetail = on;
        for (int i = 0; i < 3; ++i) CHECK(g2r::RenderFrame(p, &s.in));
        g2r::ReadBack(32, 32, &c[on], &d[on]);
    }
    printf("  the wall %08X at %.4f, opened %08X at %.4f\n", c[0], d[0], c[1], d[1]);
    CHECK(c[0] != c[1] && d[1] > d[0]);                         // nothing behind the opening
    CHECK(g2r::OpeningsNow() == 1);
}
static void test_window_gets_one_on_the_other_side() {   // an inner window, a wall of 30 cm, the street: there hangs one with shutters then
    g2r::HdLod l = HdQuad(1e9f, 45);
    l.subs[0].texId = 0x10000; l.subs[0].indexCount = 3;
    l.subs.push_back({0x10001, WORLD_OPAQUE, 3, 3, 1.0f, 0.0f});
    const std::wstring folder = HdFolder();
    Put(folder + L"\\meshes\\NW_CITY_WINDOW_WOOD_IN_01.g2hd", HdFile("NW_CITY_WINDOW_WOOD_IN_01", 4, 6, {l}, nullptr));
    Put(folder + L"\\meshes\\NW_CITY_WINDOW_WOOD_OUT_01.g2hd", HdFile("NW_CITY_WINDOW_WOOD_OUT_01", 4, 6, {l}, nullptr));
    g2r::HdOpen(folder.c_str());
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = 6150; h.vtxCount = h.idxCount = 12; h.matCount = h.groupCount = 1;
    h.vtxOffset = 128; h.idxOffset = h.vtxOffset + 12 * sizeof(WorldVertex); h.matOffset = h.idxOffset + 48; h.groupOffset = h.matOffset + sizeof(WorldMaterial);
    h.treeOffset = (h.groupOffset + sizeof(WorldGroup) + 15) & ~(size_t)15;
    const size_t at = (size_t)G2WindowsOffset(h);
    std::vector<uint8_t> w(at + sizeof(WorldWindowTable) + 2 * sizeof(WorldWindow), 0);
    memcpy(w.data(), &h, sizeof(h));
    for (int i = 0; i < 12; ++i) {
        static const float c[6][2] = {{-200, -200}, {200, 200}, {-200, 200}, {-200, -200}, {200, -200}, {200, 200}};
        WorldVertex& v = ((WorldVertex*)(w.data() + h.vtxOffset))[i];
        v.pos[0] = c[i % 6][0]; v.pos[1] = c[i % 6][1]; v.pos[2] = i < 6 ? 52.0f : 82.0f; v.nrm[2] = -1; v.color = 0xFF0000FF;
        ((uint32_t*)(w.data() + h.idxOffset))[i] = i < 6 ? i : i / 3 * 3 + (3 - i % 3) % 3;   // the second is the street's side
    }
    const WorldMaterial mat = {0, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0};
    const WorldGroup g = {0, 0, 0, 12};
    memcpy(w.data() + h.matOffset, &mat, sizeof(mat)); memcpy(w.data() + h.groupOffset, &g, sizeof(g));
    const WorldWindowTable t = {G2WINDOWS_MAGIC, 2, {}};        // the second: the level has such a model
    const WorldWindow far_ = {WINDOW_WOOD_OUT, 3, {1, 0, 0, 0, 1, 0, 0, 0, 1, 90000, 0, 0}};
    memcpy(w.data() + at + sizeof(t) + sizeof(WorldWindow), &far_, sizeof(far_));
    const WorldWindow win = {WINDOW_IN_1, 1, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 50}};
    memcpy(w.data() + at, &t, sizeof(t)); memcpy(w.data() + at + sizeof(t), &win, sizeof(win));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutNamedMesh(0x8111, 6150, 0x6104, "NW_CITY_WINDOW_WOOD_IN_01");
    PutNamedMesh(0x8112, 6150, 0x6104, "NW_CITY_WINDOW_WOOD_OUT_01");
    uint8_t both[kG2MaxWindows / 8];
    g2r::WindowsBoth(both);
    CHECK(both[0] == 1 && both[1] == 0);
    FramePacket p = VobPacket(6150, 0);                         // the game left the inner one out, as it does with what is on a wall's other side
    float d[2] = {};
    for (int on = 0; on < 2; ++on) {
        p.highDetail = on;
        for (int i = 0; i < 3; ++i) CHECK(g2r::RenderFrame(p, nullptr));
        uint32_t c = 0;
        g2r::ReadBack(32, 32, &c, &d[on]);
    }
    printf("  the wall %.5f (%.5f), the one behind it %.5f (%.5f)\n", d[0], DepthAt(52), d[1], DepthAt(85));
    CHECK(fabsf(d[0] - DepthAt(52)) < 1e-4f && g2r::OpeningsNow() == 3 && fabsf(d[1] - DepthAt(85)) < 1e-4f);
    g2r::HdClose();
}
static void AddTower(std::vector<uint8_t>& w) {   // the farm's, far off: a level with a tower is another one with high detail, windows or not
    WorldHeader h;
    memcpy(&h, w.data(), sizeof(h));
    std::vector<WorldVertex> v((WorldVertex*)(w.data() + h.vtxOffset), (WorldVertex*)(w.data() + h.vtxOffset) + h.vtxCount);
    std::vector<uint32_t> ix((uint32_t*)(w.data() + h.idxOffset), (uint32_t*)(w.data() + h.idxOffset) + h.idxCount);
    const uint32_t from = (uint32_t)v.size();
    for (int k = 0; k < 8; ++k) for (float y : {4000.0f, 5000.0f}) {
        const float a = (13.524f + 22.5f + 45 * k) * 3.14159265f / 180, r = 476 / cosf(3.14159265f / 8);
        WorldVertex q = {}; q.pos[0] = 67698.4f + r * cosf(a); q.pos[1] = y; q.pos[2] = -21801.5f + r * sinf(a); v.push_back(q);
    }
    for (uint32_t k = 0; k < 8; ++k) for (uint32_t c : {0u, 2u, 3u, 0u, 3u, 1u}) ix.push_back(from + (k * 2 + c) % 16);
    ((WorldGroup*)(w.data() + h.groupOffset))[h.groupCount - 1].indexCount += 48;
    h.vtxOffset = (uint32_t)((w.size() + 15) & ~(size_t)15); h.vtxCount = (uint32_t)v.size();
    h.idxOffset = (uint32_t)(h.vtxOffset + v.size() * sizeof(WorldVertex)); h.idxCount = (uint32_t)ix.size();
    w.resize(h.idxOffset + ix.size() * 4);
    memcpy(w.data() + h.vtxOffset, v.data(), v.size() * sizeof(WorldVertex));
    memcpy(w.data() + h.idxOffset, ix.data(), ix.size() * 4);
    memcpy(w.data(), &h, sizeof(h));
}
static void test_painted_window_without_its_model() {   // the pack lacks it: the wall stays, also in a level with a round tower; it is there but cannot be read: the wall's own picture stands in
    if (g_only) { g_hdTargets = MakeTargets(610, 64, 64); CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64)); }   // alone: no test before it has opened any
    for (int kind = 0; kind < 3; ++kind) {
        const int torn = kind == 1;
        const std::wstring d = HdFolder();
        g2r::HdLod l = HdQuad(1e9f, 45);
        l.subs[0].texId = 0x10000;
        Put(d + (torn ? L"\\meshes\\NW_CITY_WINDOW_PAINTED_SHUT_ROOM.g2hd" : L"\\meshes\\STONE.g2hd"), HdFile("STONE", 60, 60, {l}, nullptr), torn ? 90 : 0);
        g2r::HdOpen(d.c_str());
        CHECK(g2r::HdHas("NW_CITY_WINDOW_PAINTED_SHUT_ROOM") == (torn == 1));
        auto w = MakeWorld(6200 + kind, 90, 0xFF0000FF, 0);
        if (kind == 2) AddTower(w);
        WorldHeader h;
        memcpy(&h, w.data(), sizeof(h));
        h.treeOffset = (w.size() + 15) & ~(size_t)15; h.treeCount = 0;
        memcpy(w.data(), &h, sizeof(h));
        const size_t at = (size_t)G2WindowsOffset(h);
        w.resize(at + sizeof(WorldWindowTable) + sizeof(WorldWindow), 0);
        const WorldWindowTable t = {G2WINDOWS_MAGIC, 1, {0, 77}};
        const WorldWindow win = {WINDOW_PAINTED_SHUT | WINDOW_ROOM, 1, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 90}};
        memcpy(w.data() + at, &t, sizeof(t)); memcpy(w.data() + at + sizeof(t), &win, sizeof(win));
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        VobInstance in = InstanceAt(kG2PaintedMesh + 2 * win.kind, kind == 2 ? 70.0f : 90.0f, 0xFFFFFFFF);   // with the tower: before the wall, so that it shows if it is drawn
        FramePacket p = VobPacket(6200 + kind, 1);
        float z[2] = {};
        for (int on = 0; on < 2; ++on) {
            p.highDetail = on;
            for (int i = 0; i < 40; ++i) { CHECK(g2r::RenderFrame(p, &in)); if (on) Sleep(5); }
            uint32_t c = 0;
            g2r::ReadBack(32, 32, &c, &z[on]);
        }
        printf("  %s: %u open, depth %.4f and %.4f\n", torn ? "damaged" : kind ? "not in the pack, a round tower" : "not in the pack", g2r::OpeningsNow(), z[0], z[1]);
        CHECK(g2r::OpeningsNow() == (uint32_t)torn);
        CHECK(z[0] < 1 && fabsf(z[1] - z[0]) < 2e-4f);           // no hole
        if (torn) {                                                // from behind, in the house: the small room is only for those in front of it
            in.world[10] = -1;
            CHECK(g2r::RenderFrame(p, &in));
            uint32_t c = 0; float d = 0;
            g2r::ReadBack(32, 32, &c, &d);
            printf("  from behind %.4f\n", d);
            CHECK(d == 1);
        }
        g2r::HdClose();
    }
}
static void test_hd_object_drawn_and_back() {
    g_hdTargets = MakeTargets(610, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64));
    HdScene s("QUAD_A", {HdQuad(1e9f, 50)});
    CHECK(Ch(s.Draw(false), 1) == 255);
    CHECK(s.Settle(true, 1));
    int red, green;
    s.Count(g_hdTargets, &red, &green);
    CHECK(red > 1000 && green == 0);
    s.Draw(false, 0.25);                 // half way back: every pixel one of the two
    int red2, green2;
    s.Count(g_hdTargets, &red2, &green2);
    CHECK(red2 + green2 == red && red2 > red * 4 / 10 && red2 < red * 6 / 10);
    printf("  %d red; half way %d red, %d green\n", red, red2, green2);
    CHECK(s.Settle(false, 0));
    s.Count(g_hdTargets, &red2, &green2);
    CHECK(red2 == 0 && green2 == red);
}
static void test_hd_part_of_a_jointed_model() {      // a chest's lid comes without a name: called after its corners, as tools/hd/parts.py calls it
    if (!g_hdTargets.preview.h) { g_hdTargets = MakeTargets(610, 64, 64); CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64)); }   // on its own
    MeshVertex v[2] = {};
    const float a[2][5] = {{1, 2, 3, 0.25f, 0.5f}, {-4, 0, 6, 1, 0}};
    for (int i = 0; i < 2; ++i) { memcpy(v[i].pos, a[i], 12); memcpy(v[i].uv, a[i] + 3, 8); v[i].nrm[0] = (float)i; }
    CHECK(g2r::HdPartName(v, 2) == "PART_0A1AC6A6");       // zlib.crc32 of the same ten numbers
    MeshRecord r;
    const auto pay = MeshPayload(0x6104, WORLD_OPAQUE, &r, 0x8102, 6100);
    HdScene s(g2r::HdPartName((const MeshVertex*)pay.data(), r.vtxCount).c_str(), {HdQuad(1e9f, 50)}, r.vtxCount, r.idxCount);
    PutMesh(0x8102, 6100, 0x6104);
    s.in = InstanceAt(0x8102, 80, 0xFFFFFFFF);
    CHECK(Ch(s.Draw(false), 1) == 255);
    CHECK(s.Settle(true, 1));
}
static void test_hd_distance_versions_dissolve() {   // the second version is smaller: around it only the first one's share is red
    HdScene s("QUAD_B", {HdQuad(40, 50), HdQuad(1e9f, 20)});
    CHECK(s.Settle(true, 1));
    s.in.world[14] = 80;                 // 40 in the pack is 100 here; the last quarter dissolves: 20 / 25 of the first are left
    s.Draw(true);
    const auto px = ReadImage(g_hdTargets, 64, 64);
    int holes = 0, ring = 0, n = 0;
    for (int y = 16; y < 48; ++y) for (int x = 16; x < 48; ++x) {
        const uint32_t c = px[(size_t)y * 64 + x];
        const bool red = Ch(c, 0) > 200 && Ch(c, 1) < 50;   // the level behind is white
        if (x >= 27 && x < 37 && y >= 27 && y < 37) holes += !red;
        else if (x < 24 || x >= 40 || y < 24 || y >= 40) { ring += red; ++n; }
    }
    CHECK(holes == 0);
    printf("  ring %d of %d, centre holes %d\n", ring, n, holes);
    CHECK(ring > n * 76 / 100 && ring < n * 84 / 100);
}
// The dots of a dissolve are for the upscaler to blend: in the finished picture there must be none, nor may it flicker
static void test_hd_veil_is_smooth_when_upscaled() {
    static std::vector<Targets> keep;
    for (uint32_t rays : {0u, 2u}) for (uint32_t mode : {1u, 2u}) {
        if (!(g2r::UpscaleAvailable() & mode) || (rays && !g2r::RtAvailable())) continue;
        keep.push_back(MakeTargets(620 + mode + rays, 256, 256));
        CHECK(g2r::OpenTargets(GetCurrentProcessId(), 620 + mode + rays, 256, 256));
        HdScene s("QUAD_U", {HdQuad(40, 50), HdQuad(1e9f, 20)});
        CHECK(s.Settle(true, 1));
        s.in.world[14] = 80;
        s.upscale = G2Upscale(mode, 1, 0);
        s.rays = rays;
        for (int i = 0; i < 60; ++i) s.Draw(true);
        float spread = 0, flicker = 0, mean = 0, was[64] = {};
        for (int f = 0; f < 12; ++f) {
            s.Draw(true);
            const auto px = ReadImage(keep.back(), 256, 256);
            float sum = 0, sq = 0;
            for (int i = 0; i < 64; ++i) {
                const float v = (float)Ch(px[(size_t)(172 + i / 8) * 256 + 124 + i % 8], 2);   // the wall behind through what is left open
                sum += v; sq += v * v;
                if (f) flicker = fmaxf(flicker, fabsf(v - was[i]));
                was[i] = v;
            }
            mean = sum / 64;
            spread = fmaxf(spread, sqrtf(fmaxf(0, sq / 64 - mean * mean)));
        }
        printf("  %s, rays %u: mean %.0f, dots %.1f, flicker %.1f of 255\n", mode == 1 ? "DLSS" : "FSR", rays, mean, spread, flicker);
        CHECK(mean > 20 && spread < 20 && flicker < 30);     // with a pattern that stands still: 48
    }
    if (!g_hdTargets.preview.h) g_hdTargets = MakeTargets(610, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64));       // the others go on with theirs
}
static void test_hd_part_with_the_games_texture() {
    int red[3], green[3];                    // the pack's own texture; that of the game's part 0; a part the game's model does not have
    for (int k = 0; k < 3; ++k) {
        g2r::HdLod l = HdQuad(1e9f, 5);
        if (k) l.subs[0].texId = k == 1 ? 0x10000u : 0x10003u;
        HdScene s(k == 0 ? "ROCK0" : k == 1 ? "ROCK1" : "ROCK3", {l});
        s.Draw(false);
        for (int i = 0; i < 100; ++i, Sleep(5)) s.Draw(true);
        s.Draw(true, 1); s.Draw(true);
        s.Count(g_hdTargets, &red[k], &green[k]);
    }
    printf("  red %d %d %d, green %d %d %d\n", red[0], red[1], red[2], green[0], green[1], green[2]);
    CHECK(red[0] > 0 && red[1] == 0 && red[2] == 0);
    CHECK(green[1] == red[0]);               // the detailed shape in the game's texture
    CHECK(green[2] > 0 && green[2] != green[1]);   // the game's own model stays
}
// spider webs: a part in the pack's own picture that covers only some of what lies behind it
static void test_hd_see_through_part_of_its_own() {
    g2r::HdLod l = HdQuad(1e9f, 5);
    l.i = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};   // both sides
    l.subs[0].alphaMode = WORLD_BLEND; l.subs[0].opacity = 0.5f; l.subs[0].indexCount = 12;
    if (!g_hdTargets.preview.h) g_hdTargets = MakeTargets(610, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64));
    HdScene s("WEB", {l});
    uint32_t c = 0;
    for (int i = 0; i < 200; ++i, Sleep(5)) { c = s.Draw(true); if (Ch(c, 0) > 100) break; }   // no longer the game's, which is green
    s.Draw(true, 1); c = s.Draw(true);
    s.in.world[12] += 3000;                                // out of the way
    s.Draw(true); const uint32_t wall = s.Draw(true);
    printf("  %d %d %d over %d %d %d\n", Ch(c, 0), Ch(c, 1), Ch(c, 2), Ch(wall, 0), Ch(wall, 1), Ch(wall, 2));
    for (int k = 0; k < 3; ++k) CHECK(abs(Ch(c, k) - ((k ? 0 : 255) + Ch(wall, k)) / 2) <= 3);   // once, not from both sides
}
// Phase 4E: the game hides the far side of what it shows in the inventory; a letter's two sides lie in one plane
static void test_hd_preview_hides_back_faces() {
    HdScene s("SHEET", {HdQuad(1e9f, 5)});                // its targets and level
    s.Draw(0, 1);
    PutTexture(0x9151, 0xFFFFFFFF);
    PutMesh(0x9152, 6100, 0x9151);
    PutMesh(0x9153, 6100, 0x9151, WORLD_ALPHA_TEST);
    PreviewInstance pi = {};
    pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Perspective(pi.proj);
    int seen[2][2];   // solid / with holes, front / back
    for (int holes = 0; holes < 2; ++holes) for (int back = 0; back < 2; ++back) {
        pi.meshId = holes ? 0x9153 : 0x9152;
        Identity(pi.objToView);
        if (back) pi.objToView[0] = pi.objToView[10] = -1;   // turned half round
        pi.objToView[14] = 80;
        FramePacket p = VobPacket(6100, 0);
        p.previewCount = 1;
        CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
        uint32_t c = 0;
        CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + kG2PreviewCell / 2, kG2PreviewCell / 2, &c));
        seen[holes][back] = Ch(c, 3) == 255;
    }
    printf("  solid: %d and %d, with holes: %d and %d\n", seen[0][0], seen[0][1], seen[1][0], seen[1][1]);
    CHECK(!seen[0][0] && seen[0][1]);                      // turned, its triangles go round as the game's do
    CHECK(seen[1][0] && seen[1][1]);
}
// a slanted edge gets shades in between: every picture is drawn finer and averaged down
static void test_hd_preview_has_smooth_edges() {
    HdScene s("EDGE", {HdQuad(1e9f, 5)});
    s.Draw(0, 1);
    PreviewInstance pi = {};
    pi.meshId = 0x8101; pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Perspective(pi.proj);
    Identity(pi.objToView);
    const float c = cosf(0.3f), d = sinf(0.3f);
    pi.objToView[0] = -c; pi.objToView[1] = d; pi.objToView[4] = d; pi.objToView[5] = c; pi.objToView[10] = -1;
    pi.objToView[14] = 80;
    FramePacket p = VobPacket(6100, 0);
    p.previewCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
    int solid = 0, between = 0, shades[256] = {}, kinds = 0;
    for (uint32_t y = 0; y < kG2PreviewCell; y += 2) for (uint32_t x = 0; x < kG2PreviewCell; ++x) {
        uint32_t v = 0;
        CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + x, y, &v));
        const int a = Ch(v, 3);
        solid += a == 255; if (a && a < 255) { ++between; kinds += !shades[a]++; CHECK(Ch(v, 1) <= a + 1); }   // premultiplied
    }
    printf("  %d solid, %d in between in %d shades\n", solid, between, kinds);
    CHECK(solid > 1000 && between > 100 && kinds >= 8);
}
// as in the game: several items, each only as large as on the screen, also in the atlas' lower rows
static void test_hd_previews_of_their_own_size() {
    HdScene s("SIZES", {HdQuad(1e9f, 5)});
    s.Draw(0, 1);
    const uint32_t cells[2] = {3, 14}, size[2][2] = {{300, 200}, {70, 40}};
    PreviewInstance pi[2] = {};
    for (int k = 0; k < 2; ++k) {
        pi[k].meshId = 0x8101; pi[k].cell = cells[k]; pi[k].ambient = 0xFFFFFFFF;
        pi[k].size[0] = size[k][0]; pi[k].size[1] = size[k][1];
        Perspective(pi[k].proj);
        Identity(pi[k].objToView);
        pi[k].objToView[0] = pi[k].objToView[10] = -1;
        pi[k].objToView[14] = 30;                 // fills the whole view
    }
    FramePacket p = VobPacket(6100, 0);
    p.previewCount = 2;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, pi));
    for (int k = 0; k < 2; ++k) {
        uint32_t r[4], c = 0;
        G2PreviewCellRect(cells[k], r);
        const uint32_t w = size[k][0], h = size[k][1];
        CHECK(g2r::ReadBackPreview(r[0], r[1], &c) && Ch(c, 3) == 255);
        CHECK(g2r::ReadBackPreview(r[0] + w - 1, r[1] + h - 1, &c) && Ch(c, 3) == 255);
        CHECK(g2r::ReadBackPreview(r[0] + w, r[1] + h - 1, &c) && Ch(c, 3) == 0);
        CHECK(g2r::ReadBackPreview(r[0] + w - 1, r[1] + h, &c) && Ch(c, 3) == 0);
    }
}
static void test_hd_item_in_the_inventory() {
    HdScene s("RUNE", {HdQuad(1e9f, 5), HdQuad(2e9f, 1)});
    CHECK(s.Settle(true, 1));
    PreviewInstance pi = {};
    pi.meshId = 0x8101; pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Identity(pi.objToView);
    pi.objToView[0] = pi.objToView[10] = -1;     // its front, as the engine counts it
    pi.objToView[14] = 80;
    Perspective(pi.proj);
    int red[2], green[2];
    for (int on = 0; on < 2; ++on) {
        s.Draw(on, 1); s.Draw(on, 1);
        FramePacket p = VobPacket(6100, 0);
        p.previewCount = 1; p.highDetail = on;
        CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
        red[on] = green[on] = 0;
        for (uint32_t y = 0; y < kG2PreviewCell; y += 4) for (uint32_t x = 0; x < kG2PreviewCell; x += 4) {
            uint32_t c = 0;
            CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + x, y, &c));
            red[on] += Ch(c, 0) > 200 && Ch(c, 1) < 50; green[on] += Ch(c, 1) > 200 && Ch(c, 0) < 50;
        }
    }
    printf("  off: %d red %d green, on: %d red %d green\n", red[0], green[0], red[1], green[1]);
    CHECK(red[0] == 0 && green[0] > 500);
    CHECK(green[1] == 0 && red[1] > 20 && red[1] < green[0]);
}
// a bow's thin limbs break up in a small square: there the version for far away is drawn, as thick as the game's
static void test_hd_bow_in_a_small_square() {
    std::vector<g2r::HdLod> l = {HdQuad(1e9f, 1), HdQuad(2e9f, 5)};
    l[0].until = 1000;
    Bind(&l[0]); Bind(&l[1]);
    HdScene s("LIMB", l);
    CHECK(s.Settle(true, 1));
    PreviewInstance pi = {};
    pi.meshId = 0x8101; pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Identity(pi.objToView);
    pi.objToView[0] = pi.objToView[10] = -1;
    pi.objToView[14] = 80;
    Perspective(pi.proj);
    int red[2] = {};
    for (int tiny = 0; tiny < 2; ++tiny) {
        s.Draw(true, 1);
        pi.size[0] = pi.size[1] = tiny ? 64 : 0;
        for (int k = 0; k < 2; ++k) pi.proj[k * 5] *= tiny ? 64.0f / kG2PreviewCell : 1;   // the same view, in the corner
        if (tiny) { pi.proj[8] += 64.0f / kG2PreviewCell - 1; pi.proj[9] += 1 - 64.0f / kG2PreviewCell; }
        FramePacket p = VobPacket(6100, 0);
        p.previewCount = 1; p.highDetail = 1;
        CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
        const uint32_t n = tiny ? 64 : kG2PreviewCell, step = tiny ? 1 : n / 64;
        for (uint32_t y = 0; y < n; y += step) for (uint32_t x = 0; x < n; x += step) {
            uint32_t c = 0;
            CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + x, y, &c));
            red[tiny] += Ch(c, 0) > 200;
        }
    }
    printf("  of 64 x 64: %d in the large picture, %d in the small one\n", red[0], red[1]);
    CHECK(red[0] > 0 && red[1] > red[0] * 10);
}
static void test_hd_leaves_thin_out_before_the_camera() {
    g2r::HdLod leaf = HdQuad(1e9f, 50), wood = leaf;
    leaf.subs[0].alphaMode = WORLD_ALPHA_TEST;
    int seen[2][3] = {}, low[2] = {};
    auto forget = [] { auto w = MakeWorld(6199, 90, 0, 0); CHECK(g2r::LoadWorld(w.data(), w.size())); };   // else level 6100 stays, with its other wall
    forget();
    for (int cut = 0; cut < 2; ++cut) {
        HdScene s(cut ? "QUAD_L" : "QUAD_W", {cut ? leaf : wood}, 4, 6, 900);
        s.seeTo = 2000;
        CHECK(s.Settle(true, 1));
        int k = 0, green0;
        s.in.world[14] = 100;                      // a low plant, a metre away: whole, as the game's own
        s.Draw(true);
        s.Count(g_hdTargets, &low[cut], &green0);
        s.in.world[5] = 20;                        // from here on as high as a tree
        for (float z : {60.0f, 200.0f, 400.0f}) {
            s.in.world[14] = z;
            s.Draw(true);
            int green;
            s.Count(g_hdTargets, &seen[cut][k], &green);
            s.Draw(true);
            CHECK(green == 0);
            ++k;
        }
        s.in.world[14] = 60;                       // the same while the game fades the whole thing
        s.in.transparency = 0.3f;
        s.Draw(true);
        uint32_t c = 0; float d = 0;
        CHECK(g2r::ReadBack(32, 32, &c, &d));
        CHECK(cut ? (c >> 8 & 255) > 250 : (c >> 8 & 255) < 100);   // red over a white wall, or the wall alone
    }
    printf("  leaves %d %d %d, wood %d %d %d\n", seen[1][0], seen[1][1], seen[1][2], seen[0][0], seen[0][1], seen[0][2]);
    CHECK(low[1] == low[0] && low[0] > 500);
    CHECK(seen[1][0] == 0 && seen[0][0] > 2500);
    CHECK(seen[1][1] > seen[0][1] / 4 && seen[1][1] < seen[0][1] * 3 / 4);
    CHECK(seen[1][2] == seen[0][2] && seen[0][2] > 50);
    forget();
}
static void test_hd_of_another_mesh_not_used() {   // the pack was made from another version of the model
    HdScene s("QUAD_C", {HdQuad(1e9f, 50)}, 5, 6);
    for (int i = 0; i < 40; ++i, Sleep(5)) s.Draw(true);
    CHECK(Ch(s.Draw(true, 1), 1) == 255);
}
static void test_hd_unusable_texture_keeps_original() {   // a file with another texture in it, one the card refuses
    for (int k = 0; k < 2; ++k) {
        HdScene s(k ? "QUAD_G" : "QUAD_F", {HdQuad(1e9f, 50)});
        g2r::HdClose();
        const std::wstring d = HdFolder(), n = k ? L"QUAD_G" : L"QUAD_F";
        const std::string t = k ? "QUAD_G_RED" : "QUAD_F_RED";
        Put(d + L"\\meshes\\" + n + L".g2hd", HdFile(k ? "QUAD_G" : "QUAD_F", 4, 6, {HdQuad(1e9f, 50)}, t.c_str()));
        Put(d + L"\\textures\\" + n + L"_RED.g2t", HdTexFile(k ? t.c_str() : "SOMETHING_ELSE", 0xFFFF0000, k ? 77 : G2TEX_BGRA8));
        g2r::HdOpen(d.c_str());
        for (int i = 0; i < 40; ++i, Sleep(5)) s.Draw(true);
        const uint32_t c = s.Draw(true, 1);
        printf("  %08X\n", c);
        CHECK(Ch(c, 1) == 255 && Ch(c, 0) < 50);
    }
}
static void test_hd_fading_object_stays_detailed() {
    HdScene s("QUAD_D", {HdQuad(1e9f, 50)});
    CHECK(s.Settle(true, 1));
    s.in.transparency = 0.3f;
    const uint32_t c = s.Draw(true);
    printf("  fading %08X\n", c);
    CHECK(Ch(c, 0) > 200 && Near(Ch(c, 1), 77, 3));   // red over the white level; the simple one is green
}
static void test_hd_rays_meet_original() {
    if (!g2r::RaysReady()) { printf("  no ray tracing here\n"); return; }
    HdScene s("QUAD_E", {HdQuad(1e9f, 5)});   // the detailed one is much smaller: only the simple one reaches the corners
    s.Settle(true, 1);
    g2r::WantRays(true);
    s.Draw(true); s.Draw(true);
    std::vector<g2r::RtHit> rays(64 * 64);
    CHECK(g2r::ReadBackRays(64, rays.data()));
    CHECK(fabsf(rays[32 * 64 + 45].t - 80) < 0.5f);
    g2r::WantRays(false);
}

// A quad 80 cm in front of SeaPacket's camera, facing it.
static VobInstance BeforeTheSea(uint32_t meshId) {
    VobInstance in = InstanceAt(meshId, 0, 0xFFFFFFFF);
    const float s = 0.5f, c = 0.8660254f;
    in.world[5] = c; in.world[6] = s; in.world[9] = -s; in.world[10] = c;
    in.world[13] = 300 - 80 * s; in.world[14] = 80 * c;
    return in;
}
static void test_water_shows_behind_a_fading_object() {
    Targets t = MakeTargets(97, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 97, 128, 128));
    auto w = MakeSea(110, WATER_LAKE, 0, 0xFFFF2020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6005, 0xFF404040);
    PutMesh(0x8107, 110, 0x6005);
    VobInstance in = BeforeTheSea(0x8107);
    in.transparency = 0.9f;
    FramePacket p = SeaPacket(110);
    IdentityLut(p);
    uint32_t water = 0, through = 0, bed = 0; float d = 0;
    CHECK(g2r::RenderFrame(p) && g2r::ReadBack(64, 46, &water, &d));
    p.instanceCount = 1;
    CHECK(g2r::RenderFrame(p, &in) && g2r::ReadBack(64, 46, &through, &d));
    p.water = 0;
    CHECK(g2r::RenderFrame(p, &in) && g2r::ReadBack(64, 46, &bed, &d));
    printf("  water %08X, behind the object %08X, without water %08X\n", water, through, bed);
    CHECK(abs(Ch(through, 0) - Ch(water, 0)) < 30 && Ch(bed, 0) - Ch(through, 0) > 40);
}
static void test_no_outline_on_water_beside_an_object() {   // the depth was read from the pixel to the left
    auto w = MakeSea(111, WATER_LAKE, 0, 0xFFFF2020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6005, 0xFF404040);
    PutMesh(0x8107, 111, 0x6005);
    VobInstance in = BeforeTheSea(0x8107);
    FramePacket p = SeaPacket(111);
    IdentityLut(p);
    uint32_t open[128], beside[128]; float d0[128], d[128];
    CHECK(g2r::RenderFrame(p));
    for (uint32_t x = 64; x < 128; ++x) CHECK(g2r::ReadBack(x, 46, &open[x], &d0[x]));
    p.instanceCount = 1;
    CHECK(g2r::RenderFrame(p, &in));
    for (uint32_t x = 64; x < 128; ++x) CHECK(g2r::ReadBack(x, 46, &beside[x], &d[x]));
    uint32_t edge = 64;
    while (edge < 127 && d[edge] != d0[edge]) ++edge;
    const int off = abs(Ch(beside[edge], 0) - Ch(open[edge], 0));
    printf("  edge at %u: %08X beside the object, %08X without it\n", edge, beside[edge], open[edge]);
    CHECK(edge > 70 && edge < 120 && off < 12);
}
static void test_half_scale_fills_the_output() {
    Targets t = MakeTargets(98, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 98, 128, 128));
    auto w = MakeSea(112, WATER_LAKE, 0, 0xFFFF8020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(112);
    IdentityLut(p);
    p.water = 0;
    const uint32_t at[5][2] = {{2, 60}, {125, 60}, {64, 70}, {2, 125}, {125, 125}};   // three on the bed, two off it
    uint32_t c[5]; float d[5];
    for (int pass = 0; pass < 3; ++pass) {                    // full size, half, full again
        p.renderScale = pass == 1 ? 0.5f : 0;
        CHECK(g2r::RenderFrame(p));
        CHECK(g2r::RenderWidth() == (pass == 1 ? 64u : 128u) && g2r::RenderHeight() == g2r::RenderWidth());
        for (int i = 0; i < 5; ++i) {
            uint32_t k = 0; float z = 0;
            CHECK(g2r::ReadBack(at[i][0], at[i][1], &k, &z));
            if (!pass) { c[i] = k; d[i] = z; CHECK((z < 1) == (i < 3) && (Ch(k, 0) > 100) == (i < 3)); continue; }
            for (int ch = 0; ch < 4; ++ch) CHECK(Near(Ch(k, ch), Ch(c[i], ch), 3));
            CHECK(fabsf(z - d[i]) < 0.001f);
        }
    }
    p.renderScale = 0.5f; p.water = 1; p.sky = SkyAt(12, 1, 0);   // every pass at the small size
    CHECK(g2r::RenderFrame(p));
    p.renderScale = 0.01f;                                    // nonsense is held to a third
    CHECK(g2r::RenderFrame(p) && g2r::RenderWidth() == 43);
}
// A fading object: coverage = its opacity, colour premultiplied, depth written; a nearer solid object hides it.
static void test_nearly_gone_vob_leaves_depth_alone() {   // else the game's water behind it is cut out
    PutTexture(0x6003, 0xFF4080FF);
    PutMesh(0x8106, 60, 0x6003);
    VobInstance in[1] = {InstanceAt(0x8106, 80, 0xFFFFFFFF)};
    uint32_t c = 0; float behind = 0, d = 0;
    in[0].transparency = 0.8f;
    CHECK(g2r::RenderFrame(VobPacket(60, 0), in));
    CHECK(g2r::ReadBack(32, 32, &c, &behind));
    CHECK(g2r::RenderFrame(VobPacket(60, 1), in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(behind - DepthAt(80)) > 0.001f && d == behind);
}
static bool TargetsOpen();
static void test_far_tree_dissolves() {   // solid pixels, fewer and fewer: lit and misty like every other tree
    CHECK(TargetsOpen());
    if (g_only) { auto w = MakeWorld(60, 90, 0xFF0000FF, 0); CHECK(g2r::LoadWorld(w.data(), w.size())); }
    PutTexture(0x6003, 0xFF4080FF);
    PutMesh(0x8106, 60, 0x6003);
    VobInstance in[1] = {InstanceAt(0x8106, 80, 0xFFFFFFFF)};
    in[0].flags = VOB_FAR;
    int seen[4];
    const float gone[4] = {0, 0.25f, 0.75f, 1};
    for (int k = 0; k < 4; ++k) {
        in[0].transparency = gone[k];
        CHECK(g2r::RenderFrame(VobPacket(60, 1), in));
        seen[k] = 0;
        for (int y = 28; y < 36; ++y) for (int x = 28; x < 36; ++x) { uint32_t c = 0; float d = 0; CHECK(g2r::ReadBack(x, y, &c, &d)); seen[k] += fabsf(d - DepthAt(80)) < 0.001f; }
    }
    printf("  of 64 pixels: %d %d %d %d\n", seen[0], seen[1], seen[2], seen[3]);
    CHECK(seen[0] == 64 && seen[1] == 48 && seen[2] == 16 && seen[3] == 0);
}
static void test_fading_vob_blends_and_writes_depth() {
    PutTexture(0x6003, 0xFF4080FF);
    PutMesh(0x8106, 60, 0x6003);
    VobInstance in[2] = {InstanceAt(0x8106, 80, 0xFFFFFFFF), InstanceAt(0x8106, 60, 0xFFFFFFFF)};
    in[0].transparency = 0.5f;
    CHECK(g2r::RenderFrame(VobPacket(60, 1), in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    printf("  fading %08X depth %f\n", c, d);
    CHECK(fabsf(d - DepthAt(80)) < 0.001f);
    in[0].transparency = 0;
    CHECK(g2r::RenderFrame(VobPacket(60, 1), in));
    uint32_t solid = 0;
    CHECK(g2r::ReadBack(32, 32, &solid, &d));
    in[0].transparency = 0.999f;
    CHECK(g2r::RenderFrame(VobPacket(60, 1), in));
    uint32_t gone = 0;
    CHECK(g2r::ReadBack(32, 32, &gone, &d));
    for (int k = 0; k < 3; ++k) CHECK(Near(Ch(c, k), (Ch(solid, k) + Ch(gone, k)) / 2, 3));   // halfway between
    in[0].transparency = 0.5f;
    CHECK(g2r::RenderFrame(VobPacket(60, 2), in));
    uint32_t hidden = 0;
    CHECK(g2r::ReadBack(32, 32, &hidden, &d));
    CHECK(hidden == solid && fabsf(d - DepthAt(60)) < 0.001f);
}
static void PutShinyMesh(uint32_t id, uint32_t worldSeq, uint32_t texId, float shine) {
    MeshRecord r;
    auto b = MeshPayload(texId, WORLD_OPAQUE, &r, id, worldSeq);
    MeshSub s;
    memcpy(&s, b.data() + b.size() - sizeof(s), sizeof(s));
    s.shine = shine;
    memcpy(b.data() + b.size() - sizeof(s), &s, sizeof(s));
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), b.data(), b.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
}
static void test_leaf_seen_from_behind_is_lit() {   // a leaf card is lit on the side you see; a solid part is not
    PutTexture(0x6005, 0xFFFFFFFF);
    PutMesh(0x8109, 60, 0x6005, WORLD_ALPHA_TEST);
    PutMesh(0x810A, 60, 0x6005, WORLD_OPAQUE);
    for (int k = 0; k < 2; ++k) {
        VobInstance in = InstanceAt(0x8109 + k, 80, 0xFF000000);
        in.world[0] = in.world[10] = -1;         // turned round: its normal points away from the camera
        in.numLights = 1;
        in.lights[0].type = VOBLIGHT_DIRECTIONAL;
        in.lights[0].dir[2] = 1;
        in.lights[0].color[0] = in.lights[0].color[1] = in.lights[0].color[2] = 0.5f;
        CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
        uint32_t c = 0; float d = 0;
        CHECK(g2r::ReadBack(32, 32, &c, &d));
        CHECK(k == 0 ? Near(Ch(c, 0), 128, 2) : Ch(c, 0) <= 1);
    }
}
static void test_shiny_part_reflects_the_sky() {
    PutTexture(0x6004, 0xFF000000);              // a black object: only its reflection shows
    PutShinyMesh(0x8107, 60, 0x6004, 0);
    PutShinyMesh(0x8108, 60, 0x6004, 0.5f);
    uint32_t c[2] = {}; float d = 0;
    for (int k = 0; k < 2; ++k) {
        VobInstance in = InstanceAt(0x8107 + k, 80, 0xFFFFFFFF);
        FramePacket p = VobPacket(60, 1);
        p.fog.color = 0xFF8080FF;
        CHECK(g2r::RenderFrame(p, &in));
        CHECK(g2r::ReadBack(32, 32, &c[k], &d));
    }
    printf("  shine off %08X on %08X\n", c[0], c[1]);
    CHECK((c[0] & 0xFFFFFF) == 0 && Ch(c[1], 2) >= 8 && Ch(c[1], 2) <= 100 && Ch(c[1], 2) >= Ch(c[1], 0));
}
static void test_glass_part_blends_without_depth() {
    PutTexture(0x6002, 0xFFFFFFFF);
    PutMesh(0x8105, 60, 0x6002, WORLD_BLEND);
    VobInstance in[2] = {InstanceAt(0x8105, 70, 0xFFFFFFFF), InstanceAt(0x8001, 80, 0xFF000000)};
    CHECK(g2r::RenderFrame(VobPacket(60, 2), in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    printf("  glass over black %08X depth %f\n", c, d);
    CHECK(Ch(c, 3) == 255 && fabsf(d - DepthAt(80)) < 0.001f);
    int top = 0;
    for (int k = 0; k < 3; ++k) top = (std::max)(top, (int)Ch(c, k));
    CHECK(top >= 40 && top <= 68);                           // a quarter of the lit texture
}

static void test_vob_lighting_matches_fixed_function() {
    // one point light 50 in front of the quad's centre; D3D7 lights per vertex: each corner is 86.6 away,
    // N.L = 50 / 86.6, attenuation 1 / (0.04 * 86.6); the centre interpolates four equal corners
    VobInstance in = InstanceAt(0x8001, 80, 0x00000000);
    in.numLights = 1;
    VobLight& l = in.lights[0];
    l.type = VOBLIGHT_POINT;
    l.color[0] = 1; l.color[1] = 0.5f; l.color[2] = 0.25f;
    l.pos[2] = 30;
    l.range = 1000;
    l.att[1] = 0.04f;
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    const float dist = sqrtf(3 * 50.0f * 50.0f), k = (50 / dist) / (0.04f * dist);
    CHECK(Near(Ch(c, 0), (int)(255 * k + 0.5f), 2) && Near(Ch(c, 1), (int)(255 * 0.5f * k + 0.5f), 2) &&
          Near(Ch(c, 2), (int)(255 * 0.25f * k + 0.5f), 2));
    printf("  centre %08X (want %d %d %d)\n", c, (int)(255 * k + 0.5f), (int)(127.5f * k + 0.5f), (int)(63.75f * k + 0.5f));
    l.range = 80;                                  // the corners are out of range: unlit
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) <= 1 && Ch(c, 1) <= 1 && Ch(c, 2) <= 1 && Ch(c, 3) == 255);
    l.type = VOBLIGHT_DIRECTIONAL;                 // shining along +z onto the quad (normal -z): fully lit
    l.dir[0] = 0; l.dir[1] = 0; l.dir[2] = 1;
    CHECK(g2r::RenderFrame(VobPacket(60, 1), &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(Ch(c, 0) == 255 && Near(Ch(c, 1), 128, 1) && Near(Ch(c, 2), 64, 1));
    printf("  directional %08X\n", c);
}

static void test_vob_alpha_test_uses_reference() {
    PutTexture(0x6002, 0x9FFFFFFF);                // alpha 159
    PutMesh(0x8002, 60, 0x6002, WORLD_ALPHA_TEST);
    VobInstance in = InstanceAt(0x8002, 80, 0xFFFFFFFF);
    FramePacket p = VobPacket(60, 1);
    p.alphaRef = 176;                              // cut
    CHECK(g2r::RenderFrame(p, &in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(d - DepthAt(90)) < 1e-5f);
    p.alphaRef = 100;                              // kept
    CHECK(g2r::RenderFrame(p, &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(d - DepthAt(80)) < 1e-5f);
}

static void test_vobs_occluded_by_world_depth() {
    auto w = MakeWorld(61, 20, 0xFF0000FF, 0);     // world in front of the vob
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0x8003, 61, 0x6001);
    VobInstance in = InstanceAt(0x8003, 80, 0xFFFFFFFF);
    CHECK(g2r::RenderFrame(VobPacket(61, 1), &in));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(fabsf(d - DepthAt(20)) < 1e-5f);
    FramePacket stale = VobPacket(61, 1);          // the packet asks for another world: no world, no vobs
    stale.worldSeq = 99;
    CHECK(g2r::RenderFrame(stale, &in));
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    CHECK(d == 1.0f);
}

static float Tm(float x, float exposure = 1.0f, bool filmic = true) { float i[3] = {x, x, x}, o[3]; TonemapRef(i, exposure, filmic, o); return o[0]; }

// ---- Phase 1D Task 5: models (GPU skinning)
static void NodeAt(float m[12], float tx, float ty, float tz) {   // engine 3x4 rows, translation in column 3
    memset(m, 0, 48); m[0] = m[5] = m[10] = 1; m[3] = tx; m[7] = ty; m[11] = tz;
}
// The quad as a skinned mesh: corners +-50 at z = 0, normal -z; weights[k] on nodes[k] for every corner.
static void PutSkinQuad(uint32_t id, uint32_t worldSeq, uint32_t texId, std::initializer_list<std::pair<uint8_t, float>> wts) {
    SkinVertex v[4] = {};
    const float p[4][2] = {{-50, -50}, {-50, 50}, {50, 50}, {50, -50}};
    for (int i = 0; i < 4; ++i) {
        int k = 0;
        for (const auto& w : wts) {
            v[i].node[k] = w.first; v[i].weight[k] = w.second;
            v[i].local[k][0] = p[i][0]; v[i].local[k][1] = p[i][1];
            v[i].localNrm[k][2] = -1;
            ++k;
        }
        v[i].uv[0] = (float)(i >= 2); v[i].uv[1] = (float)(i == 1 || i == 2);
    }
    const uint32_t ix[6] = {0, 1, 2, 0, 2, 3};
    const MeshSub sub = {texId, WORLD_OPAQUE, 0, 6};
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    MeshRecord r = {id, worldSeq, 4, 6, 1, (uint32_t)(sizeof(v) + sizeof(ix) + sizeof(sub)), MESH_SKINNED, 0};
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), v, sizeof(v));
    memcpy(data + sizeof(r) + sizeof(v), ix, sizeof(ix));
    memcpy(data + sizeof(r) + sizeof(v) + sizeof(ix), &sub, sizeof(sub));
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
}
struct ModelSlotBuf {
    std::vector<uint8_t> b = std::vector<uint8_t>((size_t)G2ModelSlotBytes());
    ModelInstance* inst() { return (ModelInstance*)b.data(); }
    float* nodes() { return (float*)(b.data() + (size_t)kG2MaxModels * sizeof(ModelInstance)); }
    float* morph() { return (float*)(b.data() + (size_t)kG2MaxModels * sizeof(ModelInstance) + (size_t)kG2MaxNodes * 48); }
};
static ModelInstance ModelAt(float z) {
    ModelInstance in = {};
    in.world[0] = in.world[5] = in.world[10] = in.world[15] = 1;
    in.world[14] = z;
    in.ambient = 0xFFFFFFFF;
    in.flags = MODEL_DRAWN;
    in.scale = 1;
    return in;
}
static float CentreDepth(const FramePacket& p, const VobInstance* vobs, const uint8_t* models) {
    CHECK(g2r::RenderFrame(p, vobs, models));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(32, 32, &c, &d));
    printf("  centre %08X depth %.6f\n", c, d);
    return d;
}

static void test_skin_single_node_moves_with_node() {
    PutTexture(0x6101, 0xFFFFFFFF);
    auto w = MakeWorld(71, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutSkinQuad(0x9101, 71, 0x6101, {{0, 1.0f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].skin[0] = 0x9101; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
    NodeAt(s.nodes(), 1000, 0, 0);                 // the node moved far to the side: the quad goes with it
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(90)) < 1e-5f);
    s.inst()[0].flags = 0;                         // known, not drawn
    NodeAt(s.nodes(), 0, 0, 0);
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(90)) < 1e-5f);
    SkinVertex v = {};
    v.weight[0] = 1; v.local[0][0] = 3; v.localNrm[0][2] = -1;
    float n[1][12];
    NodeAt(n[0], 10, 20, 30);
    const g2r::Float3 q = g2r::SkinPosRef(v, n, 0);
    CHECK(q.x == 13 && q.y == 20 && q.z == 30);
}

// ---- Phase 3: the scene the rays see. ReadBackRays: one ray through the centre of each of n x n pixels, t in view-space z.
static float ViewZ(float depth) { return kNear * kFar / (kFar - depth * (kFar - kNear)); }
static bool RaysSeeWhatIsDrawn(const char* what, uint32_t* kinds) {   // compares every fourth pixel with the drawn depth
    std::vector<g2r::RtHit> rays(64 * 64);
    if (!g2r::ReadBackRays(64, rays.data())) { printf("  %s: no rays\n", what); return false; }
    int wrong = 0, hits = 0;
    for (uint32_t y = 2; y < 64; y += 4)
        for (uint32_t x = 2; x < 64; x += 4) {
            uint32_t c = 0; float d = 0;
            CHECK(g2r::ReadBack(x, y, &c, &d));
            const g2r::RtHit& h = rays[y * 64 + x];
            if (h.t > 0) { ++hits; *kinds |= h.mask; }
            const bool same = d == 1.0f ? h.t < 0 : h.t > 0 && fabsf(h.t / ViewZ(d) - 1) < 0.001f;
            if (!same && ++wrong <= 3) printf("  %s: at %u %u the ray says %.4f, the picture %.4f\n", what, x, y, h.t, ViewZ(d));
        }
    printf("  %s: %d of 256 rays hit, %d differ\n", what, hits, wrong);
    return wrong == 0 && hits > 20;
}
static void test_ray_hits_level_object_and_character() {
    if (!g2r::RtAvailable()) { printf("  no ray tracing on this card - skipped\n"); return; }
    g2r::WantRays(true);
    auto w = MakeWorld(400, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0xA001, 400, 0);
    PutSkinQuad(0xA101, 400, 0, {{0, 0.5f}, {1, 0.5f}});
    PutMesh(0xA003, 400, 0);
    VobInstance in = InstanceAt(0xA001, 70, 0xFFFFFFFF);
    in.world[0] = 0.4f; in.world[2] = 0.3f; in.world[8] = -0.3f; in.world[10] = 0.4f; in.world[12] = -45;   // turned, smaller, to the left
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(60);
    s.inst()[0].scale = 0.5f; s.inst()[0].world[12] = 25;
    s.inst()[0].skin[0] = 0xA101; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 3; s.inst()[0].modelId = 77;
    s.inst()[0].rigid[0][0] = 0xA003; s.inst()[0].rigid[0][1] = 2; s.inst()[0].rigidCount = 1;
    NodeAt(s.nodes(), 0, 10, 0); NodeAt(s.nodes() + 12, 0, 30, 4); NodeAt(s.nodes() + 24, 0, -70, -20);
    FramePacket p = VobPacket(400, 1);
    p.modelCount = 1;
    uint32_t kinds = 0;
    CHECK(g2r::RenderFrame(p, &in, s.b.data()));
    CHECK(RaysSeeWhatIsDrawn("first frame", &kinds));
    CHECK(kinds == 7);                                   // level, object and character were all hit
    in.world[13] = 30; NodeAt(s.nodes(), 0, -20, 0); s.inst()[0].world[12] = 10;   // everything moves
    CHECK(g2r::RenderFrame(p, &in, s.b.data()));
    CHECK(RaysSeeWhatIsDrawn("after moving", &kinds));
    p.instanceCount = 0; p.modelCount = 0;
    kinds = 0;
    CHECK(g2r::RenderFrame(p));
    CHECK(RaysSeeWhatIsDrawn("level alone", &kinds) && kinds == 1);
    for (int i = 0; i < 6; ++i) CHECK(g2r::RenderFrame(p));   // the level's structure is made smaller meanwhile
    CHECK(RaysSeeWhatIsDrawn("later", &kinds));
    g2r::WantRays(false);
}
struct GPixel { uint32_t albedo = 0; float n[3] = {}; };
static GPixel GAt(uint32_t x, uint32_t y) { GPixel g; CHECK(g2r::ReadBackGBuffer(x, y, &g.albedo, g.n)); return g; }
static bool IsColour(uint32_t rgba, int r, int g, int b) { return Near(Ch(rgba, 0), r, 1) && Near(Ch(rgba, 1), g, 1) && Near(Ch(rgba, 2), b, 1); }
static void test_gbuffer_holds_texture_and_normal() {
    if (!g2r::RtAvailable()) return;
    g2r::WantRays(true);
    auto w = MakeWorld(410, 90, 0xFF101010, 0x7B02);              // baked nearly black: it must not matter
    CHECK(g2r::LoadWorld(w.data(), w.size()));                   // lets go of textures the level does not use
    PutTexture(0x7B02, 0xFF3366CC); PutTexture(0x7B04, 0xFF20C040); PutTexture(0x7B06, 0xFFC08040);
    PutMesh(0xA010, 410, 0x7B04);
    PutSkinQuad(0xA110, 410, 0x7B06, {{0, 1.0f}});
    VobInstance in = InstanceAt(0xA010, 70, 0xFF000000);
    in.world[0] = 0.24f; in.world[2] = 0.18f; in.world[8] = -0.6f; in.world[10] = 0.8f; in.world[5] = 0.3f; in.world[12] = -45; in.world[13] = -40;
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(60);
    s.inst()[0].scale = 0.2f; s.inst()[0].world[12] = 45; s.inst()[0].world[13] = -40; s.inst()[0].ambient = 0;
    s.inst()[0].skin[0] = 0xA110; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 1; s.inst()[0].modelId = 78;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(410, 1);
    p.modelCount = 1;
    CHECK(g2r::RenderFrame(p, &in, s.b.data()));
    const GPixel level = GAt(32, 32), object = GAt(32 - 20, 32 + 18), man = GAt(32 + 24, 32 + 21);
    for (const GPixel& g : {level, object, man}) printf("  %08X normal %.2f %.2f %.2f\n", g.albedo, g.n[0], g.n[1], g.n[2]);
    CHECK(IsColour(level.albedo, 0x33, 0x66, 0xCC) && level.n[2] < -0.99f);
    CHECK(IsColour(object.albedo, 0x20, 0xC0, 0x40) && fabsf(object.n[0] - 0.6f) < 0.01f && fabsf(object.n[2] + 0.8f) < 0.01f);
    CHECK(IsColour(man.albedo, 0xC0, 0x80, 0x40) && man.n[2] < -0.99f);
    CHECK((Ch(level.albedo, 3) & 3) == 0 && (Ch(object.albedo, 3) & 3) == 0 && (Ch(man.albedo, 3) & 3) == 3);
    for (int i = 0; i < 3; ++i) { in.world[i] = -in.world[i]; in.world[8 + i] = -in.world[8 + i]; }   // turned round: seen from behind
    CHECK(g2r::RenderFrame(p, &in, s.b.data()));
    CHECK(GAt(32 - 20, 32 + 18).n[2] < -0.79f);                    // the side one sees counts
    g2r::WantRays(false);
}
static void test_gbuffer_marks_grass() {
    if (!g2r::RtAvailable()) return;
    auto w = MakeWorld(411, 10, 0xFFFFFFFF, 0);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
    const float q[3][3] = {{-300, -20, -100}, {300, -20, -100}, {0, -20, 400}};
    for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].nrm[1] = 1; v[i].nrm[2] = 0; }
    ((WorldMaterial*)(w.data() + h.matOffset))->clutter = 1;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x9105, 0xFF008000);
    PutMesh(0x9205, 411, 0x9105);
    FramePacket p = Packet(64, 64, 411);
    p.clutterDensity = 40; p.clutterRadius = 300; p.clutterMesh[1] = 0x9205;
    g2r::WantRays(true);
    CHECK(g2r::RenderFrame(p));
    int grass = 0, wrong = 0;
    for (int y = 2; y < 64; y += 6) for (int x = 2; x < 64; x += 6) {
        const GPixel g = GAt(x, y);
        if ((Ch(g.albedo, 3) & 3) != 2) continue;
        ++grass;
        wrong += Ch(g.albedo, 0) > 2 || Ch(g.albedo, 1) < 60 || g.n[1] < 0.99f;
    }
    printf("  %d samples of grass, %d wrong\n", grass, wrong);
    CHECK(grass > 4 && !wrong);
    g2r::WantRays(false);
}
static FramePacket Next(FramePacket p);
// Phase 3: a grey wall at depth 90 that fills the picture
static std::vector<uint8_t> WallWorld(uint32_t seq, uint32_t baked) {
    auto w = MakeWorld(seq, 90, baked, 0);
    WorldVertex* v = (WorldVertex*)(w.data() + ((WorldHeader*)w.data())->vtxOffset);
    const float at[3][3] = {{-900, -300, 90}, {0, 900, 90}, {900, -300, 90}};
    for (int i = 0; i < 3; ++i) memcpy(v[i].pos, at[i], 12);
    return w;
}
struct Lit { float r = 0, g = 0, b = 0; };
static float Bright(const Lit& l) { return (l.r + l.g + l.b) / 3; }
// A test run by itself opens its own picture; among the others the one that is open stays.
static bool TargetsOpen() {
    static Targets own;
    if (g_only && !own.preview.h) { own = MakeTargets(611, 64, 64); CHECK(g2r::OpenTargets(GetCurrentProcessId(), 611, 64, 64)); }
    return !g_only || own.preview.h;
}
static uint32_t g_quality = RAYS_MEDIUM;                // what LightAt and SmoothAt draw with
static std::vector<Lit> LightAt(FramePacket p, const VobInstance* in, const WorldLight* lights, uint32_t count, const std::vector<std::array<int, 2>>& px, int frames = 48, const uint8_t* models = nullptr) {
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    if (count) memcpy(G2SlotLights(slot.data()), lights, count * sizeof(WorldLight));
    p.lightCount = count;
    p.rays = g_quality;
    std::vector<Lit> sum(px.size());
    for (int f = 0; f < frames; ++f) {
        CHECK(g2r::RenderFrame(Next(p), in, models, nullptr, slot.data()));
        for (size_t i = 0; i < px.size(); ++i) {
            float c[3] = {};
            CHECK(g2r::ReadBackLight(px[i][0], px[i][1], c));
            sum[i].r += c[0] / frames; sum[i].g += c[1] / frames; sum[i].b += c[2] / frames;
        }
    }
    return sum;
}
// The light as the picture uses it, after some frames of the same view
static std::vector<Lit> SmoothAt(FramePacket p, const VobInstance* in, const WorldLight* lights, uint32_t count, const std::vector<std::array<int, 2>>& px, int frames) {
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    if (count) memcpy(G2SlotLights(slot.data()), lights, count * sizeof(WorldLight));
    p.lightCount = count;
    p.rays = g_quality;
    for (int f = 0; f < frames; ++f) CHECK(g2r::RenderFrame(Next(p), in, nullptr, nullptr, slot.data()));
    std::vector<Lit> l(px.size());
    for (size_t i = 0; i < px.size(); ++i) {
        float c[3] = {};
        CHECK(g2r::ReadBackLight(px[i][0], px[i][1], c, true));
        l[i] = {c[0], c[1], c[2]};
    }
    return l;
}
static void test_wall_shadows_the_lamp() {
    if (!g2r::RtAvailable()) return;
    auto w = WallWorld(420, 0xFF101010);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0xA020, 420, 0);
    VobInstance in = InstanceAt(0xA020, 45, 0);
    in.world[0] = in.world[5] = 0.2f;                       // 20 cm wide: its shadow falls on x 40..80, y -20..20
    WorldLight lamp = {{-60, 0, 0}, 600, {1, 0.7f, 0.4f}, 7};
    const auto l = LightAt(VobPacket(420, 1), &in, &lamp, 1, {{53, 32}, {53, 14}});
    printf("  in the shadow %.3f, beside it %.3f %.3f %.3f\n", l[0].r, l[1].r, l[1].g, l[1].b);
    CHECK(l[1].r > 0.05f && l[1].r > l[1].g && l[1].g > l[1].b);
    CHECK(l[0].r < 0.02f * l[1].r);
    lamp.pos[2] = 100;                                      // behind the wall
    CHECK(g2r::LoadWorld(WallWorld(421, 0xFF101010).data(), w.size()));   // no light left from before
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0xA020, 420, 0);
    const auto dark = LightAt(VobPacket(420, 0), nullptr, &lamp, 1, {{53, 14}}, 8);
    CHECK(dark[0].r == 0);
    uint32_t lit = 0, unlit = 0; float d;                  // and the picture shows it
    lamp.pos[2] = 0;
    LightAt(VobPacket(420, 1), &in, &lamp, 1, {{53, 14}}, 4);
    CHECK(g2r::ReadBack(53, 14, &lit, &d) && g2r::ReadBack(53, 32, &unlit, &d));
    printf("  picture: %08X in the light, %08X in the shadow\n", lit, unlit);
    CHECK(Ch(lit, 0) > Ch(unlit, 0) + 20);
}
static void test_hd_shape_inside_the_simple_one_is_lit() {   // the rays meet the simple shape, 5 cm in front of what is drawn: it must not shadow that
    if (!g2r::RtAvailable()) return;
    g2r::HdLod l[2] = {HdQuad(1e5f, 50, 5), HdQuad(1e9f, 50)};
    for (auto& x : l) x.subs[0].texId = 0x10000;
    HdScene s("SUNKEN", {l[0], l[1]});
    for (int i = 0; i < 100; ++i, Sleep(5)) s.Draw(true);
    s.Draw(true, 1); s.Draw(true);
    WorldLight lamp = {{-60, 0, 0}, 900, {1, 1, 1}, 7};
    float r[2];
    for (int on = 0; on < 2; ++on) {
        s.Draw(on, 1); s.Draw(on, 1);
        FramePacket p = VobPacket(6100, 1);
        p.highDetail = on;
        r[on] = LightAt(p, &s.in, &lamp, 1, {{37, 20}})[0].r;
    }
    printf("  the game's own %.3f, the sunken one %.3f\n", r[0], r[1]);
    {
        g2r::HdModel m; std::string why; const std::wstring f = HdFolder() + L"\\meshes\\SUNKEN.g2hd";
        Put(f, HdFile("SUNKEN", 4, 6, {l[0], l[1]}, "X"));
        CHECK(g2r::HdRead(f.c_str(), &m, &why) && fabsf(m.inside - 5) < 0.1f);
        printf("  %.2f cm inside\n", m.inside);
    }
    CHECK(r[0] > 0.02f && r[1] > 0.7f * r[0]);
}
static void test_hd_stone_keeps_the_shadow_of_a_small_thing() {   // lying on it, 5 cm high
    if (!g2r::RtAvailable()) return;
    g2r::HdLod l = HdQuad(1e9f, 50);
    l.subs[0].texId = 0x10000;
    HdScene s("STONE", {l});
    for (int i = 0; i < 100; ++i, Sleep(5)) s.Draw(true);
    s.Draw(true, 1); s.Draw(true);
    PutMesh(0x8102, 6100, 0);
    VobInstance in[2] = {s.in, InstanceAt(0x8102, 75, 0)};
    in[1].world[0] = in[1].world[5] = 0.16f;               // 16 cm wide; its shadow lies 10 cm to the right
    WorldLight lamp = {{-160, 0, 0}, 900, {1, 1, 1}, 7};
    float r[2];
    for (int on = 0; on < 2; ++on) {
        s.Draw(on, 1); s.Draw(on, 1);                      // the clock stands still in between
        FramePacket p = VobPacket(6100, 2);
        p.highDetail = on;
        const auto a = LightAt(p, in, &lamp, 1, {{37, 32}, {37, 12}});
        printf("  detail %d: in the shadow %.3f, beside it %.3f\n", on, a[0].r, a[1].r);
        CHECK(a[1].r > 0.02f);
        r[on] = a[0].r / a[1].r;
    }
    CHECK(r[0] < 0.1f && r[1] < 0.1f);
}
// A level of rectangles, each shown on the side of u x v
struct Pane { float at[3], u[3], v[3]; uint32_t tex; };
static std::vector<uint8_t> PaneWorld(uint32_t seq, const std::vector<Pane>& panes) {
    const uint32_t n = (uint32_t)panes.size();
    WorldHeader h = {};
    h.magic = G2WORLD_MAGIC; h.worldSeq = seq;
    h.vtxCount = 4 * n; h.idxCount = 6 * n; h.matCount = n; h.groupCount = n;
    h.vtxOffset = 128; h.idxOffset = h.vtxOffset + h.vtxCount * sizeof(WorldVertex);
    h.matOffset = h.idxOffset + (h.idxCount * 4 + 15) / 16 * 16; h.groupOffset = h.matOffset + n * sizeof(WorldMaterial);
    std::vector<uint8_t> b(h.groupOffset + n * sizeof(WorldGroup), 0);
    memcpy(b.data(), &h, sizeof(h));
    for (uint32_t i = 0; i < n; ++i) {
        const Pane& p = panes[i];
        float nrm[3];
        for (int k = 0; k < 3; ++k) nrm[k] = p.u[(k + 1) % 3] * p.v[(k + 2) % 3] - p.u[(k + 2) % 3] * p.v[(k + 1) % 3];
        const float len = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
        WorldVertex* v = (WorldVertex*)(b.data() + h.vtxOffset) + 4 * i;
        for (int c = 0; c < 4; ++c) {
            for (int k = 0; k < 3; ++k) { v[c].pos[k] = p.at[k] + (c & 1 ? p.u[k] : 0) + (c & 2 ? p.v[k] : 0); v[c].nrm[k] = nrm[k] / len; }
            v[c].color = 0xFF808080;
        }
        const uint32_t ix[6] = {4 * i, 4 * i + 2, 4 * i + 1, 4 * i + 1, 4 * i + 2, 4 * i + 3};
        memcpy(b.data() + h.idxOffset + 24 * i, ix, 24);
        const WorldMaterial m = {p.tex, WORLD_OPAQUE, 0, 0xFFFFFFFF, 0};
        memcpy(b.data() + h.matOffset + i * sizeof(m), &m, sizeof(m));
        const WorldGroup g = {i, 0, 6 * i, 6};
        memcpy(b.data() + h.groupOffset + i * sizeof(g), &g, sizeof(g));
    }
    return b;
}
// A room of 6 m around the camera; left and right are textures, window: the upper half of the right wall is open
static std::vector<Pane> Room(uint32_t left, uint32_t right, bool window = false) {
    const float s = 300, w = 600;
    return {{{-s, -s, -s}, {0, 0, w}, {w, 0, 0}, 0},                      // floor, up
            {{-s, s, -s}, {w, 0, 0}, {0, 0, w}, 0},                       // ceiling, down
            {{-s, -s, s}, {0, w, 0}, {w, 0, 0}, 0},                       // ahead
            {{-s, -s, -s}, {w, 0, 0}, {0, w, 0}, 0},                      // behind
            {{-s, -s, -s}, {0, w, 0}, {0, 0, w}, left},
            {{s, -s, -s}, {0, 0, w}, {0, window ? s : w, 0}, right}};
}
static FramePacket RoomPacket(uint32_t seq, bool sky) {
    FramePacket p = VobPacket(seq, 0);
    p.farPlane = 5000;
    p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
    if (sky) {
        p.sky = SkyAt(12);
        const float sun[3] = {-0.6f, 0.75f, 0.28f};                       // behind the wall opposite the window
        memcpy(p.sky.sunDir, sun, 12);
    }
    return p;
}
// ---- the air (air.h)
// A meadow with a black wall 25 m ahead; roof: 6 m up over the left half
static std::vector<uint8_t> NoGround(std::vector<uint8_t> w) {   // all of it trees to the ground map: thin haze, no mist
    const WorldHeader* h = (const WorldHeader*)w.data();
    for (uint32_t i = 0; i < h->matCount; ++i) ((WorldMaterial*)(w.data() + h->matOffset))[i].treePart = WORLD_BARK;
    return w;
}
static std::vector<Pane> Meadow(bool roof) {
    std::vector<Pane> p = {{{-6000, -170, -3000}, {0, 0, 9000}, {12000, 0, 0}, 0x4601}, {{-6000, -170, 2500}, {0, 4000, 0}, {12000, 0, 0}, 0x4601}};
    if (roof) p.push_back({{-6000, 600, -3000}, {0, 0, 5500}, {6000, 0, 0}, 0x4601});
    return p;
}
static FramePacket AirPacket(uint32_t seq, float air, float hour = 9) {
    FramePacket p = RoomPacket(seq, false);
    p.sky = SkyAt(hour);
    p.air = air; p.rays = RAYS_HIGH;
    return p;
}
static Rgb Seen(FramePacket p, int x, int y, int frames, const WorldLight* lamp = nullptr) {
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    if (lamp) { memcpy(G2SlotLights(slot.data()), lamp, sizeof(*lamp)); p.lightCount = 1; }
    for (int f = 0; f < frames; ++f) CHECK(g2r::RenderFrame(Next(p), nullptr, nullptr, nullptr, slot.data()));
    uint32_t c = 0; float d = 0;
    CHECK(g2r::ReadBack(x, y, &c, &d));
    return {(float)Ch(c, 0), (float)Ch(c, 1), (float)Ch(c, 2)};
}
static void test_air_shows_the_sun_and_its_shadows() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    const float sun[3] = {0.8f, 0.6f, 0};
    float l[2][2];                                   // [roof][left, right]
    for (int roof = 0; roof < 2; ++roof) {
        const auto w = NoGround(PaneWorld(4600 + roof, Meadow(roof != 0)));
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = AirPacket(4600 + roof, 4);
        memcpy(p.sky.sunDir, sun, 12);
        for (int side = 0; side < 2; ++side) l[roof][side] = Seen(p, side ? 52 : 11, 30, 40).lum();
        if (!roof) { p.air = 0; const float none = Seen(p, 32, 30, 4).lum(); printf("  no air %.0f;", none); CHECK(none < 4); }
    }
    printf(" open: left %.0f, right %.0f; a roof on the left: %.0f, %.0f\n", l[0][0], l[0][1], l[1][0], l[1][1]);
    CHECK(l[0][0] > 30 && l[0][1] > l[0][0]);            // brighter towards the sun
    CHECK(l[1][0] < 0.85f * l[0][0] && l[1][1] > 0.85f * l[0][1]);
}
static void test_air_glows_around_a_lamp_at_night() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    const auto w = NoGround(PaneWorld(4604, Meadow(false)));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const WorldLight fire = {{-500, 0, 1000}, 900, {1, 0.6f, 0.3f}, 3};
    const Rgb dark = Seen(AirPacket(4604, 4, 0), 16, 32, 40), lit = Seen(AirPacket(4604, 4, 0), 16, 32, 60, &fire), other = Seen(AirPacket(4604, 4, 0), 58, 32, 60, &fire);
    printf("  beside the fire %.0f (without it %.0f), away from it %.0f\n", lit.lum(), dark.lum(), other.lum());
    CHECK(lit.lum() > dark.lum() + 8 && lit.lum() > other.lum() + 7 && lit.r > lit.b);
}
// A roof of leaves in the sun is bright from below, one of boards is not
// Open ground under trees is never black by day; below another ground (a cave) it may be
static void test_light_seeps_onto_open_ground() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFFFFFFFF);
    float c[2];
    for (int cave = 0; cave < 2; ++cave) {
        // a closed box of 12 m; the first one of tree material, which the map leaves out, but for its floor
        const float s = 600, w = 1200;
        std::vector<Pane> box = {{{-s, -170, -s}, {0, 0, w}, {w, 0, 0}, 0x4601}, {{-s, s, -s}, {w, 0, 0}, {0, 0, w}, 0x4601}, {{-s, -170, s}, {0, s + 170, 0}, {w, 0, 0}, 0x4601},
                                 {{-s, -170, -s}, {w, 0, 0}, {0, s + 170, 0}, 0x4601}, {{-s, -170, -s}, {0, s + 170, 0}, {0, 0, w}, 0x4601}, {{s, -170, -s}, {0, 0, w}, {0, s + 170, 0}, 0x4601}};
        auto b = PaneWorld(4620 + cave, box);
        WorldMaterial* m = (WorldMaterial*)(b.data() + ((WorldHeader*)b.data())->matOffset);
        for (int i = 0; i < 6; ++i) m[i].land = 1;
        if (!cave) for (int i = 1; i < 6; ++i) m[i].treePart = WORLD_BARK;
        CHECK(g2r::LoadWorld(b.data(), b.size()));
        FramePacket p = AirPacket(4620 + cave, 0, 12);
        c[cave] = Seen(p, 32, 56, 30).lum();
    }
    printf("  floor under trees %.0f, in a cave %.0f\n", c[0], c[1]);
    CHECK(c[0] > c[1] + 25);
}
// Mist is for outside: caves have it, the insides of buildings do not
static void test_mist_in_caves_not_in_houses() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    const WorldLight fire = {{0, 100, 900}, 1500, {1, 0.8f, 0.6f}, 3};
    float gain[2];
    for (int house = 0; house < 2; ++house) {
        const float s = 1500, w = 3000;                 // a closed hall of 30 m around the camera
        auto b = PaneWorld(4630 + house, {{{-s, -170, -s}, {0, 0, w}, {w, 0, 0}, 0x4601}, {{-s, 500, -s}, {w, 0, 0}, {0, 0, w}, 0x4601}, {{-s, -170, s}, {0, 670, 0}, {w, 0, 0}, 0x4601},
                                          {{-s, -170, -s}, {w, 0, 0}, {0, 670, 0}, 0x4601}, {{-s, -170, -s}, {0, 670, 0}, {0, 0, w}, 0x4601}, {{s, -170, -s}, {0, 0, w}, {0, 670, 0}, 0x4601}});
        WorldMaterial* m = (WorldMaterial*)(b.data() + ((WorldHeader*)b.data())->matOffset);
        for (uint32_t i = 0; i < ((WorldHeader*)b.data())->matCount; ++i) m[i].land = !house;
        CHECK(g2r::LoadWorld(b.data(), b.size()));
        FramePacket p = AirPacket(4630 + house, 4, 0);
        p.sky.on = 1;
        gain[house] = Seen(p, 32, 34, 40, &fire).lum();  // all else is black: what is seen is the air
        p.air = 0;
        gain[house] -= Seen(p, 32, 34, 3, &fire).lum();
    }
    printf("  the air glows in a cave by %.0f, in a house by %.0f\n", gain[0], gain[1]);
    CHECK(gain[0] > 10 && fabsf(gain[1]) <= 1);
}
// Cells of air that a roof's edge cuts must not come and go
static void test_mist_is_steady_beside_a_house() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    auto panes = Meadow(false);
    panes.push_back({{-700, 250, 500}, {0, 0, 1300}, {1400, 0, 0}, 0x4601});
    auto b = PaneWorld(4634, panes);
    ((WorldMaterial*)(b.data() + ((WorldHeader*)b.data())->matOffset))[0].land = 1;
    CHECK(g2r::LoadWorld(b.data(), b.size()));
    FramePacket p = AirPacket(4634, 4, 12);                   // a high sun: only the edge of the roof is left to flicker
    p.sky.on = 1;
    const int at[6][2] = {{8, 32}, {14, 34}, {20, 33}, {32, 34}, {44, 33}, {56, 34}};
    Seen(p, 32, 32, 60);
    float lo[6], hi[6], worst = 0;
    for (int i = 0; i < 6; ++i) { lo[i] = 1e9f; hi[i] = 0; }
    for (int f = 0; f < 40; ++f) {
        float s = Seen(p, at[0][0], at[0][1], 1).lum();
        for (int i = 0; i < 6; ++i) {
            if (i) { uint32_t c = 0; float d = 0; CHECK(g2r::ReadBack(at[i][0], at[i][1], &c, &d)); s = Rgb{(float)Ch(c, 0), (float)Ch(c, 1), (float)Ch(c, 2)}.lum(); }
            lo[i] = fminf(lo[i], s); hi[i] = fmaxf(hi[i], s);
        }
    }
    for (int i = 0; i < 6; ++i) { printf("  %.1f..%.1f", lo[i], hi[i]); worst = fmaxf(worst, hi[i] - lo[i]); }
    printf("\n");
    CHECK(worst <= 2);
}
// Mist and far haze in Gothic's brown and gold, though the game's fog is blue
static void test_haze_is_golden() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    const auto w = PaneWorld(4632, Meadow(false));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    for (float hour : {12.0f, 0.0f}) {
        FramePacket p = AirPacket(4632, 4, hour);
        p.sky.on = 1;
        const Rgb mist = Seen(p, 32, 36, 60);
        p.air = 1;
        p.fog = {1, hour ? kDayFog : 0xFF303848, 100, 600};   // all of the ground lies in the far haze
        const Rgb far1 = Seen(p, 32, 36, 60);
        printf("  at %.0f: mist %.0f %.0f %.0f, far haze %.0f %.0f %.0f\n", hour, mist.r, mist.g, mist.b, far1.r, far1.g, far1.b);
        CHECK(mist.r > 1.15f * mist.b && mist.g > mist.b && far1.r > 1.1f * far1.b);
        if (!hour) continue;
        p.sky.rain = 1;
        const Rgb wet = Seen(p, 32, 36, 60);
        printf("  in rain %.0f %.0f %.0f\n", wet.r, wet.g, wet.b);
        CHECK(wet.r < 1.15f * wet.b);                    // no sandstorm
        p.sky.rain = 0; p.sky.on = 0;                    // under water: the fog is the water's
        p.fog.color = 0xFF10505A;
        const Rgb sea = Seen(p, 32, 36, 60);
        printf("  under water %.0f %.0f %.0f\n", sea.r, sea.g, sea.b);
        CHECK(sea.b > 2 * sea.r);
    }
}
static void test_light_comes_through_leaves() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    const float sun[3] = {0.1f, 0.99f, 0.1f};
    float l[2];
    for (int leaves = 0; leaves < 2; ++leaves) {
        std::vector<uint32_t> px(16 * 16, 0xFF60A040);
        if (leaves) for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) if (!(x % 4) && !(y % 4)) px[y * 16 + x] = 0;   // a hole here and there
        PutRecord(0x4611 + leaves * 16, 16, 16, G2TEX_BGRA8, px.data(), 1024);
        PutTexture(0x4601, 0xFFFFFFFF);
        const auto w = PaneWorld(4610 + leaves, {{{-6000, -170, -6000}, {0, 0, 12000}, {12000, 0, 0}, 0x4601}, {{-6000, 400, -6000}, {0, 0, 12000}, {12000, 0, 0}, 0x4611u + leaves * 16}});
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = AirPacket(4610 + leaves, 0, 12);
        memcpy(p.sky.sunDir, sun, 12);
        g_quality = RAYS_HIGH;
        // the middle value of many places: past the spots of sun that fall through the holes
        std::vector<std::array<int, 2>> at;
        for (int i = 0; i < 25; ++i) at.push_back({4 + 14 * (i % 5), 46 + 4 * (i / 5)});
        std::vector<float> b;
        for (const Lit& s : SmoothAt(p, nullptr, nullptr, 0, at, 60)) b.push_back(Bright(s));
        std::sort(b.begin(), b.end());
        l[leaves] = b[b.size() / 4];
    }
    g_quality = RAYS_MEDIUM;
    printf("  under boards %.4f, under leaves %.4f\n", l[0], l[1]);
    CHECK(l[1] > l[0] + 0.03f);
}
static void test_mist_lies_low_and_is_steady() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    PutTexture(0x4601, 0xFF000000);
    auto w = NoGround(PaneWorld(4605, Meadow(false)));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = AirPacket(4605, 4, 8);
    const float lowHaze = Seen(p, 32, 34, 60).lum(), highHaze = Seen(p, 32, 14, 2).lum();
    w = PaneWorld(4606, Meadow(false));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    p = AirPacket(4606, 4, 8);
    const float low = Seen(p, 32, 34, 60).lum() / lowHaze, high = Seen(p, 32, 14, 2).lum() / highHaze;
    float lo = 1e9f, hi = 0;
    for (int f = 0; f < 40; ++f) { const float s = Seen(p, 32, 34, 1).lum(); lo = fminf(lo, s); hi = fmaxf(hi, s); }
    printf("  mist against haze alone: low %.2f, high up %.2f; over 40 frames %.0f..%.0f\n", low, high, lo, hi);
    CHECK(low > 1.1f && low > 1.05f * high && hi - lo <= 3);
    p.sky.on = 0;                                    // under water
    const float wet = Seen(p, 32, 34, 3).lum();
    p.air = 0;
    CHECK(Seen(p, 32, 34, 1).lum() == wet);
}
static void test_ground_map_knows_hollows() {
    // 40 x 40 squares of 10 m: level at 1000, a bowl 800 deep in the middle; one square is missing
    const int n = 41;
    std::vector<WorldVertex> v(n * n);
    std::vector<uint32_t> ix;
    for (int z = 0; z < n; ++z) for (int x = 0; x < n; ++x) {
        const float r = sqrtf((float)((x - 20) * (x - 20) + (z - 20) * (z - 20)));
        v[z * n + x].pos[0] = x * 1000.0f - 7000; v[z * n + x].pos[1] = 1000 - 800 * fmaxf(0, 1 - r / 5); v[z * n + x].pos[2] = z * 1000.0f + 3000;
    }
    for (uint32_t z = 0; z + 1 < (uint32_t)n; ++z) for (uint32_t x = 0; x + 1 < (uint32_t)n; ++x) {
        if (x == 5 && z == 5) continue;
        const uint32_t a = z * n + x;
        for (uint32_t i : {a, a + n, a + 1, a + 1, a + n, a + n + 1}) ix.push_back(i);
    }
    const g2r::AirGround g = g2r::AirGroundOf(v.data(), ix.data(), (uint32_t)ix.size(), std::vector<bool>(ix.size() / 3, true));
    CHECK(g.w && g.data.size() == (size_t)g.w * g.h * 2);
    if (g.data.empty()) return;
    auto at = [&](float x, float z) { return &g.data[2 * ((size_t)((z - g.at[1]) / g.cell) * g.w + (size_t)((x - g.at[0]) / g.cell))]; };
    const float *mid = at(13000, 23000), *flat = at(-3000, 40000), *hole = at(-1500, 8500);
    printf("  bowl: %.0f, %.0f below the land around; level ground: %.0f, %.0f; where a piece is missing %.0f\n", mid[0], mid[1], flat[0], flat[1], hole[0]);
    CHECK(mid[0] < 260 && mid[1] > 400 && fabsf(flat[0] - 1000) < 5 && fabsf(flat[1]) < 30 && fabsf(hole[0] - 1000) < 5);
    CHECK(g2r::AirGroundOf(v.data(), ix.data(), (uint32_t)ix.size(), std::vector<bool>(ix.size() / 3, false)).data.empty());
}
static void test_closed_room_is_dark_without_a_lamp() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(430, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const auto l = LightAt(RoomPacket(430, true), nullptr, nullptr, 0, {{32, 60}, {32, 32}, {4, 32}, {32, 4}, {2, 62}});
    for (size_t i = 0; i < l.size(); ++i) { printf("  %.5f", Bright(l[i])); CHECK(Bright(l[i]) < (i < 4 ? 0.004f : 0.03f)); }   // the last: 10 cm from three paper-thin walls
    printf("\n");
}
static void test_room_with_a_window_gets_daylight() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(431, Room(0, 0, true));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const auto l = LightAt(RoomPacket(431, true), nullptr, nullptr, 0, {{32, 60}, {4, 32}, {32, 32}});
    printf("  floor %.4f, wall facing the window %.4f, wall ahead %.4f\n", Bright(l[0]), Bright(l[1]), Bright(l[2]));
    CHECK(Bright(l[0]) > 0.02f && Bright(l[1]) > 0.02f && Bright(l[2]) > 0.02f && Bright(l[1]) < 0.6f);
    CHECK(l[0].b > l[0].r);                                               // the blue of the sky
}
// The heavier levels follow bounced light from each pixel: something black standing on the floor darkens the floor at its foot,
// which the probes, a metre and more apart, hardly show. The room as a whole is as bright as before.
static void test_heavier_rays_show_where_things_touch() {
    if (!g2r::RtAvailable()) return;
    if (!TargetsOpen()) return;
    float dark[6] = {}, open[6] = {};
    for (uint32_t q : {RAYS_HIGH, RAYS_VERY_HIGH, RAYS_ULTRA}) {
        g_quality = q;
        float foot[2];
        for (int with = 0; with < 2; ++with) {
            auto w = PaneWorld(4500 + q * 2 + with, Room(0, 0, true));
            CHECK(g2r::LoadWorld(w.data(), w.size()));
            PutTexture(0x4501, 0xFF000000);
            PutMesh(0xA045, 4500 + q * 2 + with, 0x4501);
            VobInstance in = InstanceAt(0xA045, 262, 0);
            in.world[0] = 2; in.world[5] = 0.6f; in.world[13] = -270;    // 2 m wide, 60 cm high, on the floor
            FramePacket p = RoomPacket(4500 + q * 2 + with, true);
            p.instanceCount = with;
            const auto l = LightAt(p, &in, nullptr, 0, {{32, 60}, {4, 32}, {32, 32}}, 300);
            foot[with] = Bright(l[0]);
            if (!with) open[q] = (Bright(l[0]) + Bright(l[1]) + Bright(l[2])) / 3;
        }
        dark[q] = foot[1] / foot[0];
        printf("  level %u: the room %.4f, at its foot %.2f of that without it\n", q, open[q], dark[q]);
    }
    g_quality = RAYS_MEDIUM;
    for (uint32_t q : {RAYS_VERY_HIGH, RAYS_ULTRA}) CHECK(dark[q] < dark[RAYS_HIGH] - 0.1f && dark[q] > 0.2f && open[q] > 0.7f * open[RAYS_HIGH] && open[q] < 1.4f * open[RAYS_HIGH]);
}
static void test_heavier_rays_leak_nothing_and_are_steady() {
    if (!g2r::RtAvailable()) return;
    if (!TargetsOpen()) return;
    for (uint32_t q : {RAYS_VERY_HIGH, RAYS_ULTRA}) {
        g_quality = q;
        auto w = PaneWorld(4520 + q, Room(0, 0));
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        for (const Lit& l : LightAt(RoomPacket(4520 + q, true), nullptr, nullptr, 0, {{32, 60}, {32, 32}, {4, 32}})) CHECK(Bright(l) < 0.004f);
        w = PaneWorld(4530 + q, Room(0, 0, true));
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        const std::vector<std::array<int, 2>> px = {{32, 60}, {4, 32}, {32, 32}, {20, 50}};
        SmoothAt(RoomPacket(4530 + q, true), nullptr, nullptr, 0, px, 500);
        std::vector<float> lo(px.size(), 1e9f), hi(px.size(), 0);
        for (int f = 0; f < 64; ++f) {
            const auto l = SmoothAt(RoomPacket(4530 + q, true), nullptr, nullptr, 0, px, 1);
            for (size_t i = 0; i < px.size(); ++i) { lo[i] = fminf(lo[i], Bright(l[i])); hi[i] = fmaxf(hi[i], Bright(l[i])); }
        }
        printf("  level %u:", q);
        for (size_t i = 0; i < px.size(); ++i) { printf(" %.4f..%.4f (%.1f %%)", lo[i], hi[i], 100 * (hi[i] / lo[i] - 1)); CHECK(lo[i] > 0.01f && hi[i] < 1.08f * lo[i]); }
        printf("\n");
    }
    g_quality = RAYS_MEDIUM;
}
// Polished metal is known by its picture's name. On the heavier levels it shows what is really beside it; the others stay as they were.
static void test_polished_metal_mirrors_the_room() {
    if (!g2r::RtAvailable()) return;
    if (!TargetsOpen()) return;
    auto w = PaneWorld(4540, Room(0x4541, 0, true));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x4541, 0xFFFF0000);                         // the wall on the left is red
    PutNamedTexture(0x4542, "PALADIN", 0xFFA0A0A0);
    PutNamedTexture(0x4543, "GREYCLOTH", 0xFFA0A0A0);
    PutMesh(0xA054, 4540, 0x4542);
    PutMesh(0xA055, 4540, 0x4543);
    PutNamedTexture(0x4544, "HD_IRON", 0xFF686564);          // the pack's forged iron (tools/hd/shackle.py)
    PutMesh(0xA056, 4540, 0x4544);
    int red[6][3] = {};
    for (uint32_t q : {RAYS_HIGH, RAYS_VERY_HIGH, RAYS_ULTRA}) {
        g_quality = q;
        for (int cloth = 0; cloth < 3; ++cloth) {
            VobInstance in = InstanceAt(0xA054 + cloth, 100, 0);
            in.world[0] = in.world[10] = 0.7071f; in.world[2] = -0.7071f; in.world[8] = 0.7071f;   // turned to the left wall
            FramePacket p = RoomPacket(4540, true);
            p.instanceCount = 1;
            LightAt(p, &in, nullptr, 0, {{32, 32}}, 200);
            uint32_t c = 0; float d = 0;
            CHECK(g2r::ReadBack(32, 32, &c, &d) && d < 1);
            red[q][cloth] = (int)Ch(c, 0) - (int)Ch(c, 2);
            printf("  level %u %s %08X\n", q, cloth == 2 ? "iron" : cloth ? "cloth" : "metal", c);
        }
    }
    g_quality = RAYS_MEDIUM;
    CHECK(abs(red[RAYS_HIGH][0] - red[RAYS_HIGH][1]) <= 3);
    for (uint32_t q : {RAYS_VERY_HIGH, RAYS_ULTRA}) { CHECK(red[q][0] > red[q][1] + 15); CHECK(red[q][2] > red[q][1] + 8); }
}
// Up to High armour keeps the shine its material has, like anything else: the mirror is for the levels above.
static void test_armour_keeps_its_shine_without_mirrors() {
    if (!g2r::RtAvailable()) return;
    if (!TargetsOpen()) return;
    auto w = PaneWorld(4541, Room(0, 0, true));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutNamedTexture(0x4544, "PALADIN", 0xFF606060);
    PutNamedTexture(0x4545, "GREYCLOTH", 0xFF606060);
    PutShinyMesh(0xA056, 4541, 0x4544, 0.5f);
    PutShinyMesh(0xA057, 4541, 0x4545, 0.5f);
    PutShinyMesh(0xA058, 4541, 0x4545, 0);
    LightAt(RoomPacket(4541, true), nullptr, nullptr, 0, {{32, 32}}, 400);            // the room's light settles first
    for (uint32_t q : {RAYS_LOW, RAYS_MEDIUM, RAYS_HIGH}) {
        g_quality = q;
        uint32_t c[3] = {};
        for (int k = 0; k < 3; ++k) {
            VobInstance in = InstanceAt(0xA056 + k, 100, 0);
            FramePacket p = RoomPacket(4541, true);
            p.instanceCount = 1;
            p.fog.color = 0xFF8080FF;
            LightAt(p, &in, nullptr, 0, {{32, 32}});
            float d = 0;
            CHECK(g2r::ReadBack(32, 32, &c[k], &d) && d < 1);
        }
        printf("  level %u armour %08X, the same shine elsewhere %08X, none %08X\n", q, c[0], c[1], c[2]);
        for (int i = 0; i < 3; ++i) CHECK(abs(Ch(c[0], i) - Ch(c[1], i)) <= 1);
        CHECK(Ch(c[1], 2) >= Ch(c[2], 2) + 4);                  // the sky it shows is blue
    }
    g_quality = RAYS_MEDIUM;
}
// What armour mirrors has shadows: a lamp behind a wall does not light it.
static void test_mirror_shows_no_lamp_through_a_wall() {
    if (!g2r::RtAvailable()) return;
    if (!TargetsOpen()) return;
    auto w = PaneWorld(4542, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutNamedTexture(0x4546, "PALADIN", 0xFFA0A0A0);
    PutMesh(0xA059, 4542, 0x4546);
    const WorldLight lamp = {{620, 0, 100}, 1500, {4, 4, 4}, 1};
    g_quality = RAYS_VERY_HIGH;
    int seen[2] = {};
    for (int k = 0; k < 2; ++k) {
        VobInstance in = InstanceAt(0xA059, 100, 0);
        in.world[0] = in.world[10] = 0.7071f; in.world[2] = -0.7071f; in.world[8] = 0.7071f;   // turned to the left wall, which faces the lamp
        FramePacket p = RoomPacket(4542, false);
        p.instanceCount = 1;
        LightAt(p, &in, &lamp, k, {{32, 32}}, 100);
        uint32_t c = 0; float d = 0;
        CHECK(g2r::ReadBack(32, 32, &c, &d) && d < 1);
        seen[k] = Ch(c, 0);
    }
    g_quality = RAYS_MEDIUM;
    printf("  mirrored without the lamp %d, with it behind the wall %d\n", seen[0], seen[1]);
    CHECK(seen[1] <= seen[0] + 3);
}
static void test_red_wall_tints_the_floor() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(432, Room(0x4321, 0x4322));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x4321, 0xFFFF1010); PutTexture(0x4322, 0xFFC0C0C0);
    const WorldLight lamp = {{0, 100, 100}, 900, {1, 1, 1}, 1};
    const auto l = LightAt(RoomPacket(432, false), nullptr, &lamp, 1, {{8, 60}, {56, 60}});
    printf("  floor by the red wall %.3f %.3f, by the grey one %.3f %.3f\n", l[0].r, l[0].g, l[1].r, l[1].g);
    CHECK(l[0].r / l[0].g > 1.05f * l[1].r / l[1].g);
}
static void test_probes_do_not_leak_through_a_wall() {
    if (!g2r::RtAvailable()) return;
    auto panes = Room(0, 0);
    for (Pane p : Room(0, 0)) { p.at[0] += 620; panes.push_back(p); }     // the same again behind a wall of 20 cm
    auto w = PaneWorld(433, panes);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    WorldLight lamp = {{620, 0, 100}, 900, {1, 1, 1}, 1};
    const auto l = LightAt(RoomPacket(433, false), nullptr, &lamp, 1, {{60, 32}, {52, 60}, {32, 32}});
    lamp.pos[0] = 0;
    const auto lit = LightAt(RoomPacket(433, false), nullptr, &lamp, 1, {{60, 32}, {52, 60}, {32, 32}});
    for (int i = 0; i < 3; ++i) { printf("  %.5f of %.3f", Bright(l[i]), Bright(lit[i])); CHECK(Bright(lit[i]) > 0.1f && Bright(l[i]) < 0.02f * Bright(lit[i])); }
    printf("\n");
}
static void test_daylight_stays_when_the_camera_dives() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(4361, Room(0, 0, true));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = RoomPacket(4361, true);
    const SkyState day = p.sky;
    p.sky = {};                                      // a level without a sky
    const float cave = Bright(LightAt(p, nullptr, nullptr, 0, {{32, 60}}, 160)[0]);
    p.sky = day;
    LightAt(p, nullptr, nullptr, 0, {{32, 60}}, 800);   // until it stands still
    const float above = Bright(LightAt(p, nullptr, nullptr, 0, {{32, 60}}, 16)[0]);
    p.sky.on = 0;                                    // under water: no sky is drawn
    const float under = Bright(LightAt(p, nullptr, nullptr, 0, {{32, 60}}, 400)[0]);
    printf("  above %.4f, under water %.4f, no sky %.4f\n", above, under, cave);
    CHECK(above > 0.01f && fabsf(under - above) < 0.1f * above && cave < 0.1f * above);
}
static void test_new_level_starts_with_fresh_probes() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(434, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const WorldLight lamp = {{0, 0, 100}, 900, {1, 1, 1}, 1};
    CHECK(Bright(LightAt(RoomPacket(434, false), nullptr, &lamp, 1, {{32, 60}})[0]) > 0.1f);
    w = PaneWorld(435, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    const float left = Bright(LightAt(RoomPacket(435, false), nullptr, nullptr, 0, {{32, 60}}, 1)[0]);
    printf("  light of the old level in the new one: %.5f\n", left);
    CHECK(left < 0.004f);
}
static int SunEdge(uint32_t seq, float occluderZ, bool smooth = false) {        // pixels of the shadow's edge that are neither dark nor bright
    FramePacket p = Packet(128, 128, seq);
    IdentityLut(p);
    p.instanceCount = 1;
    p.sky = SkyAt(12);
    const float s[3] = {-0.6f, 0.5f, -0.6245f}, t = (occluderZ - 90) / s[2];   // from the left: the blocker is not in front of its shadow
    memcpy(p.sky.sunDir, s, 12);
    VobInstance in = InstanceAt(0xA021, occluderZ, 0);
    in.world[12] = t * s[0] - 50; in.world[13] = t * s[1];
    std::vector<std::array<int, 2>> px;
    for (int x = 40; x < 100; ++x) px.push_back({x, 64});
    const auto l = smooth ? SmoothAt(p, &in, nullptr, 0, px, 160) : LightAt(p, &in, nullptr, 0, px);
    float hi = 0, lo = 1e9f; int n = 0;                     // lo: the light of the sky
    for (auto& c : l) { hi = fmaxf(hi, c.r); lo = fminf(lo, c.r); }
    for (auto& c : l) n += c.r - lo > 0.05f * (hi - lo) && c.r - lo < 0.95f * (hi - lo);
    printf("  sun and sky %.3f, sky %.3f\n", hi, lo);
    CHECK(hi > lo + 0.3f && l[0].r - lo < 0.05f * (hi - lo) && l[59].r - lo > 0.95f * (hi - lo));
    return n;
}
static void test_sun_shadow_edge_softens_with_distance() {
    if (!g2r::RtAvailable()) return;
    static std::vector<Targets> keep;
    keep.push_back(MakeTargets(421, 128, 128));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 421, 128, 128));
    auto w = WallWorld(421, 0xFF101010);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0xA021, 421, 0);
    const int nearEdge = SunEdge(421, 60), farEdge = SunEdge(421, -900);
    const int nearSmooth = SunEdge(421, 60, true), farSmooth = SunEdge(421, -900, true);   // smoothing keeps both
    printf("  soft pixels: %d behind something near, %d far; smoothed %d and %d\n", nearEdge, farEdge, nearSmooth, farSmooth);
    CHECK(nearSmooth <= 4 && farSmooth >= 8 && farSmooth <= 44);
    CHECK(nearEdge <= 3 && farEdge >= 8 && farEdge <= 40);
    keep.push_back(MakeTargets(422, 64, 64));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 422, 64, 64));
}
static void test_light_is_steady_when_nothing_moves() {
    if (!g2r::RtAvailable()) return;
    CHECK(g2r::LoadWorld(WallWorld(440, 0xFF101010).data(), WallWorld(440, 0xFF101010).size()));
    PutMesh(0xA022, 440, 0);
    VobInstance in = InstanceAt(0xA022, 45, 0);
    in.world[0] = in.world[5] = 0.2f;
    const WorldLight lamps[2] = {{{-60, 0, 0}, 600, {1, 0.7f, 0.4f}, 7}, {{40, 50, 0}, 600, {0.4f, 0.6f, 1}, 8}};
    const std::vector<std::array<int, 2>> px = {{53, 14}, {10, 50}, {32, 58}, {58, 46}};
    SmoothAt(VobPacket(440, 1), &in, lamps, 2, px, 64);
    std::vector<float> lo(px.size(), 1e9f), hi(px.size(), 0);
    for (int f = 0; f < 32; ++f) {
        const auto l = SmoothAt(VobPacket(440, 1), &in, lamps, 2, px, 1);
        for (size_t i = 0; i < px.size(); ++i) { lo[i] = fminf(lo[i], Bright(l[i])); hi[i] = fmaxf(hi[i], Bright(l[i])); }
    }
    for (size_t i = 0; i < px.size(); ++i) { printf("  %.4f..%.4f (%.2f %%)", lo[i], hi[i], 100 * (hi[i] / lo[i] - 1)); CHECK(lo[i] > 0.02f && hi[i] < (i == 1 ? 1.03f : 1.01f) * lo[i]); }   // the second: on a shadow's edge
    printf("\n");
}
static void test_moved_lamp_leaves_no_trail() {
    if (!g2r::RtAvailable()) return;
    const auto w = WallWorld(441, 0xFF101010);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    WorldLight lamp = {{-50, 0, 40}, 120, {1, 0.7f, 0.4f}, 7};
    const std::vector<std::array<int, 2>> px = {{12, 32}, {52, 32}};
    const auto before = SmoothAt(VobPacket(441, 0), nullptr, &lamp, 1, px, 48);
    lamp.pos[0] = 50;
    const auto after = SmoothAt(VobPacket(441, 0), nullptr, &lamp, 1, px, 12), late = SmoothAt(VobPacket(441, 0), nullptr, &lamp, 1, px, 120);
    printf("  left %.3f -> %.3f (later %.3f), right %.3f -> %.3f (later %.3f)\n", Bright(before[0]), Bright(after[0]), Bright(late[0]), Bright(before[1]), Bright(after[1]), Bright(late[1]));
    CHECK(Bright(before[0]) > 0.1f && Bright(after[0]) < Bright(late[0]) + 0.03f * Bright(before[0]));
    CHECK(Bright(after[1]) > 0.9f * Bright(late[1]));
}
static void test_baked_light_has_no_effect_with_ray_tracing() {
    if (!g2r::RtAvailable()) return;
    uint32_t c[2][2] = {}; float d;
    for (int i = 0; i < 2; ++i) {
        auto w = WallWorld(423 + i, i ? 0xFFFFFFFF : 0xFF101010);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = VobPacket(423 + i, 0);
        p.exposure = 0.6f;
        p.sky = SkyAt(14);
        const float s[3] = {0.3f, 0.5f, -0.812404f};
        memcpy(p.sky.sunDir, s, 12);
        CHECK(g2r::RenderFrame(p) && g2r::ReadBack(32, 40, &c[i][0], &d));       // the baked light
        p.rays = 2;
        CHECK(g2r::RenderFrame(Next(p)) && g2r::ReadBack(32, 40, &c[i][1], &d));
    }
    printf("  baked dark/bright: %08X %08X, traced: %08X %08X\n", c[0][0], c[1][0], c[0][1], c[1][1]);
    CHECK(Ch(c[1][0], 0) > Ch(c[0][0], 0) + 100);
    for (int k = 0; k < 3; ++k) CHECK(Near(Ch(c[0][1], k), Ch(c[1][1], k), 2));
    CHECK(Ch(c[0][1], 0) > 120 && Ch(c[0][1], 0) < 250);
}
// [RayTracing] Full: nothing but what rays find
static void test_without_the_added_light_a_dark_room_is_black() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    auto w = PaneWorld(436, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    uint32_t c[2] = {}; float d;
    FramePacket p = RoomPacket(436, true);
    p.rays = 2;
    for (uint32_t i = 0; i < 2; ++i) {
        p.pureRays = i;
        for (int k = 0; k < 4; ++k) CHECK(g2r::RenderFrame(Next(p)));
        CHECK(g2r::ReadBack(32, 32, &c[i], &d));
    }
    printf("  no lamp: %08X, only what rays find: %08X\n", c[0], c[1]);
    CHECK(Ch(c[0], 0) > 40 && Ch(c[1], 0) <= 16);   // what is left leaks through paper-thin walls, as test_closed_room allows
}
// Rooms fade into the same haze as the walls around their doors, else they are dark holes from afar
static void test_far_rooms_fade_like_the_rest_with_rays() {
    if (!g2r::RtAvailable()) return;
    static Targets t = MakeTargets(6401, 256, 256);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6401, 256, 256));
    PutTexture(0x2003, 0xFF808080);
    uint32_t c[3] = {}; float d;
    for (int i = 0; i < 3; ++i) {
        auto w = MakeWorld(74 + i, 10, 0xFFFFFFFF, 0);
        if (i) ((WorldGroup*)(w.data() + ((WorldHeader*)w.data())->groupOffset))->lmTexId = 0x2003;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = Packet(256, 256, 74 + i);
        p.rays = 2; p.sky = SkyAt(12);
        p.fog = {1, 0xFF808080, 0, 10};
        p.darkRooms = i == 2;
        CHECK(g2r::RenderFrame(Next(p)) && g2r::ReadBack(128, 128, &c[i], &d));
    }
    printf("  haze over land %08X, over a room %08X, from within a room %08X\n", c[0], c[1], c[2]);
    CHECK(Ch(c[0], 1) > 0x50 && Near(Ch(c[0], 1), Ch(c[1], 1), 3) && Ch(c[2], 1) < 0x30);
}
// Things drawn after the picture is lit take the same light
static void test_glass_is_dark_in_a_dark_room() {
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    auto w = PaneWorld(436, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6012, 0xFFFFFFFF);
    PutMesh(0x8115, 436, 0x6012, WORLD_BLEND);
    VobInstance in = InstanceAt(0x8115, 70, 0xFFFFFFFF);
    const WorldLight lamp = {{0, 60, 20}, 600, {1, 1, 1}, 3};
    uint32_t c[3] = {}; float d;
    FramePacket p = RoomPacket(436, true);
    p.instanceCount = 1;
    CHECK(g2r::RenderFrame(Next(p), &in) && g2r::ReadBack(32, 32, &c[0], &d));     // the baked light
    SmoothAt(p, &in, nullptr, 0, {{32, 32}}, 40);
    CHECK(g2r::ReadBack(32, 32, &c[1], &d));
    SmoothAt(p, &in, &lamp, 1, {{32, 32}}, 40);
    CHECK(g2r::ReadBack(32, 32, &c[2], &d));
    printf("  glass: as baked %08X, no light %08X, lamp %08X\n", c[0], c[1], c[2]);
    CHECK(Ch(c[1], 0) < 50 && Ch(c[2], 0) > Ch(c[1], 0) + 40);     // 45: the least light there is anywhere
}
static void test_no_memory_for_the_light_is_told_to_the_game() {   // or it would send the lamps on top of the baked light
    if (!g2r::RtAvailable()) return;
    auto w = WallWorld(4371, 0xFF404040);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(64, 64, 4371);
    p.rays = 2;
    CHECK(g2r::RenderFrame(p) && g2r::RaysReady());
    g2r::RefuseRayTargets(true);
    p.renderScale = 0.5f;
    CHECK(g2r::RenderFrame(p) && !g2r::RaysReady());
    g2r::RefuseRayTargets(false);
    p.renderScale = 1;
    CHECK(g2r::RenderFrame(p) && g2r::RaysReady());
}
static void test_bark_in_the_wind_does_not_shade_itself() {   // the rays know the tree only as it stands without wind
    if (!g2r::RtAvailable() || !TargetsOpen()) return;
    auto w = MakeWorld(4372, 3000, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0xA031, 4372, 0, WORLD_OPAQUE, 20);       // as tall as a tree, seen near its top
    VobInstance in = InstanceAt(0xA031, 800, 0);
    in.world[13] = -600;
    in.world[0] = in.world[10] = 0.371f; in.world[2] = -0.928f; in.world[8] = 0.928f;   // facing the wind
    in.wind = 0.3f;
    FramePacket p = VobPacket(4372, 1);
    p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
    p.sky = SkyAt(12);
    const float sun[3] = {-0.804f, 0.5f, -0.321f};
    memcpy(p.sky.sunDir, sun, 12);
    for (float wind : {0.3f, 2.1f}) {                // [Wind] Amplitude 3 on a tree of 0.7
    in.wind = wind; p.treeWind = wind > 1 ? 3.0f : 1.0f;
    float lo = 1e9f, hi = 0;
    for (int i = 0; i < 30; ++i) {
        g2r::SetClock(20 + i * 0.4);
        float l = Bright(LightAt(p, &in, nullptr, 0, {{32, 31}}, 2)[0]);
        const GPixel g = GAt(32, 31);
        const float toSun = g.n[0] * sun[0] + g.n[1] * sun[1] + g.n[2] * sun[2];
        CHECK(toSun > 0.5f);                         // the bark, not the wall behind it
        l /= toSun;                                  // the wind tilts it
        lo = fminf(lo, l); hi = fmaxf(hi, l);
    }
    g2r::SetClock(-1);
    printf("  darkest %.3f, brightest %.3f\n", lo, hi);
    CHECK(hi > 0.5f && lo > 0.8f * hi);
    }
}
static void test_teleport_into_a_closed_room_brings_no_daylight() {
    if (!g2r::RtAvailable()) return;
    auto w = PaneWorld(4373, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = RoomPacket(4373, true), far0 = p;
    far0.view[14] = 90000;                           // 900 m behind the room
    LightAt(far0, nullptr, nullptr, 0, {{32, 60}}, 40);
    const float first = Bright(LightAt(p, nullptr, nullptr, 0, {{32, 60}}, 1)[0]);
    printf("  first frame in the room: %.5f\n", first);
    CHECK(first < 0.004f);
}
static void test_ray_passes_through_a_hole() {
    if (!g2r::RtAvailable()) return;
    g2r::WantRays(true);
    const uint32_t half[2] = {0xFFFFFFFF, 0x00FFFFFF};    // the right half of the quad is empty
    auto w = MakeWorld(401, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutRecord(0x7A04, 2, 1, G2TEX_BGRA8, half, 8);
    PutMesh(0xA002, 401, 0x7A04, WORLD_ALPHA_TEST);
    VobInstance in = InstanceAt(0xA002, 80, 0xFFFFFFFF);
    CHECK(g2r::RenderFrame(VobPacket(401, 1), &in));
    std::vector<g2r::RtHit> rays(64 * 64);
    CHECK(g2r::ReadBackRays(64, rays.data()));
    const float solid = rays[34 * 64 + 24].t, hole = rays[34 * 64 + 40].t;
    printf("  solid half %.2f, empty half %.2f\n", solid, hole);
    CHECK(fabsf(solid - 80) < 0.1f && fabsf(hole - 90) < 0.1f);
    g2r::WantRays(false);
}
static void test_ray_scene_follows_a_level_change() {
    if (!g2r::RtAvailable()) return;
    g2r::WantRays(true);
    std::vector<g2r::RtHit> rays(64 * 64);
    for (uint32_t k = 0; k < 6; ++k) {                    // twice as many levels as frames on their way
        const float z = k & 1 ? 40.0f : 90.0f;
        auto w = MakeWorld(402 + k, z, 0xFF0000FF, 0);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        CHECK(!g2r::RtTlas());                           // nothing of the old level is left to hit
        CHECK(g2r::RenderFrame(VobPacket(402 + k, 0)));
        CHECK(g2r::RtTlas() != 0);
        CHECK(g2r::ReadBackRays(64, rays.data()));
        CHECK(fabsf(rays[32 * 64 + 32].t - z) < 0.1f);
    }
    g2r::WantRays(false);
    CHECK(g2r::RenderFrame(VobPacket(407, 0)));
    CHECK(!g2r::RtTlas());                               // not wanted: not made
}

static float Len3(const float v[3]) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static void test_wind_base_fixed() {
    const float p[3] = {10, 0, 5}, vp[3] = {1000, 0, 2000};
    float o[3];
    for (int i = 0; i < 50; ++i) {
        g2r::WindOffset(p, 0, 500, 1.0f, vp, i * 0.73f, o);
        CHECK(Len3(o) == 0.0f);
    }
}
static void test_wind_top_bounded() {
    const float p[3] = {10, 500, 5}, vp[3] = {1000, 0, 2000};
    float o[3], most = 0;
    for (int i = 0; i < 200; ++i) {
        g2r::WindOffset(p, 0, 500, 0.5f, vp, i * 0.37f, o);
        CHECK(Len3(o) <= g2r::kWindAmp * 0.5f * 1.02f);       // the drop adds 1.1% to the sideways bend
        most = Len3(o) > most ? Len3(o) : most;
    }
    CHECK(most > 0.0f);
}
static void test_wind_smooth() {
    const float p[3] = {10, 500, 5}, vp[3] = {1000, 0, 2000};
    float a[3], b[3], worst = 0;
    for (int i = 0; i < 2000; ++i) {
        const float t = i / 144.0f;
        g2r::WindOffset(p, 0, 500, 1.0f, vp, t, a);
        g2r::WindOffset(p, 0, 500, 1.0f, vp, t + 1 / 144.0f, b);
        const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        worst = Len3(d) > worst ? Len3(d) : worst;
    }
    CHECK(worst <= 0.02f * g2r::kWindAmp);
}
static void test_wind_zero_strength_still() {
    const float p[3] = {10, 500, 5}, vp[3] = {1000, 0, 2000};
    float o[3];
    g2r::WindOffset(p, 0, 500, 0.0f, vp, 3.0f, o);
    CHECK(Len3(o) == 0.0f);
    g2r::WindOffset(p, 0, 500, 1.0f, vp, 3.0f, o);
    CHECK(Len3(o) > 0.0f && o[1] <= 0.0f);                    // bends sideways and drops a little
}

// ---- Phase 2 Task 2: motion
static void PixelOf(const FramePacket& p, const float w[3], float out[2]) {
    float vp[16], c[4];
    g2r::ViewProj(p, vp);
    for (int i = 0; i < 4; ++i) c[i] = w[0] * vp[i] + w[1] * vp[4 + i] + w[2] * vp[8 + i] + vp[12 + i];
    out[0] = (c[0] / c[3] * 0.5f + 0.5f) * p.viewport[2]; out[1] = (0.5f - c[1] / c[3] * 0.5f) * p.viewport[3];
}
static void Yaw(FramePacket& p, float a) {
    p.view[0] = p.view[10] = cosf(a); p.view[2] = sinf(a); p.view[8] = -sinf(a);
}
struct Motion { float x, y, reactive; };
static Motion MotionAt(uint32_t x, uint32_t y) {
    float m[2] = {99, 99}, r = 9;
    CHECK(g2r::ReadBackMotion(x, y, m, &r));
    printf("  motion at %u,%u: %.3f %.3f reactive %.2f\n", x, y, m[0], m[1], r);
    return {m[0], m[1], r};
}
static FramePacket Next(FramePacket p) { static uint32_t seq = 5000; p.frameSeq = ++seq; return p; }
static void MotionScene(uint32_t seq) {   // the wall at 90, targets of 64 x 64, no older frame
    g2r::WantMotion(true);
    static uint32_t gen = 200;
    static std::vector<Targets> keep;
    keep.push_back(MakeTargets(++gen, 64, 64));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), gen, 64, 64));
    auto w = MakeWorld(seq, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
}
static void test_history_cut() {
    FramePacket a = Packet(64, 64, 9), b = a;
    a.frameSeq = 100; b.frameSeq = 101;
    b.view[12] = -60;
    CHECK(!g2r::HistoryCut(a, b));                      // a run
    b.view[12] = -210; CHECK(g2r::HistoryCut(a, b));    // a cut in a conversation
    b.view[12] = -501; CHECK(g2r::HistoryCut(a, b));    // a jump
    b.view[12] = 0; Yaw(b, 0.6f); CHECK(!g2r::HistoryCut(a, b));
    Yaw(b, 0.9f); CHECK(g2r::HistoryCut(a, b));         // 52 degrees
    Yaw(b, 0); b.worldSeq = 10; CHECK(g2r::HistoryCut(a, b));
    b.worldSeq = 9; b.frameSeq = 104; CHECK(!g2r::HistoryCut(a, b));   // a hitch
    b.frameSeq = 140; CHECK(g2r::HistoryCut(a, b));
}
static void test_halton_covers_the_pixel() {
    float lo[2] = {1, 1}, hi[2] = {-1, -1}, sum[2] = {};
    for (uint32_t i = 0; i < 32; ++i) {
        float h[2];
        g2r::Halton(i, h);
        for (int k = 0; k < 2; ++k) { lo[k] = (std::min)(lo[k], h[k]); hi[k] = (std::max)(hi[k], h[k]); sum[k] += h[k]; }
    }
    for (int k = 0; k < 2; ++k) CHECK(lo[k] >= -0.5f && lo[k] < -0.4f && hi[k] <= 0.5f && hi[k] > 0.4f && fabsf(sum[k]) < 2);
}
static void test_still_camera_gives_zero_motion() {   // and jitter is not in it
    MotionScene(300);
    for (int i = 0; i < 3; ++i) {
        g2r::SetJitter(i * 0.3f - 0.2f, 0.4f - i * 0.3f);
        CHECK(g2r::RenderFrame(Next(Packet(64, 64, 300))));
        const Motion wall = MotionAt(32, 32);
        CHECK(fabsf(wall.x) < 0.01f && fabsf(wall.y) < 0.01f && wall.reactive == 0);
    }
    const Motion empty = MotionAt(1, 1);
    CHECK(fabsf(empty.x) < 0.01f && fabsf(empty.y) < 0.01f);
    g2r::SetJitter(0, 0);
}
static void test_camera_motion() {
    MotionScene(301);
    FramePacket a = Packet(64, 64, 301), b = a;
    Yaw(a, 0.15f);
    a.view[12] = 8; a.view[13] = -3;
    for (int sky = 0; sky < 2; ++sky) {
        CHECK(g2r::RenderFrame(Next(a)) && g2r::RenderFrame(Next(b)));
        const uint32_t x = sky ? 60 : 32, y = sky ? 3 : 32;
        const Motion m = MotionAt(x, y);
        const float z = sky ? 1e6f : 90, at[3] = {((x + 0.5f) / 32 - 1) / b.proj[0] * z, (1 - (y + 0.5f) / 32) / b.proj[5] * z, z};
        float was[2];
        PixelOf(a, at, was);
        printf("  expected %.3f %.3f\n", was[0] - x - 0.5f, was[1] - y - 0.5f);
        CHECK(fabsf(m.x - (was[0] - x - 0.5f)) < 0.1f && fabsf(m.y - (was[1] - y - 0.5f)) < 0.1f && fabsf(m.x) > 1.5f);
    }
}
static void test_moved_object_has_its_own_motion() {
    MotionScene(302);
    PutMesh(0x8201, 302, 0);
    FramePacket p = VobPacket(302, 1);
    VobInstance in = InstanceAt(0x8201, 80, 0xFFFFFFFF);
    in.key = 77;
    CHECK(g2r::RenderFrame(Next(p), &in));
    CHECK(fabsf(MotionAt(32, 32).x) < 0.01f);          // new: it did not move
    in.world[12] = 5;
    CHECK(g2r::RenderFrame(Next(p), &in));
    const float want = -5.0f / 80 * p.proj[0] * 32;
    CHECK(fabsf(MotionAt(32, 32).x - want) < 0.02f);
    CHECK(g2r::RenderFrame(Next(p), &in));
    CHECK(fabsf(MotionAt(32, 32).x) < 0.01f);          // it stopped
}
static void test_skinned_motion_uses_last_bones() {
    MotionScene(303);
    PutSkinQuad(0x9201, 303, 0, {{0, 1.0f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].skin[0] = 0x9201; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 1; s.inst()[0].modelId = 5;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(303, 0);
    p.modelCount = 1;
    CHECK(g2r::RenderFrame(Next(p), nullptr, s.b.data()));
    CHECK(fabsf(MotionAt(32, 32).x) < 0.01f);
    NodeAt(s.nodes(), 3, 0, 0);                         // a bone moves by 3, the character by 2
    s.inst()[0].world[12] = 2;
    CHECK(g2r::RenderFrame(Next(p), nullptr, s.b.data()));
    CHECK(fabsf(MotionAt(32, 32).x + 5.0f / 80 * p.proj[0] * 32) < 0.02f);
}
static void test_swaying_leaf_motion() {
    MotionScene(304);
    PutMesh(0x8202, 304, 0);
    FramePacket p = VobPacket(304, 1);
    VobInstance in = InstanceAt(0x8202, 80, 0xFFFFFFFF);
    in.key = 78; in.wind = 0.1f;
    g2r::SetClock(20.0);
    CHECK(g2r::RenderFrame(Next(p), &in));
    g2r::SetClock(20.4);
    CHECK(g2r::RenderFrame(Next(p), &in));
    const float top[3] = {0, 50, 0}, at[3] = {0, 0, 80};
    float was[3], now[3];
    g2r::WindOffset(top, -50, 50, 0.1f, at, 20.0f, was);
    g2r::WindOffset(top, -50, 50, 0.1f, at, 20.4f, now);
    const float want = (was[0] - now[0]) * 0.5f / 80 * p.proj[0] * 32;   // the middle of a quad bent at its top
    printf("  expected about %.3f\n", want);
    CHECK(fabsf(want) > 0.2f && fabsf(MotionAt(32, 32).x - want) < 0.15f * fabsf(want));
    g2r::SetClock(-1);
}
static void test_water_moves_as_its_surface() {
    Targets t = MakeTargets(199, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 199, 128, 128));
    auto w = MakeSea(305, WATER_LAKE, 0, 0xFFFF2020);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    float x[2];
    for (int water = 0; water < 2; ++water) {
        FramePacket a = SeaPacket(305), b = a;
        a.water = b.water = water;
        a.view[12] += 20;                               // the camera moved sideways
        CHECK(g2r::RenderFrame(Next(a)) && g2r::RenderFrame(Next(b)));
        x[water] = MotionAt(64, 46).x;
    }
    CHECK(x[0] > 0.2f && x[1] > x[0] * 1.2f);           // the surface is nearer than its bed
}

// ---- Phase 2 Task 3: DLSS and FSR
static void test_upscale_ratio() {
    const float want[5] = {1.0f, 1.5f, 1.7f, 2.0f, 3.0f};
    for (uint32_t q = 0; q < 5; ++q) CHECK(g2r::UpscaleRatio(q) == want[q]);
    CHECK(g2r::UpscaleRatio(99) == 1.0f);
}
static const UINT kUp = 240;
// How far the picture is from the wall triangle's exact edges: the mean error in 0..255 over four rows.
static float EdgeError(FramePacket p, uint32_t seq, bool moving) {
    MotionScene(seq);
    static uint32_t gen = 300;
    static std::vector<Targets> keep;
    keep.push_back(MakeTargets(++gen, kUp, kUp));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), gen, kUp, kUp));
    p.worldSeq = seq;
    for (int i = 0; i < 40; ++i) {
        Yaw(p, moving ? (39 - i) * 0.0034f : 0);         // 0.4 pixels a frame
        CHECK(g2r::RenderFrame(Next(p)));
    }
    float sum = 0; int n = 0, wrongDepth = 0, clear = 0;
    uint32_t in = 0, out = 0; float d;
    CHECK(g2r::ReadBack(kUp / 2, kUp / 2, &in, &d) && g2r::ReadBack(2, 2, &out, &d));
    for (UINT y = 66; y < 172; y += 7)
        for (UINT x = 20; x < kUp - 20; x += 1) {
            int inside = 0;                             // of 16 x 16 points of the pixel
            for (int s = 0; s < 256; ++s) {
                const float px = (x + (s % 16 + 0.5f) / 16) / (kUp / 2.0f) - 1, py = 1 - (y + (s / 16 + 0.5f) / 16) / (kUp / 2.0f);
                const float wx = px / p.proj[0], wy = py / p.proj[5];   // at depth 1: (-.5,-.5) (0,.5) (.5,-.5)
                inside += wy > -0.5f && wy < 0.5f + 2 * wx && wy < 0.5f - 2 * wx;
            }
            uint32_t c;
            if (!inside || inside == 256) {   // the depth the game's own draws are tested against: the wall where the wall is
                CHECK(g2r::ReadBack(x, y, &c, &d));
                wrongDepth += (d < 0.9999f) != (inside != 0); ++clear;
                continue;
            }
            CHECK(g2r::ReadBack(x, y, &c, &d));
            const float want = Ch(out, 2) + (Ch(in, 2) - (float)Ch(out, 2)) * inside / 256;
            sum += fabsf(Ch(c, 2) - want); ++n;
        }
    printf("  %s: edge error %.1f over %d pixels, drawn at %u\n", moving ? "moving" : "still", sum / n, n, g2r::RenderWidth());
    printf("  depth wrong at %d of %d pixels\n", wrongDepth, clear);
    CHECK(wrongDepth * 50 < clear);                     // only beside the edges
    return sum / n;
}
static void UpscalerSharpens(uint32_t mode, uint32_t seq) {
    if (!(g2r::UpscaleAvailable() & mode)) { printf("  SKIPPED: not available here\n"); return; }
    FramePacket p = Packet(kUp, kUp, seq);
    p.renderScale = 1 / 1.5f;
    const float soft = EdgeError(p, seq, false);
    p.upscale = G2Upscale(mode, 1, 0);
    const float sharp = EdgeError(p, seq, false);
    CHECK(g2r::RenderWidth() == kUp * 2 / 3);
    CHECK(sharp < soft * 0.7f);
    const float moved = EdgeError(p, seq, true);        // a turn (DLSS lets go of a flat shape that slides over an endless void)
    CHECK(moved < soft * 0.8f);
}
static void test_dlss_sharpens_a_still_edge() { UpscalerSharpens(1, 320); }
static void test_fsr_sharpens_a_still_edge() { UpscalerSharpens(2, 321); }
// ddraw.dll leaves the game's own picture where alpha is 0 (under water, or the game's sky): an upscaler must not fill it
static void test_empty_places_stay_empty_when_upscaled() {
    static std::vector<Targets> keep;
    for (uint32_t mode : {1u, 2u}) {
        if (!(g2r::UpscaleAvailable() & mode)) continue;
        CHECK(g2r::LoadWorld(MakeWorld(340 + mode, 10, 0xFF00FF00, 0).data(), MakeWorld(340 + mode, 10, 0xFF00FF00, 0).size()));
        keep.push_back(MakeTargets(340 + mode, kUp, kUp));
        CHECK(g2r::OpenTargets(GetCurrentProcessId(), 340 + mode, kUp, kUp));
        FramePacket p = Packet(kUp, kUp, 340 + mode);
        p.upscale = G2Upscale(mode, 1, 0);
        uint32_t in = 0, out = 0; float d;
        for (int i = 0; i < 8; ++i) CHECK(g2r::RenderFrame(Next(p)));
        CHECK(g2r::ReadBack(kUp / 2, kUp / 2, &in, &d) && g2r::ReadBack(2, 2, &out, &d));
        printf("  %s: alpha %u in the triangle, %u beside it\n", mode == 1 ? "DLSS" : "FSR", Ch(in, 3), Ch(out, 3));
        CHECK(Ch(in, 3) == 255);
        CHECK(Ch(out, 3) == 0);
    }
    keep.push_back(MakeTargets(343, 64, 64));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 343, 64, 64));
}
static void test_thin_bars_stay_at_a_lower_size() {   // the lantern in the town
    MotionScene(323);
    std::vector<uint32_t> px(32 * 32 + 16 * 16, 0x00FFFFFFu);
    std::fill(px.begin(), px.begin() + 32 * 32, 0xFFFFFFFFu);   // there at full size, gone in the smaller copy
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(ring.data(), ring.size());
    const uint32_t bytes = (uint32_t)px.size() * 4;
    TexRecord r = {0x6204, 32, 32, 2, G2TEX_BGRA8, bytes};
    memcpy(ring.data() + sizeof(TexRingHeader), &r, sizeof(r));
    memcpy(ring.data() + sizeof(TexRingHeader) + sizeof(r), px.data(), bytes);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(bytes);
    g2r::ConsumeTextures(ring.data());
    PutMesh(0x8204, 323, 0x6204, WORLD_ALPHA_TEST);
    VobInstance in = InstanceAt(0x8204, 80, 0xFFFFFFFF);
    FramePacket p = VobPacket(323, 1);
    for (float scale : {1.0f, 0.5f}) {
        p.renderScale = scale;
        uint32_t c; float d;
        CHECK(g2r::RenderFrame(Next(p), &in) && g2r::ReadBack(33, 33, &c, &d));
        printf("  at %.1f: depth %.4f, the quad's %.4f\n", scale, d, DepthAt(80));
        CHECK(fabsf(d - DepthAt(80)) < 1e-4f);
    }
}
// Frame generation: a white square of 80 pixels before a striped wall, moving right 40 pixels a frame.
static const UINT kFg = 512;
static void CopyToFinal(const Targets& t) {   // what ddraw.dll does, without text and bars
    static ComPtr<ID3D12CommandAllocator> al; static ComPtr<ID3D12GraphicsCommandList> cl;
    if (!al) {
        g2r::Device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al));
        g2r::Device()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al.Get(), nullptr, IID_PPV_ARGS(&cl));
        cl->Close();
    }
    g2r::WaitIdle();
    al->Reset(); cl->Reset(al.Get(), nullptr);
    cl->CopyResource(t.final.res.Get(), t.color.res.Get());
    cl->Close();
    ID3D12CommandList* l[] = {cl.Get()};
    g2r::Queue()->ExecuteCommandLists(1, l);
    g2r::WaitIdle();
}
static float SquareCentre(const Shared& s) {   // of the white pixels in the middle row; -1: none
    Targets t; t.color = s;
    auto px = ReadImage(t, kFg, kFg);
    float sum = 0, n = 0;
    for (UINT x = 0; x < kFg; ++x) if (Ch(px[(size_t)kFg / 2 * kFg + x], 1) > 128) { sum += x; ++n; }
    return n > 20 ? sum / n : -1;
}
struct FgScene {
    Targets t;
    FramePacket p;
    VobInstance in;
    float x = 0;
    bool Frame(uint32_t mode, float step) {   // draws the next frame and asks for the one between
        in.world[12] = (x += step) / (kFg / 2.0f) * 80;
        CHECK(g2r::RenderFrame(p = Next(p), &in));
        CopyToFinal(t);
        return g2r::RenderBetween(mode, 0, 0);
    }
};
static FgScene MakeFgScene(uint32_t seq) {
    MotionScene(seq + 100);
    auto wall = MakeWorld(seq, 90, 0xFF000028, 0);   // dark: only the square is counted
    CHECK(g2r::LoadWorld(wall.data(), wall.size()));
    g2r::WantMotion(false);
    static uint32_t gen = 600;
    FgScene s;
    s.t = MakeTargets(++gen, kFg, kFg, true);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), gen, kFg, kFg));
    PutTexture(0x6300, 0xFFFFFFFF);
    PutMesh(0x8300, seq, 0x6300);
    s.p = Packet(kFg, kFg, seq);
    IdentityLut(s.p);
    s.p.instanceCount = 1;
    s.p.frameGen = 1;
    s.in = InstanceAt(0x8300, 80, 0xFFFFFFFF);
    s.in.world[0] = s.in.world[5] = 80.0f / kFg;   // +-50 -> 80 pixels at depth 80
    s.in.world[0] *= 1.6f; s.in.world[5] *= 1.6f;
    s.in.key = 77;
    s.x = -140;
    return s;
}
static void BetweenIsHalfway(uint32_t mode, uint32_t seq) {
    if (!(g2r::FrameGenAvailable() & mode)) { printf("  SKIPPED: not available here (%s)\n", g2r::FrameGenNote()); return; }
    FgScene s = MakeFgScene(seq);
    CHECK(!s.Frame(mode, 0));                    // the first: nothing before it
    bool made = false;
    float was = 0;
    for (int i = 0; i < 6; ++i) { was = SquareCentre(s.t.color); made = s.Frame(mode, 40); }
    CHECK(made);
    const float now = SquareCentre(s.t.color), between = SquareCentre(s.t.between);
    printf("  before %.1f, between %.1f, now %.1f\n", was, between, now);
    CHECK(fabsf(now - was - 40) < 1.5f && fabsf(between - (was + now) / 2) < 4);
}
static void test_dlss_between_frame_is_halfway() { BetweenIsHalfway(1, 330); }
static void test_fsr_between_frame_is_halfway() { BetweenIsHalfway(2, 331); }
static void test_no_between_frame_after_a_cut() {
    for (uint32_t mode : {1u, 2u}) {
        if (!(g2r::FrameGenAvailable() & mode)) continue;
        FgScene s = MakeFgScene(331 + mode);
        s.Frame(mode, 0);
        CHECK(s.Frame(mode, 4));
        s.p.view[14] = -600;                     // somewhere else
        CHECK(!s.Frame(mode, 4));
        CHECK(s.Frame(mode, 4));
        CHECK(g2r::RenderFrame(s.p = Next(s.p), &s.in));   // one frame without a request (a menu): the next follows nothing
        CHECK(!s.Frame(mode, 4));
        CHECK(s.Frame(mode, 4));
        s.p.frameGen = 0;                        // no motion was made for this one
        CHECK(!s.Frame(mode, 4));
    }
    CHECK(!g2r::RenderBetween(0, 0, 0));
}
static void test_missing_library_falls_back() {
    g2r::UpscaleShutdown();
    g2r::UpscaleInit(L"C:\\no such folder");
    CHECK(g2r::UpscaleAvailable() == 0);
    MotionScene(322);
    FramePacket p = Packet(64, 64, 322);
    uint32_t a = 1, b = 2; float d;
    CHECK(g2r::RenderFrame(Next(p)) && g2r::ReadBack(20, 40, &a, &d));
    p.upscale = G2Upscale(1, 3, 0);
    CHECK(g2r::RenderFrame(Next(p)) && g2r::ReadBack(20, 40, &b, &d));
    CHECK(a == b && g2r::RenderWidth() == 64);          // the plain picture at full size
}
static void test_model_constants_carry_node_count() {
    // final review 4: the shader clamps node indices to the model's own nodes (root SRV reads are not bounds-checked)
    ModelInstance m = {};
    m.firstNode = 40; m.nodeCount = 17; m.firstMorphVert = 5; m.morphVertCount = 10;
    uint32_t c[4] = {};
    g2r::ModelConstants(m, 100, c);
    CHECK(c[0] == 40 && c[1] == 5 && c[2] == 10 && c[3] == 17);
    g2r::ModelConstants(m, 12, c);                                 // morph range past the frame's: use the mesh's
    CHECK(c[2] == 0);
}

static void test_skin_blend_of_two_nodes() {
    PutSkinQuad(0x9102, 71, 0x6101, {{0, 0.5f}, {1, 0.5f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].skin[0] = 0x9102; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 2;
    NodeAt(s.nodes(), -1000, 0, 0);
    NodeAt(s.nodes() + 12, 1000, 0, 0);            // the midpoint of the two is the centre
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
    SkinVertex v = {};
    v.weight[0] = v.weight[1] = 0.5f; v.node[1] = 1;
    float n[2][12];
    NodeAt(n[0], 0, 0, 0);
    NodeAt(n[1], 10, 0, 0);
    CHECK(g2r::SkinPosRef(v, n, 0).x == 5);
}

static void test_skin_applies_fatness_along_normal() {
    PutSkinQuad(0x9103, 71, 0x6101, {{0, 1.0f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].skin[0] = 0x9103; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 1;
    s.inst()[0].fatness = 10;                      // pushed 10 x kFatnessScale towards the camera (normal -z)
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    const float want = 80 - 10 * g2r::kFatnessScale;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(want)) < 1e-5f);
    SkinVertex v = {};
    v.weight[0] = 1; v.localNrm[0][1] = 1;
    float n[1][12];
    NodeAt(n[0], 0, 0, 0);
    CHECK(fabsf(g2r::SkinPosRef(v, n, 2).y - 2 * g2r::kFatnessScale) < 1e-6f);
}

static void test_morph_positions_drawn_as_given() {
    // a head: MESH_MORPH_BASE quad whose base positions are far off screen; this frame's positions put it centre
    MeshRecord r;
    auto pay = MeshPayload(0x6101, WORLD_OPAQUE, &r, 0x9104, 71);
    r.kind = MESH_MORPH_BASE;
    MeshVertex* mv = (MeshVertex*)pay.data();
    for (int i = 0; i < 4; ++i) mv[i].pos[0] += 5000;
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].morph = 0x9104; s.inst()[0].morphNode = 0; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(90)) < 1e-5f);   // no positions this frame: base, off screen
    s.inst()[0].morphVertCount = 4;
    for (int i = 0; i < 4; ++i) memcpy(s.morph() + 3 * i, mv[i].pos, 12), s.morph()[3 * i] -= 5000;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
}

static void test_camera_inside_the_head() {   // first person: the camera is 13 cm behind the middle of the head, and the game draws nothing of the player
    static const Targets own = MakeTargets(977, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 977, 64, 64));
    PutTexture(0x6101, 0xFFFFFFFF);
    auto w = MakeWorld(71, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutSkinQuad(0x9101, 71, 0x6101, {{1, 1.0f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(10);
    s.inst()[0].skin[0] = 0x9101; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 2;
    s.inst()[0].morph = 0x9104; s.inst()[0].morphNode = 0;
    NodeAt(s.nodes(), 0, 0, 3);
    NodeAt(s.nodes() + 12, 0, 0, 70);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(90)) < 1e-5f);
    NodeAt(s.nodes(), 0, 0, 40);                   // half a metre in front: somebody else, seen
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
    NodeAt(s.nodes(), 0, 0, 3);
    s.inst()[0].morph = 0;                         // an animal without such a head
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
}

static void test_far_creature_dissolves() {   // as test_far_tree_dissolves
    CHECK(TargetsOpen());
    PutTexture(0x6101, 0xFFFFFFFF);
    auto w = MakeWorld(71, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutSkinQuad(0x9101, 71, 0x6101, {{0, 1.0f}});
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].skin[0] = 0x9101; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    int seen[4];
    const float gone[4] = {0, 0.25f, 0.75f, 1};
    for (int k = 0; k < 4; ++k) {
        s.inst()[0].gone = gone[k];
        CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
        seen[k] = 0;
        for (int y = 28; y < 36; ++y) for (int x = 28; x < 36; ++x) { uint32_t c = 0; float d = 0; CHECK(g2r::ReadBack(x, y, &c, &d)); seen[k] += fabsf(d - DepthAt(80)) < 0.001f; }
    }
    printf("  of 64 pixels: %d %d %d %d\n", seen[0], seen[1], seen[2], seen[3]);
    CHECK(seen[0] == 64 && seen[1] == 48 && seen[2] == 16 && seen[3] == 0);
}
static void test_extra_morph_drawn_with_its_positions() {
    // a skull: MESH_MORPH_BASE quad far off screen at base; its positions (after nothing for the head) put it centre
    MeshRecord r;
    auto pay = MeshPayload(0x6101, WORLD_OPAQUE, &r, 0x9106, 71);
    r.kind = MESH_MORPH_BASE;
    MeshVertex* mv = (MeshVertex*)pay.data();
    for (int i = 0; i < 4; ++i) mv[i].pos[0] += 5000;
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    memcpy(data + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].nodeCount = 1;
    s.inst()[0].extraMorphCount = 1;
    s.inst()[0].extraMorph[0][0] = 0x9106; s.inst()[0].extraMorph[0][1] = 0; s.inst()[0].extraMorph[0][2] = 10;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(90)) < 1e-5f);   // no positions: base, off screen
    s.inst()[0].extraMorph[0][3] = 4;
    for (int i = 0; i < 4; ++i) memcpy(s.morph() + 3 * (10 + i), mv[i].pos, 12), s.morph()[3 * (10 + i)] -= 5000;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
}

static void test_rigid_node_mesh_follows_its_node() {
    PutMesh(0x9105, 71, 0x6101);
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].rigidCount = 1; s.inst()[0].rigid[0][0] = 0x9105; s.inst()[0].rigid[0][1] = 1; s.inst()[0].nodeCount = 2;
    NodeAt(s.nodes(), 1000, 0, 0);
    NodeAt(s.nodes() + 12, 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
    NodeAt(s.nodes() + 12, 0, 0, -5);
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(75)) < 1e-5f);
}

// Phase 1E: a weapon on a node keeps its own shape when the model also has a morphing head (user: every melee weapon
// was drawn wrong - its first vertices took the head's positions)
static void test_rigid_mesh_ignores_head_morph_positions() {
    PutMesh(0x9107, 71, 0x6101);
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(80);
    s.inst()[0].rigidCount = 1; s.inst()[0].rigid[0][0] = 0x9107; s.inst()[0].rigid[0][1] = 0; s.inst()[0].nodeCount = 1;
    s.inst()[0].firstMorphVert = 0; s.inst()[0].morphVertCount = 4;   // a head's positions this frame, far off screen
    for (int i = 0; i < 4; ++i) { s.morph()[3 * i] = 5000; s.morph()[3 * i + 1] = 5000; s.morph()[3 * i + 2] = 0; }
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(71, 0);
    p.modelCount = 1;
    CHECK(fabsf(CentreDepth(p, nullptr, s.b.data()) - DepthAt(80)) < 1e-5f);
}

static void test_hd_carried_item() {
    HdScene s("HELD", {HdQuad(50, 5), HdQuad(1e9f, 1)});   // at 80 still the finest: it would change shape in the hand
    CHECK(s.Settle(true, 1));
    ModelSlotBuf b;
    b.inst()[0] = ModelAt(80);
    b.inst()[0].rigidCount = 1; b.inst()[0].rigid[0][0] = 0x8101; b.inst()[0].rigid[0][1] = 0; b.inst()[0].nodeCount = 1;
    NodeAt(b.nodes(), 0, 0, 0);
    for (int on = 0; on < 2; ++on) {
        s.Draw(on, 1); s.Draw(on, 1);
        FramePacket p = VobPacket(6100, 0);
        p.modelCount = 1; p.highDetail = on;
        CHECK(g2r::RenderFrame(p, nullptr, b.b.data()));
        int red = 0, green = 0;
        for (uint32_t c : ReadImage(g_hdTargets, 64, 64)) { red += Ch(c, 0) > 200 && Ch(c, 1) < 50; green += Ch(c, 1) > 200 && Ch(c, 0) < 50; }
        printf("  carried, detail %d: %d red %d green\n", on, red, green);
        CHECK(on ? red == 16 && green == 0 : red == 0 && green > 500);
    }
}
static FramePacket AsPart(HdScene& s, ModelSlotBuf& b, float z) {   // the scene's quad as the only part of a jointed model
    b.inst()[0] = ModelAt(z);
    b.inst()[0].rigidCount = 1; b.inst()[0].rigid[0][0] = 0x8101; b.inst()[0].rigid[0][1] = 0; b.inst()[0].nodeCount = 1;
    NodeAt(b.nodes(), 0, 0, 0);
    s.Draw(true, 1); s.Draw(true, 1);
    FramePacket p = VobPacket(6100, 0);
    p.modelCount = 1; p.highDetail = 1;
    return p;
}
static void test_hd_parts_versions_dissolve() {   // of a chest or a golem: as still things, not all at once
    HdScene s("PART_0000000B", {HdQuad(40, 50), HdQuad(1e9f, 20)});
    CHECK(s.Settle(true, 1));
    ModelSlotBuf b;
    const FramePacket p = AsPart(s, b, 80);
    CHECK(g2r::RenderFrame(p, nullptr, b.b.data()));
    const auto px = ReadImage(g_hdTargets, 64, 64);
    int ring = 0, n = 0;
    for (int y = 16; y < 48; ++y) for (int x = 16; x < 48; ++x)
        if (x < 24 || x >= 40 || y < 24 || y >= 40) { const uint32_t c = px[(size_t)y * 64 + x]; ring += Ch(c, 0) > 200 && Ch(c, 1) < 50; ++n; }
    printf("  ring %d of %d\n", ring, n);
    CHECK(ring > n * 76 / 100 && ring < n * 84 / 100);
}
static void test_hd_part_inside_the_simple_one_is_lit() {
    if (!g2r::RtAvailable()) return;
    g2r::HdLod l[2] = {HdQuad(1e5f, 50, 5), HdQuad(1e9f, 50)};
    for (auto& x : l) x.subs[0].texId = 0x10000;
    HdScene s("PART_0000000C", {l[0], l[1]});
    for (int i = 0; i < 100; ++i, Sleep(5)) s.Draw(true);
    WorldLight lamp = {{-60, 0, 0}, 900, {1, 1, 1}, 7};
    float r[2];
    for (int on = 0; on < 2; ++on) {
        ModelSlotBuf b;
        FramePacket p = AsPart(s, b, 80);
        p.highDetail = on;
        s.Draw(on, 1); s.Draw(on, 1);
        r[on] = LightAt(p, nullptr, &lamp, 1, {{37, 20}}, 48, b.b.data())[0].r;
    }
    printf("  the game's own %.3f, the sunken one %.3f\n", r[0], r[1]);
    CHECK(r[0] > 0.02f && r[1] > 0.7f * r[0]);
}
static void test_hd_fur_follows_the_bones() {
    if (!g_hdTargets.preview.h) {                          // on its own; else the tests before and after it share them
        g_hdTargets = MakeTargets(610, 64, 64);
        CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64));
    }
    auto w = MakeWorld(6110, 200, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6114, 0xFF00FF00); PutTexture(0x6115, 0xFFFF0000);
    // the game's skin: a quad behind the wall, so that only what grows on it is seen
    SkinVertex v[4] = {};
    for (int i = 0; i < 4; ++i) { v[i].uv[0] = (float)(i >= 2); v[i].uv[1] = (float)(i == 1 || i == 2); }
    const std::string name = g2r::HdFurName(v, 4);
    v[2].weight[1] = 0.5f; v[2].node[1] = 3;
    CHECK(g2r::HdFurName(v, 4) != name);                   // other bones
    const std::wstring d = HdFolder();
    std::vector<g2r::HdBlade> b;
    for (int i = 0; i < 400; ++i) b.push_back(Blade((float)(i % 20) - 10, (float)(i / 20) - 10, 0, 1, i / 400.0f));
    Put(d + L"\\meshes\\" + std::wstring(name.begin(), name.end()) + L".g2hd", FurFile(name.c_str(), 4, 6, 0, b, 2, 7));   // bone 1 rests at x = -7
    g2r::HdOpen(d.c_str());
    PutSkinQuad(0x9111, 6110, 0x6114, {{0, 1.0f}});
    double clock = 9000;
    auto draw = [&](bool on, float x, float far_, uint32_t remap, int* green, int* red) {
        ModelSlotBuf s;
        s.inst()[0] = ModelAt(80 + far_);
        s.inst()[0].skin[0] = 0x9111; s.inst()[0].skinCount = 1; s.inst()[0].nodeCount = 2;
        if (remap) { s.inst()[0].texRemapCount = 1; s.inst()[0].texRemap[0][0] = 0x6114; s.inst()[0].texRemap[0][1] = remap; }
        NodeAt(s.nodes(), 0, 0, 5000);                     // the skin itself is out of the picture
        NodeAt(s.nodes() + 12, x - 7, 0, 0);
        FramePacket p = VobPacket(6110, 0);
        p.modelCount = 1; p.highDetail = on;
        g2r::SetClock(clock += 1);
        CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
        *green = *red = 0;
        float mid = 0;
        const auto im = ReadImage(g_hdTargets, 64, 64);
        for (int i = 0; i < 64 * 64; ++i) {
            const bool g = Ch(im[i], 1) > 100 && Ch(im[i], 0) < 50, r = Ch(im[i], 0) > 100 && Ch(im[i], 1) < 50;
            *green += g; *red += r; if (g || r) mid += i % 64;
        }
        return *green + *red ? mid / (*green + *red) : -1.0f;
    };
    int g = 0, r = 0;
    for (int i = 0; i < 200 && !g; ++i, Sleep(5)) draw(true, 0, 0, 0, &g, &r);
    draw(true, 0, 0, 0, &g, &r);
    const float mid = draw(true, 0, 0, 0, &g, &r);
    printf("  fur: %d green, middle %.1f\n", g, mid);
    CHECK(g > 60 && r == 0 && fabsf(mid - 31.5f) < 1.5f);  // where the skin rests, though the bone's own place is 7 to the side
    int g2 = 0;
    const float aside = draw(true, 20, 0, 0, &g2, &r);
    printf("  its bone 20 to the side: %d green, middle %.1f\n", g2, aside);
    CHECK(abs(g2 - g) < g / 4 && fabsf(aside - mid - 8) < 1.5f);
    draw(true, 0, 0, 0x6115, &g2, &r);                     // this one's picture is another
    CHECK(g2 == 0 && r > 60);
    draw(false, 0, 0, 0, &g2, &r); draw(false, 0, 0, 0, &g2, &r);
    CHECK(g2 == 0 && r == 0);                              // switched off
    g2r::SetClock(-1); g2r::HdClose();
}
static void test_hd_hair_grows_where_the_face_has_it() {
    if (!g_hdTargets.preview.h) { g_hdTargets = MakeTargets(610, 64, 64); CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64)); }   // on its own
    auto w = MakeWorld(6120, 200, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutNamedTexture(0x6124, "FACE_HAIRY", 0xFF00FF00); PutNamedTexture(0x6128, "FACE_BALD", 0xFFFF0000); PutNamedTexture(0x612C, "FACE_OF_A_MOD", 0xFFFF0000);
    MeshRecord rec;
    auto pay = MeshPayload(0x6124, WORLD_OPAQUE, &rec, 0x9121, 6120);
    const MeshVertex* mv = (const MeshVertex*)pay.data();
    std::vector<g2r::HdStrand> s;                          // 20 x 20 of them within 10 cm of the middle, by the corners 0, 1, 2 (its axes' ways)
    const float *o = mv[0].pos, *a = mv[1].pos, *b = mv[2].pos;
    for (int i = 0; i < 400; ++i) {
        const float x = (float)(i % 20) - 10, y = (float)(i / 20) - 10, ax = a[0] - o[0], ay = a[1] - o[1], bx = b[0] - o[0], by = b[1] - o[1], d = ax * by - ay * bx;
        const float u = ((x - o[0]) * by - (y - o[1]) * bx) / d, v = (ax * (y - o[1]) - ay * (x - o[0])) / d;
        const float s0 = 1 - u - v;
        if (s0 < 0 || u < 0 || v < 0) continue;            // the quad's other half
        s.push_back(Strand(x, y, 0, 1, 2, s0, u, s.size() / 400.0f));
    }
    CHECK(s.size() > 150);
    const std::wstring d = HdFolder();
    Put(d + L"\\meshes\\HAIR_HUM_HEAD_T.g2hd", HairFile("HAIR_HUM_HEAD_T", rec.vtxCount, rec.idxCount, s));
    Put(d + L"\\meshes\\HAIR_MAPS.g2hd", MapsFile({{"FACE_BALD", 0, 0, 0, 0}, {"FACE_HAIRY", 255, 0, 217, 0}}));
    g2r::HdOpen(d.c_str());
    PutNamedMesh(0x9121, 6120, 0x6124, "HUM_HEAD_T", MESH_MORPH_BASE);
    double clock = 9500;
    uint32_t worn = 0;
    // the head itself is seen as the wall behind it is not: count what lies in front of it, by its depth
    auto draw = [&](bool on, float x, uint32_t remap, float away, int* n) {
        ModelSlotBuf m;
        m.inst()[0] = ModelAt(80 + away);
        m.inst()[0].morph = 0x9121; m.inst()[0].nodeCount = 1; m.inst()[0].morphVertCount = 4;
        if (worn) { m.inst()[0].skin[0] = worn; m.inst()[0].skinCount = 1; }
        for (int i = 0; i < 4; ++i) { memcpy(m.morph() + 3 * i, mv[i].pos, 12); m.morph()[3 * i] += x; }
        if (remap) { m.inst()[0].texRemapCount = 1; m.inst()[0].texRemap[0][0] = 0x6124; m.inst()[0].texRemap[0][1] = remap; }
        NodeAt(m.nodes(), 0, 0, 0);
        FramePacket p = VobPacket(6120, 0);
        p.modelCount = 1; p.highDetail = on;
        g2r::SetClock(clock += 1);
        CHECK(g2r::RenderFrame(p, nullptr, m.b.data()));
        *n = 0;
        float mid = 0;
        for (int k = 0; k < 64 * 64; ++k) {
            uint32_t c; float z;
            g2r::ReadBack(k % 64, k / 64, &c, &z);
            if (z < DepthAt(80 + away) - 1e-5f) { ++*n; mid += k % 64; }
        }
        return *n ? mid / *n : -1.0f;
    };
    int n = 0, k = 0;
    for (int i = 0; i < 60 && !n; ++i, Sleep(5)) draw(true, 0, 0, 0, &n);
    draw(true, 0, 0, 0, &n);
    const float mid = draw(true, 0, 0, 0, &n);
    printf("  hair: %d pixels, middle %.1f\n", n, mid);
    CHECK(n > 8);                                          // each is a third of a cm wide
    const float aside = draw(true, 10, 0, 0, &k);          // the face moves, so does its hair
    printf("  10 to the side: %d, middle %.1f\n", k, aside);
    CHECK(abs(k - n) < 5 && fabsf(aside - mid - 4) < 0.6f);
    draw(true, 0, 0x6128, 0, &k); CHECK(k == 0);           // a bald man's picture on the same head
    draw(true, 0, 0x612C, 0, &k); CHECK(k == 0);           // one without a map
    // under a helmet, which is a part of the armour that hangs on the head's bone, none grows; a collar on it is no helmet
    auto wear = [&](uint32_t id, float up) {
        std::vector<uint8_t> pay2;
        for (int i = 0; i < 12; ++i) { SkinVertex v = {}; v.local[0][0] = up + (float)(i % 3); v.local[0][1] = 9000.0f + i; v.localNrm[0][2] = -1; v.weight[0] = 1; Add(pay2, v); }
        for (uint32_t i = 0; i < 12; ++i) Add(pay2, i);
        const MeshSub sub = {0, WORLD_OPAQUE, 0, 12, 1.0f};
        Add(pay2, sub);
        const MeshRecord r = {id, 6120, 12, 12, 1, (uint32_t)pay2.size(), (uint32_t)MESH_SKINNED, 0};
        std::vector<uint8_t> ring(sizeof(TexRingHeader) + pay2.size() + 4096);
        G2TexRingInit(ring.data(), ring.size());
        memcpy(ring.data() + sizeof(TexRingHeader), &r, sizeof(r));
        memcpy(ring.data() + sizeof(TexRingHeader) + sizeof(r), pay2.data(), pay2.size());
        ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
        g2r::ConsumeMeshes(ring.data());
    };
    wear(0x9131, 14); wear(0x9132, 3);
    worn = 0x9132; draw(true, 0, 0, 0, &k); draw(true, 0, 0, 0, &k); printf("  with a collar: %d\n", k); CHECK(abs(k - n) < 5);
    worn = 0x9131; draw(true, 0, 0, 0, &k); printf("  with a helmet: %d\n", k); CHECK(k == 0);
    worn = 0;
    draw(false, 0, 0, 0, &k); draw(false, 0, 0, 0, &k); CHECK(k == 0);
    g2r::SetClock(-1); g2r::HdClose();
}
static void test_hd_moving_item_follows_the_games_points() {   // a bow being drawn
    for (int bound = 0; bound < 2; ++bound) {
        g2r::HdLod q = HdQuad(1e9f, 5);
        if (bound) Bind(&q);
        HdScene s(bound ? "BOWS" : "STIFF", {q});
        PutNamedMesh(0x8102, 6100, 0x6104, bound ? "BOWS" : "STIFF", MESH_MORPH_BASE);
        CHECK(s.Settle(true, 1));                              // its file is there: the object behind shows it
        MeshRecord r;
        auto pay = MeshPayload(0x6104, WORLD_OPAQUE, &r, 0x8102, 6100);
        const MeshVertex* mv = (const MeshVertex*)pay.data();
        int at[3] = {};
        for (int step = 0; step < 3; ++step) {                 // no positions this frame; at rest; 20 to the side
            ModelSlotBuf b;
            b.inst()[0] = ModelAt(80);
            b.inst()[0].nodeCount = 1; b.inst()[0].extraMorphCount = 1;
            b.inst()[0].extraMorph[0][0] = 0x8102; b.inst()[0].extraMorph[0][2] = 10; b.inst()[0].extraMorph[0][3] = step ? 4 : 0;
            float mid = 0;
            for (int i = 0; i < 4; ++i) mid += mv[i].pos[0] / 4;
            for (int i = 0; i < 4; ++i) { memcpy(b.morph() + 3 * (10 + i), mv[i].pos, 12); b.morph()[3 * (10 + i)] += step == 2 ? 20 - mid : -mid; }
            NodeAt(b.nodes(), 0, 0, 0);
            FramePacket p = VobPacket(6100, 0);
            p.modelCount = 1; p.highDetail = 1;
            for (int twice = 0; twice < 2; ++twice) { s.clock += 1; g2r::SetClock(s.clock); CHECK(g2r::RenderFrame(p, nullptr, b.b.data())); }
            const auto image = ReadImage(g_hdTargets, 64, 64);
            int red = 0, green = 0; float x = 0;
            for (int i = 0; i < 64 * 64; ++i) { const bool is = Ch(image[i], 0) > 200 && Ch(image[i], 1) < 50; red += is; x += is ? i % 64 : 0; green += Ch(image[i], 1) > 200 && Ch(image[i], 0) < 50; }
            at[step] = red ? (int)(x / red + 0.5f) : -1;
            printf("  %s, step %d: %d red around column %d, %d green\n", bound ? "bound" : "stiff", step, red, at[step], green);
            if (bound) CHECK(red == 16 && green == 0); else CHECK(red == 0 && green > 200);   // made for a still model: the game's own bends
        }
        if (bound) CHECK(at[0] == at[1] && at[2] == at[1] + 8);
    }
}
// Rays meet the game's strips of a water plant, not the leaves 5 cm behind them: those must not lie in the shadow of what is not drawn.
static void test_hd_moving_item_inside_the_simple_one_is_lit() {
    if (!g2r::RtAvailable()) return;
    if (!g_hdTargets.preview.h) { g_hdTargets = MakeTargets(610, 64, 64); CHECK(g2r::OpenTargets(GetCurrentProcessId(), 610, 64, 64)); }
    g2r::HdLod l[2] = {HdQuad(1e5f, 50, 5), HdQuad(1e9f, 50)};
    for (auto& x : l) { x.subs[0].texId = 0x10000; Bind(&x); }
    HdScene s("SUNKWEED", {l[0], l[1]});
    PutNamedMesh(0x8103, 6100, 0x6104, "SUNKWEED", MESH_MORPH_BASE);
    for (int i = 0; i < 100; ++i, Sleep(5)) s.Draw(true);
    WorldLight lamp = {{-60, 0, 0}, 900, {1, 1, 1}, 7};
    for (int extra = 0; extra < 2; ++extra) {              // a head, and another morphed thing
        float r[2];
        for (int on = 0; on < 2; ++on) {
            ModelSlotBuf b;
            b.inst()[0] = ModelAt(80);
            b.inst()[0].nodeCount = 1;
            if (extra) { b.inst()[0].extraMorphCount = 1; b.inst()[0].extraMorph[0][0] = 0x8103; }
            else b.inst()[0].morph = 0x8103;
            NodeAt(b.nodes(), 0, 0, 0);
            FramePacket p = VobPacket(6100, 0);
            p.modelCount = 1; p.highDetail = on;
            for (int k = 0; k < 2; ++k) { s.clock += 1; g2r::SetClock(s.clock); CHECK(g2r::RenderFrame(Next(p), nullptr, b.b.data())); }
            r[on] = LightAt(p, nullptr, &lamp, 1, {{37, 20}}, 48, b.b.data())[0].r;
        }
        printf("  %s: the game's own %.3f, the sunken one %.3f\n", extra ? "another part" : "head", r[0], r[1]);
        CHECK(r[0] > 0.02f && r[1] > 0.7f * r[0]);
    }
}
static void test_tonemap_midtones_near_identity() {
    for (float x : {0.05f, 0.1f, 0.3f, 0.5f, 0.6f}) CHECK(fabsf(Tm(x) - x) <= 0.04f * x);
}
static void test_tonemap_highlights_compress() {
    CHECK(Tm(4.0f) < 1.0f && Tm(4.0f) > 0.9f);
    float prev = -1;
    for (float x = 0; x <= 16.0f; x += 0.01f) { const float y = Tm(x); CHECK(y >= prev && y <= 1.0f); prev = y; if (y < prev) break; }
    CHECK(Tm(2.0f, 0.5f) == Tm(1.0f));   // exposure scales the input
}
static void test_tonemap_off_is_identity_clamped() {
    CHECK(Tm(0.3f, 1, false) == 0.3f && Tm(1.0f, 1, false) == 1.0f && Tm(4.0f, 1, false) == 1.0f && Tm(-1.0f, 1, false) == 0.0f);
}

// ---- Phase 1E Task 5: inventory previews into the atlas
static void test_preview_cell_rect() {
    uint32_t r[4] = {};
    G2PreviewCellRect(17, r);
    CHECK(r[0] == 2688 && r[1] == 384 && r[2] == 384 && r[3] == 384);
    G2PreviewCellRect(0, r);
    CHECK(r[0] == 0 && r[1] == 0);
    G2PreviewCellRect(99, r);
    CHECK(r[0] == 3456 && r[1] == 3456 && r[0] + r[2] <= kG2PreviewAtlas);
}
static void test_preview_renders_into_its_cell() {
    Targets t = MakeTargets(9, 64, 64);
    CHECK(t.preview.h);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 9, 64, 64));
    CHECK(g2r::HasPreviewAtlas());
    PutTexture(0x9101, 0xFFFFFFFF);
    auto w = MakeWorld(90, 90, 0xFF0000FF, 0);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutMesh(0x9201, 90, 0x9101);
    PreviewInstance pi = {};
    pi.meshId = 0x9201; pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Identity(pi.objToView);
    pi.objToView[0] = pi.objToView[10] = -1;     // its front, as the engine counts it
    pi.objToView[14] = 80;                       // the quad 80 in front of the item camera
    Perspective(pi.proj);
    FramePacket p = VobPacket(90, 0);
    p.previewCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
    uint32_t c = 0;
    CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + kG2PreviewCell / 2, kG2PreviewCell / 2, &c));
    CHECK(Ch(c, 0) == 255 && Ch(c, 3) == 255);
    printf("  cell 3 centre %08X\n", c);
    CHECK(g2r::ReadBackPreview(2 * kG2PreviewCell + kG2PreviewCell / 2, kG2PreviewCell / 2, &c) && Ch(c, 3) == 0);
    CHECK(g2r::ReadBackPreview(4 * kG2PreviewCell + kG2PreviewCell / 2, kG2PreviewCell / 2, &c) && Ch(c, 3) == 0);
    CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + 2, 2, &c) && Ch(c, 3) == 0);   // the cell's corner: cleared, outside the quad
    pi.meshId = 0x9999;                          // a mesh g2render lacks: the cell is still cleared
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
    CHECK(g2r::ReadBackPreview(3 * kG2PreviewCell + kG2PreviewCell / 2, kG2PreviewCell / 2, &c) && Ch(c, 3) == 0);
}

// ---- Phase 1E Task 7: grass clutter
struct Ground {   // a quad of side cm at (x, y, 0), flat or standing
    WorldVertex v[4] = {};
    uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    WorldGroup g = {0, 0, 0, 6};
    WorldMaterial m = {0, WORLD_OPAQUE, 0, 0, 1};
    Ground(float x, float y, float side, bool wall = false) {
        const float q[4][2] = {{0, 0}, {side, 0}, {side, side}, {0, side}};
        for (int i = 0; i < 4; ++i) {
            v[i].pos[0] = x + q[i][0];
            v[i].pos[1] = y + (wall ? q[i][1] : 0);
            v[i].pos[2] = wall ? 0 : q[i][1];
            v[i].nrm[wall ? 2 : 1] = 1;
            v[i].color = i < 2 ? 0xFF000000 : 0xFFFFFFFF;   // darker towards z = 0
        }
    }
    void Build(uint32_t seq) { g2r::ClutterBuild(v, 4, idx, 6, &g, 1, &m, seq); }
};
static std::vector<g2r::ClutterInstance> Gather(float x, float z, float r, float density, uint32_t protos = 1, uint32_t* start = nullptr) {
    std::vector<g2r::ClutterInstance> o(20000);
    uint32_t s[5];
    const float cam[3] = {x, 0, z};
    o.resize(g2r::ClutterGather(cam, r, 0, density, protos, o.data(), (uint32_t)o.size(), start ? start : s));
    return o;
}
static void test_clutter_density() {
    Ground(0, 0, 2000).Build(1);                       // 20 m x 20 m
    auto o = Gather(1000, 1000, 5000, 6);
    printf("  %zu grass (want 2400)\n", o.size());
    CHECK(o.size() >= 2280 && o.size() <= 2520);
    bool in = true, lit = true;
    float low = 9, high = 0;                           // patches of short and tall grass
    for (auto& i : o) { low = (std::min)(low, i.scale); high = (std::max)(high, i.scale); }
    CHECK(low < 0.7f && high > 1.25f);
    for (auto& i : o) {
        in = in && i.pos[0] >= 0 && i.pos[0] <= 2000 && i.pos[2] >= 0 && i.pos[2] <= 2000 && i.pos[1] == 0 && i.scale >= 0.44f && i.scale <= 1.8f;
        lit = lit && Near((int)(i.color & 255), (int)(i.pos[2] / 2000 * 255), 2);
    }
    CHECK(in && lit);
    CHECK(Gather(1000, 1000, 5000, 0).empty() && Gather(90000, 1000, 5000, 6).empty());
    uint32_t start[5];
    o = Gather(1000, 1000, 5000, 6, 3, start);
    bool sorted = true;
    for (uint32_t k = 0; k < 3; ++k) for (uint32_t i = start[k]; i < start[k + 1]; ++i) sorted = sorted && o[i].proto == k;
    CHECK(sorted && start[3] == o.size() && start[1] > 600 && start[2] - start[1] > 600);
}
static void test_clutter_points_stable() {
    Ground(0, 0, 5000).Build(1);
    auto a = Gather(2000, 2500, 1000, 6), b = Gather(2100, 2500, 1000, 6);
    auto inBoth = [](const g2r::ClutterInstance& i) { return hypotf(i.pos[0] - 2000, i.pos[2] - 2500) < 999 && hypotf(i.pos[0] - 2100, i.pos[2] - 2500) < 999; };
    std::vector<std::pair<float, float>> pa, pb;
    for (auto& i : a) if (inBoth(i)) pa.push_back({i.pos[0], i.pos[2]});
    for (auto& i : b) if (inBoth(i)) pb.push_back({i.pos[0], i.pos[2]});
    std::sort(pa.begin(), pa.end()); std::sort(pb.begin(), pb.end());
    CHECK(pa.size() > 1000 && pa == pb);
}
static void test_clutter_reaches_far_and_thins_out() {
    std::vector<WorldVertex> v; std::vector<uint32_t> idx;         // 300 m x 300 m in 3 m tiles
    for (int x = 0; x < 100; ++x) for (int z = 0; z < 100; ++z) {
        const uint32_t b = (uint32_t)v.size();
        for (int k = 0; k < 4; ++k) {
            WorldVertex w = {};
            w.pos[0] = 300.0f * (x + (k == 1 || k == 2)); w.pos[2] = 300.0f * (z + (k >= 2)); w.nrm[1] = 1; w.color = 0xFFFFFFFF;
            v.push_back(w);
        }
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(b + k);
    }
    WorldGroup g = {0, 0, 0, (uint32_t)idx.size()};
    WorldMaterial m = {0, WORLD_OPAQUE, 0, 0, 1};
    g2r::ClutterBuild(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), &g, 1, &m, 1);
    std::vector<g2r::ClutterInstance> o(g2r::kClutterMax);
    uint32_t s[5];
    const float cam[3] = {15000, 0, 15000};
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    const uint32_t n = g2r::ClutterGather(cam, 12000, 800, 6, 1, o.data(), g2r::kClutterMax, s);
    QueryPerformanceCounter(&t1);
    int close = 0, mid = 0, far_ = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const float d = hypotf(o[i].pos[0] - cam[0], o[i].pos[2] - cam[2]);
        close += d < 1500; mid += d > 4000 && d < 5000; far_ += d > 9000 && d < 10000;
    }
    printf("  %u grass in %.1f ms; within 15 m %d, 40-50 m %d, 90-100 m %d\n", n, (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart, close, mid, far_);
    CHECK(close > 4240 * 0.93 && close < 4240 * 1.07);             // full density near the player
    CHECK(mid > 1000 && far_ > 300);                               // still grass far away
    CHECK(n < 80000);
    // what stands for a camera anywhere within the slack was in the gather
    const float cam2[3] = {15700, 0, 15000};
    std::vector<g2r::ClutterInstance> o2(g2r::kClutterMax);
    const uint32_t n2 = g2r::ClutterGather(cam2, 12000, 0, 6, 1, o2.data(), g2r::kClutterMax, s);
    std::vector<std::pair<float, float>> a, b;
    for (uint32_t i = 0; i < n; ++i) a.push_back({o[i].pos[0], o[i].pos[2]});
    for (uint32_t i = 0; i < n2; ++i) b.push_back({o2[i].pos[0], o2[i].pos[2]});
    std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end());
    CHECK(n2 > 10000 && std::includes(a.begin(), a.end(), b.begin(), b.end()));
}
static void test_clutter_out_of_view_left_out() {
    const FramePacket p = Packet(64, 64, 1);                       // looks along +z from the origin
    g2r::ClutterInstance in[5] = {}, out[5];
    const float at[5][3] = {{0, 0, 1000}, {0, 0, -1000}, {9000, 0, 500}, {-900, -20, 1000}, {0, 0, 5000}};
    for (int i = 0; i < 5; ++i) memcpy(in[i].pos, at[i], 12);
    const uint32_t start[5] = {0, 2, 5, 5, 5};                     // two prototypes
    uint32_t s[5];
    CHECK(g2r::ClutterVisible(in, start, p.view, p.proj, out, s) == 3);
    CHECK(s[0] == 0 && s[1] == 1 && s[2] == 3 && s[4] == 3);
    CHECK(out[0].pos[2] == 1000 && out[1].pos[0] == -900 && out[2].pos[2] == 5000);
}
static void test_clutter_skips_steep_and_other_ground() {
    Ground(0, 0, 2000, true).Build(1);
    CHECK(Gather(1000, 0, 5000, 6).empty());
    Ground s(0, 0, 2000);
    s.m.clutter = 0;
    s.Build(1);
    CHECK(Gather(1000, 1000, 5000, 6).empty());
    s.m.clutter = 1; s.g.lmTexId = 5;                  // lightmapped: indoors
    s.Build(1);
    CHECK(Gather(1000, 1000, 5000, 6).empty());
    s.g.lmTexId = 0; s.idx[4] = 77;                    // a bad index: that triangle is left out
    s.Build(1);
    CHECK(g2r::ClutterTriangles() == 1);
}
static void test_clutter_rebuilt_for_new_world() {
    Ground(0, 0, 2000).Build(1);
    CHECK(!Gather(1000, 1000, 5000, 6).empty());
    Ground(100000, 0, 2000).Build(2);
    CHECK(g2r::ClutterWorld() == 2 && Gather(1000, 1000, 5000, 6).empty() && !Gather(101000, 1000, 5000, 6).empty());
}
static int GreenPixels() {
    int n = 0;
    for (int y = 2; y < 64; y += 4) for (int x = 2; x < 64; x += 4) {
        uint32_t c = 0; float d = 0;
        if (g2r::ReadBack(x, y, &c, &d) && Ch(c, 1) > 100 && Ch(c, 0) < 50) ++n;
    }
    return n;
}
static void test_clutter_drawn_on_the_ground() {
    auto w = MakeWorld(910, 10, 0xFFFFFFFF, 0);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
    const float q[3][3] = {{-300, -20, -100}, {300, -20, -100}, {0, -20, 400}};
    for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].nrm[1] = 1; v[i].nrm[2] = 0; v[i].color = 0xFFFFFFFF; }
    ((WorldMaterial*)(w.data() + h.matOffset))->clutter = 1;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x9101, 0xFF00FF00);                    // green grass on a white ground 20 below the camera
    PutMesh(0x9201, 910, 0x9101);
    FramePacket p = Packet(64, 64, 910);
    IdentityLut(p);
    CHECK(g2r::RenderFrame(p));
    CHECK(GreenPixels() == 0);                         // off: density 0
    p.clutterDensity = 40; p.clutterRadius = 300; p.clutterMesh[1] = 0x9201;
    CHECK(g2r::RenderFrame(p));
    const int on = GreenPixels();
    printf("  grass covers %d of 256 samples\n", on);
    CHECK(on > 10);
    p.clutterMesh[1] = 0x9999;                         // the mesh has not arrived: no grass, no crash
    CHECK(g2r::RenderFrame(p));
    CHECK(GreenPixels() == 0);
}

// ---- the forest floor (floor.h)
// 80 x 80 m of ground at 0 with a crown 10 m up over the half x < 4000; soil: the ground's clutter
struct Woods {
    std::vector<WorldVertex> v; std::vector<uint32_t> idx;
    WorldGroup g[2]; WorldMaterial m[2] = {};
    Woods(uint32_t soil, bool crown = true) {
        auto quad = [&](float x0, float x1, float z0, float z1, float y) {
            const uint32_t n = (uint32_t)v.size();
            const float q[4][2] = {{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}};
            for (auto& c : q) { WorldVertex w = {}; w.pos[0] = c[0]; w.pos[1] = y; w.pos[2] = c[1]; w.nrm[1] = 1; w.color = 0xFF808080; v.push_back(w); }
            for (uint32_t i : {0, 1, 2, 0, 2, 3}) idx.push_back(n + i);
        };
        quad(0, 8000, 0, 8000, 0);
        g[0] = {0, 0, 0, 6};
        for (int x = 0; x < 10; ++x) for (int z = 0; z < 20; ++z) quad(x * 400.0f, x * 400.0f + 400, z * 400.0f, z * 400.0f + 400, 1000);
        g[1] = {1, 0, 6, (uint32_t)idx.size() - 6};
        m[0].clutter = soil; m[1].treePart = crown ? WORLD_NEEDLES : WORLD_NO_TREE;
    }
    void Build(uint32_t seq) { g2r::FloorBuild(v.data(), (uint32_t)v.size(), idx.data(), (uint32_t)idx.size(), g, 2, m, seq); }
};
static std::vector<g2r::FloorInstance> FloorAt(float x, float z, uint32_t start[g2r::FLOOR_KINDS + 1], float amount = 1) {
    std::vector<g2r::FloorInstance> o(g2r::kFloorMax);
    const float cam[3] = {x, 170, z};
    o.resize(g2r::FloorGather(cam, 0, amount, o.data(), g2r::kFloorMax, start));
    return o;
}
static void test_floor_grows_under_trees() {
    using namespace g2r;
    Woods w(1);
    w.Build(51);
    uint32_t s[FLOOR_KINDS + 1];
    CHECK(FloorWorld() == 51 && FloorTriangles() == 2 && FloorWood(1500, 4000) > 0.95f && FloorWood(6500, 4000) < 0.05f);
    auto in = FloorAt(1500, 4000, s);
    for (int k = 0; k < FLOOR_KINDS; ++k) { printf("  %u", s[k + 1] - s[k]); CHECK(s[k + 1] > s[k]); }
    int open = 0, wood = 0;
    for (uint32_t i = s[FLOOR_LEAVES]; i < s[FLOOR_SPROUT]; ++i) ++(in[i].pos[0] > 4800 ? open : wood);
    printf("; leaves and ferns in the open %d, under trees %d\n", open, wood);
    CHECK(open == 0 && wood > 500);
    FloorAt(6500, 4000, s);
    CHECK(s[FLOOR_BLADES + 1] > s[FLOOR_BLADES]);      // tall grass stands in meadows too
    // the dark soil of the deep forest needs no crowns
    Woods dark(2, false);
    dark.Build(52);
    FloorAt(6500, 4000, s);
    CHECK(s[FLOOR_FERN + 1] > s[FLOOR_FERN] && s[FLOOR_LEAVES + 1] > s[FLOOR_LEAVES]);
    CHECK(FloorAt(6500, 4000, s, 0).empty());
    Woods none(0);
    none.Build(53);
    CHECK(FloorTriangles() == 0 && FloorAt(1500, 4000, s).empty());
    Woods room(2);
    room.g[0].lmTexId = 7;                               // indoors
    room.Build(54);
    CHECK(FloorTriangles() == 0);
}
static void test_floor_plants_stay_where_they_are() {
    using namespace g2r;
    Woods w(2);
    w.Build(55);
    uint32_t s[FLOOR_KINDS + 1], t[FLOOR_KINDS + 1];
    auto a = FloorAt(4000, 4000, s), b = FloorAt(4150, 4000, t);
    uint32_t lost = 0, all = 0;
    for (uint32_t i = s[FLOOR_SPROUT]; i < s[FLOOR_SPROUT + 1]; ++i) {
        if (hypotf(a[i].pos[0] - 4000, a[i].pos[2] - 4000) > 1000) continue;
        ++all;
        bool found = false;
        for (uint32_t j = t[FLOOR_SPROUT]; j < t[FLOOR_SPROUT + 1]; ++j) found |= !memcmp(&a[i], &b[j], sizeof(a[i]));
        lost += !found;
    }
    CHECK(all > 20 && lost == 0);
    // what is gathered ahead (slack) holds everything that is wanted until the player has walked so far
    std::vector<FloorInstance> wide(60000), here(60000);
    const float cam[3] = {4000, 160, 4000}, on[3] = {4560, 160, 4560};
    FloorGather(cam, 800, 1, wide.data(), 60000, s);
    FloorGather(on, 0, 1, here.data(), 60000, t);
    lost = 0;
    for (uint32_t k = 0; k < FLOOR_KINDS; ++k) for (uint32_t j = t[k]; j < t[k + 1]; ++j) {
        bool found = false;
        for (uint32_t i = s[k]; i < s[k + 1] && !found; ++i) found = !memcmp(&wide[i], &here[j], sizeof(here[j]));
        lost += !found;
    }
    printf("  %u of %u missing 8 m farther on\n", lost, t[FLOOR_KINDS]);
    CHECK(t[FLOOR_KINDS] > 100 && lost == 0);
}
static void test_floor_meshes_are_whole() {
    using namespace g2r;
    for (uint32_t k = 0; k < FLOOR_FLIES; ++k) {
        const FloorMesh m = FloorMeshOf(k);
        float lo = 1e9f, hi = -1e9f, wide = 0;
        CHECK(m.i.size() >= 30 && m.i.size() % 3 == 0 && m.i.size() <= 3 * 900);
        for (uint16_t i : m.i) CHECK(i < m.v.size());
        for (const MeshVertex& v : m.v) {
            lo = fminf(lo, v.pos[1]); hi = fmaxf(hi, v.pos[1]); wide = fmaxf(wide, hypotf(v.pos[0], v.pos[2]));
            const float n = sqrtf(v.nrm[0] * v.nrm[0] + v.nrm[1] * v.nrm[1] + v.nrm[2] * v.nrm[2]);
            CHECK(fabsf(n - 1) < 0.01f && v.uv[0] >= 0 && v.uv[0] <= 1 && v.uv[1] >= 0 && v.uv[1] <= 1);
        }
        printf("  kind %u: %zu triangles, %.0f..%.0f cm high, %.0f wide\n", k, m.i.size() / 3, lo, hi, wide);
        CHECK(lo > -3 && hi <= 75 && hi <= m.height + 0.1f && wide > 5 && wide < 90);
    }
}
static void test_floor_is_drawn_and_can_be_switched_off() {
    if (!TargetsOpen()) return;
    for (int traced = 0; traced < (g2r::RtAvailable() ? 2 : 1); ++traced) {
        auto w = MakeWorld(920 + traced, 10, 0xFFFFFFFF, 0);
        WorldHeader h; memcpy(&h, w.data(), sizeof(h));
        WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
        const float q[3][3] = {{-3000, -100, -100}, {3000, -100, -100}, {0, -100, 4000}};
        for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].nrm[1] = 1; v[i].nrm[2] = 0; v[i].color = 0xFFFFFFFF; }
        ((WorldMaterial*)(w.data() + h.matOffset))->clutter = 2;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = Packet(64, 64, 920 + traced); p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
        IdentityLut(p);
        if (traced) { p.rays = 2; p.sky = SkyAt(12); }
        uint32_t c = 0; float d = 0, was[256], now[256];
        auto depths = [&](float* o) { CHECK(g2r::RenderFrame(Next(p))); for (int i = 0; i < 256; ++i) { CHECK(g2r::ReadBack(2 + i % 16 * 4, 33 + i / 16, &c, &d)); o[i] = d; } };
        depths(was);
        p.floor = 2;
        depths(now);
        int nearer = 0;
        for (int i = 0; i < 256; ++i) nearer += now[i] < was[i] - 1e-6f;
        printf("  plants in %d of 256 places\n", nearer);
        CHECK(nearer > 40);
        p.floor = 0;
        depths(now);
        CHECK(!memcmp(was, now, sizeof(was)));
    }
}
// Ledges on rock: light and shade that the flat picture does not have; nothing on other ground, nor with High-Detail Models off
static void test_rock_has_ledges() {
    if (!TargetsOpen()) return;
    float spread[2][4] = {}, mean[2][4] = {};            // [rays][rock off, on, other ground, far away]
    for (int rays = 0; rays < (g2r::RtAvailable() ? 2 : 1); ++rays) for (int k = 0; k < 4; ++k) {
        const uint32_t seq = 940 + rays * 4 + k;
        const float z = k == 3 ? 40000.0f : 900.0f;
        auto w = MakeWorld(seq, 10, 0xFF808080, 0);
        WorldHeader h; memcpy(&h, w.data(), sizeof(h));
        WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
        const float q[3][3] = {{-6 * z, -4 * z, z}, {0, 8 * z, z}, {6 * z, -4 * z, z}};
        for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].nrm[0] = v[i].nrm[1] = 0; v[i].nrm[2] = -0.6f; }   // as between two corners that look different ways
        WorldMaterial* m = (WorldMaterial*)(w.data() + h.matOffset);
        m->land = 1; m->rock = k != 2;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = Packet(64, 64, seq); p.farPlane = 80000; p.proj[10] = 80000 / (80000 - kNear); p.proj[14] = -kNear * 80000 / (80000 - kNear);
        IdentityLut(p);
        p.sky = SkyAt(14);
        const float s[3] = {0.3f, 0.5f, -0.812404f}; memcpy(p.sky.sunDir, s, 12);
        p.rays = rays * 2; p.highDetail = k != 0; p.exposure = 0.6f;
        for (int f = 0; f < 90; ++f) { g2r::SetClock(20000 + seq * 10 + f / 30.0); CHECK(g2r::RenderFrame(Next(p))); }
        float sum = 0, sq = 0;
        for (int i = 0; i < 400; ++i) { uint32_t c = 0; float d = 0; g2r::ReadBack(12 + i % 20 * 2, 12 + i / 20 * 2, &c, &d); const float b = (float)Ch(c, 1); sum += b; sq += b * b; }
        mean[rays][k] = sum / 400;
        spread[rays][k] = sqrtf(fmaxf(0, sq / 400 - sum / 400 * (sum / 400)));
    }
    g2r::SetClock(-1);
    for (int r = 0; r < 2; ++r) printf("  rays %d: light and its spread: off %.0f %.1f, rock %.0f %.1f, other %.0f %.1f, 400 m away %.0f %.1f\n", r * 2, mean[r][0], spread[r][0], mean[r][1], spread[r][1], mean[r][2], spread[r][2], mean[r][3], spread[r][3]);
    for (int r = 0; r < (g2r::RtAvailable() ? 2 : 1); ++r) {
        CHECK(spread[r][0] < 3 && spread[r][2] < 3 && spread[r][3] < 5 && mean[r][0] > 40);
        CHECK(fabsf(mean[r][3] - mean[r][0]) < 4);           // nothing changes where the ledges end
        CHECK(spread[r][1] > spread[r][0] + 6 && fabsf(mean[r][1] - mean[r][0]) < 0.25f * mean[r][0]);
    }
}
// A picture stretched over a cliff gets grain from itself at its true size
static void test_stretched_rock_gets_grain() {
    if (!TargetsOpen()) return;
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 64 * 64 * 4 + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {0x6A01, 64, 64, 1, G2TEX_BGRA8, 64 * 64 * 4};
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r));
    for (int i = 0; i < 64 * 64; ++i) { const uint32_t c = (i / 8 + i / 512) & 1 ? 0xFFC0C0C0 : 0xFF606060; memcpy(data + sizeof(r) + 4 * i, &c, 4); }   // squares of 8 points
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(64 * 64 * 4);
    g2r::ConsumeTextures(ring.data());
    float spread[2] = {};
    {
        for (int on = 0; on < 2; ++on) {
            const uint32_t seq = 960 + on;
            auto w = MakeWorld(seq, 10, 0xFFFFFFFF, 0x6A01);
            WorldHeader h; memcpy(&h, w.data(), sizeof(h));
            WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
            const float q[3][3] = {{-600, -400, 100}, {0, 800, 100}, {600, -400, 100}}, per = 60000;   // cm the picture covers
            for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].uv[0] = 0.03f + q[i][0] / per; v[i].uv[1] = 0.03f + q[i][1] / per; v[i].nrm[0] = v[i].nrm[1] = 0; v[i].nrm[2] = -1; }
            WorldMaterial* m = (WorldMaterial*)(w.data() + h.matOffset);
            m->land = 1; m->rock = 1;
            CHECK(g2r::LoadWorld(w.data(), w.size()));
            FramePacket p = Packet(64, 64, seq); p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
            IdentityLut(p);
            p.highDetail = on;
            for (int f = 0; f < 60; ++f) { g2r::SetClock(30000 + seq * 10 + f / 30.0); CHECK(g2r::RenderFrame(Next(p))); }
            float sum = 0, sq = 0;
            for (int i = 0; i < 400; ++i) { uint32_t c = 0; float d = 0; g2r::ReadBack(12 + i % 20 * 2, 12 + i / 20 * 2, &c, &d); const float b = (float)Ch(c, 1); sum += b; sq += b * b; }
            spread[on] = sqrtf(fmaxf(0, sq / 400 - sum / 400 * (sum / 400)));
        }
    }
    g2r::SetClock(-1);
    printf("  spread of a stretched picture %.1f, with ledges and grain %.1f\n", spread[0], spread[1]);
    CHECK(spread[0] < 3 && spread[1] > 22);                  // the ledges alone: 15
}
// The grain goes by how fine the picture is. When the pack's enlarged one comes in over half a second, the grain must not go at once
static void test_rock_grain_changes_slowly() {
    if (!TargetsOpen()) return;
    auto square = [](int x, int y, int n) { return (x * 8 / n + y * 8 / n) & 1 ? 0xFFC0C0C0 : 0xFF606060; };   // 8 x 8 squares, at any size
    std::vector<uint8_t> file;
    TexRecord r = {};
    r.w = r.h = 256; r.levels = 9; r.fmt = G2TEX_BGRA8; strcpy_s(r.name, "ROCK_SLOW");
    for (int l = 0; l < 9; ++l) r.bytes += (256 >> l) * (256 >> l) * 4;
    Add(file, r);
    for (int l = 0; l < 9; ++l) for (int y = 0; y < 256 >> l; ++y) for (int x = 0; x < 256 >> l; ++x) Add(file, l > 5 ? 0xFF909090 : (uint32_t)square(x, y, 256 >> l));
    const std::wstring dir = HdFolder();
    Put(dir + L"\\textures\\ROCK_SLOW.g2t", Packed(g2r::kHdTexMagic, file));
    g2r::HdTexOpen(dir.c_str());
    auto w = MakeWorld(970, 10, 0xFFFFFFFF, 0x6A04);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
    const float q[3][3] = {{-600, -400, 100}, {0, 800, 100}, {600, -400, 100}};
    for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].uv[0] = q[i][0] / 200; v[i].uv[1] = q[i][1] / 200; v[i].nrm[0] = v[i].nrm[1] = 0; v[i].nrm[2] = -1; }
    WorldMaterial* m = (WorldMaterial*)(w.data() + h.matOffset);
    m->land = 1; m->rock = 1;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 64 * 64 * 4 + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord o = {0x6A04, 64, 64, 1, G2TEX_BGRA8, 64 * 64 * 4};
    strcpy_s(o.name, "ROCK_SLOW");
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &o, sizeof(o));
    for (int i = 0; i < 64 * 64; ++i) { const uint32_t c = square(i % 64, i / 64, 64); memcpy(data + sizeof(o) + 4 * i, &c, 4); }
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(64 * 64 * 4);
    g2r::ConsumeTextures(ring.data());
    float was[400] = {}, first[400] = {}, most = 0, all = 0;
    double clock = 40000;
    for (int f = 0; f < 400; ++f) {
        clock += 1.0 / 60;
        g2r::SetClock(clock);
        FramePacket p = Packet(64, 64, 970); p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
        IdentityLut(p);
        p.highDetail = f >= 100 || f < 75;                // away once, so that the ledges and the picture both come again
        CHECK(g2r::RenderFrame(Next(p)));
        if (f < 60) Sleep(5);                             // the file is being read
        float change = 0;
        for (int i = 0; i < 400; ++i) { uint32_t c = 0; float d = 0; g2r::ReadBack(12 + i % 20 * 2, 12 + i / 20 * 2, &c, &d); const float b = (float)Ch(c, 1); change += fabsf(b - was[i]) / 400; was[i] = b; if (!f) first[i] = b; }
        if (f) most = fmaxf(most, change);
    }
    for (int i = 0; i < 400; ++i) all += fabsf(was[i] - first[i]) / 400;
    uint32_t there; uint64_t bytes; bool busy;
    g2r::HdTexStats(&there, &bytes, &busy);
    g2r::SetClock(-1); g2r::WaitIdle(); g2r::HdTexClose();
    printf("  changes by %.1f in all, at most %.1f in one frame; %u enlarged pictures\n", all, most, there);
    CHECK(there == 1 && most < 5);
}
static void test_fireflies_only_in_dry_nights() {
    CHECK(g2r::FliesOut(SkyAt(12)) == 0 && g2r::FliesOut(SkyAt(0)) == 1 && g2r::FliesOut(SkyAt(0, 1)) == 0);
    SkyState none = SkyAt(0);
    none.on = 0;                                         // under water
    CHECK(g2r::FliesOut(none) == 0);
    if (!TargetsOpen()) return;
    auto w = MakeWorld(930, 10, 0xFF000000, 0);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);
    const float q[3][3] = {{-6000, -100, -100}, {6000, -100, -100}, {0, -100, 6000}};
    for (int i = 0; i < 3; ++i) { memcpy(v[i].pos, q[i], 12); v[i].nrm[1] = 1; v[i].nrm[2] = 0; v[i].color = 0xFF000000; }
    ((WorldMaterial*)(w.data() + h.matOffset))->clutter = 2;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    int lit[2] = {};
    for (int night = 0; night < 2; ++night) {
        FramePacket p = Packet(64, 64, 930); p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
        IdentityLut(p);
        p.sky = SkyAt(night ? 0.0f : 12.0f);
        for (int f = 0; f < 12; ++f) {
            float sum[2] = {};
            for (int on = 0; on < 2; ++on) {
                p.sky.cloudTime = 10 + f * 1.3f;
                p.floor = on * 2.0f;
                CHECK(g2r::RenderFrame(Next(p)));
                for (int i = 0; i < 1024; ++i) { uint32_t c = 0; float d = 0; g2r::ReadBack(i % 64, 16 + i / 64, &c, &d); sum[on] += Ch(c, 0); }   // above the horizon: no plant is as high as the camera
            }
            lit[night] += sum[1] > sum[0] + 2;
        }
    }
    printf("  frames with fireflies: day %d, night %d of 12\n", lit[0], lit[1]);
    CHECK(lit[1] >= 6 && lit[0] == 0);
    float jump[2] = {}, light = 0;                       // their clock starts again after 4096 s: none may jump then
    for (int wrap = 0; wrap < 2; ++wrap) for (int f = 0; f < 6; ++f) {
        float px[2][1024];
        for (int k = 0; k < 2; ++k) {
            float v[2][1024];
            for (int on = 0; on < 2; ++on) {
                FramePacket p = Packet(64, 64, 930); p.farPlane = 5000; p.proj[10] = 5000 / (5000 - kNear); p.proj[14] = -kNear * 5000 / (5000 - kNear);
                IdentityLut(p);
                p.sky = SkyAt(0);
                p.sky.cloudTime = wrap ? 4096.0f * (f + 1) + (k ? 0.01f : -0.01f) : 1500.0f + f * 77 + k * 0.02f;
                p.floor = on * 2.0f;
                CHECK(g2r::RenderFrame(Next(p)));
                for (int i = 0; i < 1024; ++i) { uint32_t c = 0; float d = 0; g2r::ReadBack(i % 64, 16 + i / 64, &c, &d); v[on][i] = (float)Ch(c, 0); }
            }
            for (int i = 0; i < 1024; ++i) { px[k][i] = v[1][i] - v[0][i]; light += fabsf(px[k][i]) / 24; }
        }
        for (int i = 0; i < 1024; ++i) jump[wrap] += fabsf(px[1][i] - px[0][i]) / 6;
    }
    printf("  light %.0f, moves %.1f, when the clock starts again %.1f\n", light, jump[0], jump[1]);
    CHECK(light > 20 && jump[1] < 2 * jump[0] + 0.1f * light);
}

// test_g2render.exe sky <file.bmp>: the sky at 12 times of day, for judging it without the game.
static int SkySheet(const char* file) {
    const int w = 480, h = 270, cols = 3, rows = 4;
    Targets t = MakeTargets(1, w, h);
    if (!g2r::OpenTargets(GetCurrentProcessId(), 1, w, h)) return 1;
    auto world = MakeWorld(1, 10, 0xFFFF0000, 0);
    if (!g2r::LoadWorld(world.data(), world.size())) return 1;
    // hour, rain, looking along z (sunrise is at +z, sunset at -z), up, fog as the game sets it
    const struct { float hour, rain, z, up; uint32_t fog; } shot[] = {
        {0, 0, 1, 0.45f, 0xFF04040A}, {4.5f, 0, 1, 0.25f, 0xFF2A2030}, {5, 0, 1, 0.25f, 0xFF403C51}, {6.5f, 0, 1, 0.35f, 0xFF464C6C},
        {9, 0, 1, 0.35f, 0xFF424C70}, {12, 0, 1, 0.35f, 0xFF424C70}, {15, 0, -1, 0.35f, 0xFF424C70}, {18, 0, -1, 0.35f, 0xFF4C5070},
        {19, 0, -1, 0.25f, 0xFF785858}, {19, 0, 1, 0.25f, 0xFF785858}, {20.5f, 0, -1, 0.35f, 0xFF302430}, {13, 1, 1, 0.35f, 0xFF424C70}};
    std::vector<uint8_t> out((size_t)w * cols * h * rows * 3);
    for (int i = 0; i < cols * rows; ++i) {
        FramePacket p = Packet(w, h, 1);
        const float len = sqrtf(1 + shot[i].up * shot[i].up), c = 1 / len, s = shot[i].up / len, z = shot[i].z;
        const float r[3] = {z, 0, 0}, u[3] = {0, c, -s * z}, f[3] = {0, s, c * z};
        for (int k = 0; k < 3; ++k) { p.view[k * 4] = r[k]; p.view[k * 4 + 1] = u[k]; p.view[k * 4 + 2] = f[k]; }
        p.view[14] = -1000;
        p.proj[0] = 1.0f; p.proj[5] = (float)w / h;
        p.fog = {1, shot[i].fog, 1000, 5000};
        p.sky = SkyAt(shot[i].hour, shot[i].rain, 1);
        g2r::RenderFrame(p);
        const std::vector<uint32_t> px = ReadImage(t, w, h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t* o = &out[((size_t)(rows * h - 1 - (i / cols * h + y)) * w * cols + i % cols * w + x) * 3];
                const uint32_t c = px[(size_t)y * w + x];   // R in the low byte
                o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c;
            }
    }
    BITMAPFILEHEADER fh = {0x4D42, (DWORD)(54 + out.size()), 0, 0, 54};
    BITMAPINFOHEADER ih = {40, w * cols, h * rows, 1, 24};
    FILE* fp = fopen(file, "wb");
    if (!fp) return 1;
    fwrite(&fh, 14, 1, fp); fwrite(&ih, 40, 1, fp); fwrite(out.data(), 1, out.size(), fp);
    fclose(fp);
    return 0;
}

// ---- Phase 1H: effects
struct EffectScene {   // grey sky-less room: a wall (world triangle) at depth 50 cm, everything else empty
    std::vector<uint8_t> slot = std::vector<uint8_t>((size_t)G2EffectSlotBytes());
    uint32_t draws = 0, verts = 0;
    void Quad(float x, float y, float z, float half, uint32_t color, uint32_t src, uint32_t dst, uint32_t texId = 0, float soft = 0, uint32_t flags = 0, float lean = 0) {
        EffectVertex* v = (EffectVertex*)(slot.data() + kG2MaxEffectDraws * sizeof(EffectDraw)) + verts;
        const float at[6][2] = {{-1, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, 1}, {1, -1}};
        for (int i = 0; i < 6; ++i) v[i] = {{x + at[i][0] * half, y + at[i][1] * half, z + at[i][1] * lean}, color, {at[i][0], at[i][1]}, soft};
        ((EffectDraw*)slot.data())[draws++] = {texId, verts, 6, src, dst, flags | (texId ? EFFECT_TEX_COLOR | EFFECT_TEX_ALPHA : 0)};
        verts += 6;
    }
};
static FramePacket EffectPacket(uint32_t seq, uint32_t wall = 0xFF404040) {
    auto w = MakeWorld(seq, 50, wall, 0);
    WorldVertex* v = (WorldVertex*)(w.data() + ((WorldHeader*)w.data())->vtxOffset);
    const float at[3][3] = {{-300, -100, 50}, {0, 400, 50}, {300, -100, 50}};
    for (int i = 0; i < 3; ++i) memcpy(v[i].pos, at[i], 12);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    return Packet(128, 128, seq);
}
static void PutNamed(uint32_t id, uint32_t argb, const char* name) {
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    TexRecord r = {id, 1, 1, 1, G2TEX_BGRA8, 4};
    strcpy_s(r.name, name);
    uint8_t* data = ring.data() + sizeof(TexRingHeader);
    memcpy(data, &r, sizeof(r)); memcpy(data + sizeof(r), &argb, 4);
    ((TexRingHeader*)ring.data())->writePos = G2TexRecordSize(4);
    g2r::ConsumeTextures(ring.data());
}
static uint32_t EffectPixel(FramePacket p, const EffectScene& e, uint32_t x = 64, uint32_t y = 64) {
    p.effectDraws = e.draws; p.effectVerts = e.verts;
    uint32_t c = 0; float d = 0;
    CHECK(g2r::RenderFrame(p, nullptr, nullptr, nullptr, e.slot.data()));
    CHECK(g2r::ReadBack(x, y, &c, &d));
    return c;
}
// Cauldrons: the broth, the last part of its model, is seen through, whatever the game's material says; so it is in a jointed model
static void PutBrothMesh(uint32_t id, uint32_t worldSeq, uint32_t texId, const char* name, float opacity = 1) {
    MeshRecord r;
    auto pay = MeshPayload(texId, WORLD_BLEND, &r, id, worldSeq);   // its front to the camera
    MeshSub s;
    memcpy(&s, pay.data() + pay.size() - sizeof(s), sizeof(s));
    s.alphaMode = WORLD_OPAQUE;
    MeshSub none = s;
    none.indexCount = 0;
    s.opacity = opacity;
    if (opacity > 1) s.alphaMode = WORLD_BLEND;
    pay.resize(pay.size() - sizeof(s));
    for (const MeshSub& x : {none, none, s}) pay.insert(pay.end(), (const uint8_t*)&x, (const uint8_t*)(&x + 1));
    r.subCount = 3; r.bytes = (uint32_t)pay.size();
    strcpy_s(r.name, name);
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(ring.data(), ring.size());
    memcpy(ring.data() + sizeof(TexRingHeader), &r, sizeof(r));
    memcpy(ring.data() + sizeof(TexRingHeader) + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
}
// Furniture with doors: each turns by itself, in a still thing and in a jointed one; light falls in where one is open
static g2r::HdLod TwoDoors(float until) {            // two leaves of 20 cm that meet in the middle, a narrow board beside them
    g2r::HdLod l;
    l.until = until;
    auto quad = [&](float x0, float x1) {
        const uint32_t at = (uint32_t)l.v.size();
        for (int k = 0; k < 4; ++k) { MeshVertex v = {}; v.pos[0] = k == 1 || k == 2 ? x1 : x0; v.pos[1] = k >= 2 ? 20.0f : -20.0f; v.nrm[2] = -1; l.v.push_back(v); }
        for (uint32_t i : {0, 2, 1, 0, 3, 2}) l.i.push_back(at + i);
        l.subs.push_back({1, WORLD_OPAQUE, (uint32_t)l.i.size() - 6, 6, 1.0f, 0.0f});
    };
    quad(20, 26); quad(-20, 0); quad(0, 20);
    l.hinges = {{-20, 0, 1.6f, 1, 1}, {20, 0, -1.6f, 2, 1}};
    return l;
}
static void test_doors_of_furniture() {
    static Targets t = MakeTargets(6100, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6100, 64, 64));
    for (int jointed = 0; jointed < 2; ++jointed) {
        HdScene s(jointed ? "PART_58D01868" : "NW_CITY_CUPBOARD_POOR_02", {TwoDoors(300), TwoDoors(1e9f)});
        if (jointed) s.hung = [](FramePacket& p, const VobInstance& in) {
            static ModelSlotBuf m;
            m.inst()[0] = ModelAt(in.world[14]);
            m.inst()[0].rigid[0][0] = in.meshId; m.inst()[0].rigid[0][1] = 0; m.inst()[0].rigidCount = 1; m.inst()[0].nodeCount = 1;
            m.inst()[0].doors = in.doors;
            NodeAt(m.nodes(), 0, 0, 0);
            p.instanceCount = 0; p.modelCount = 1;
            return g2r::RenderFrame(p, nullptr, m.b.data());
        };
        CHECK(s.Settle(true, 1));
        CHECK(g2r::DoorModels() & (jointed ? 16u : 8u));            // the game's side may let them be opened
        auto at = [&](uint32_t doors, uint32_t out[3]) {     // left leaf, right leaf, the board
            s.in.doors = doors;
            s.Draw(true); s.Draw(true);
            float d;
            static const uint32_t x[3] = {28, 36, 41};
            for (int k = 0; k < 3; ++k) g2r::ReadBack(x[k], 32, &out[k], &d);
        };
        uint32_t shut[3], left[3], right[3], both[3], half[3];
        at(0, shut); at(G2Door(0, 1), left); at(G2Door(1, 1), right); at(G2Door(0, 1) | G2Door(1, 1), both); at(G2Door(0, 0.1f), half);
        printf("  %s: shut %08X %08X %08X, left open %08X %08X %08X, right open %08X %08X %08X\n", jointed ? "jointed" : "still", shut[0], shut[1], shut[2], left[0], left[1], left[2], right[0], right[1], right[2]);
        for (int k = 0; k < 3; ++k) CHECK(Ch(shut[k], 0) > 200);
        CHECK(Ch(left[0], 1) > 200 && Ch(left[0], 2) > 200 && Ch(left[1], 0) > 200 && Ch(left[2], 0) > 200);
        CHECK(Ch(right[1], 1) > 200 && Ch(right[1], 2) > 200 && Ch(right[0], 0) > 200 && Ch(right[2], 0) > 200);
        CHECK(Ch(both[0], 2) > 200 && Ch(both[1], 2) > 200 && Ch(both[2], 0) > 200);
        CHECK(Ch(half[0], 0) > 200);                          // ajar: still there
        uint32_t off = 0; float depth = 0;
        s.in.doors = G2Door(0, 1);
        CHECK(s.Settle(false, 0));                            // the game's own has none
        g2r::ReadBack(28, 32, &off, &depth);
        CHECK(Ch(off, 1) > 200 && Ch(off, 0) < 50);
        // light: what is behind an open door is lit, though the simple shape that the rays meet has no door
        s.rays = 2;
        s.Settle(true, 1);
        auto wall = [&](uint32_t doors) { s.in.doors = doors; uint32_t c = 0; float d; for (int i = 0; i < 24; ++i) s.Draw(true); g2r::ReadBack(28, 32, &c, &d); return Ch(c, 2); };
        const int open = wall(G2Door(0, 1) | G2Door(1, 1));
        printf("  the wall behind the open doors, ray traced: %d\n", open);
        CHECK(open > 200);                                     // 148 in the simple shape's shadow
        s.rays = 0;
    }
    // files that do not fit together
    auto refused = [&](g2r::HdLod a) {
        const std::wstring f = HdFolder() + L"\\x.g2hd";
        Put(f, HdFile("X", 4, 6, {a}, "X"));
        g2r::HdModel m; std::string why;
        return !g2r::HdRead(f.c_str(), &m, &why);
    };
    CHECK(!refused(TwoDoors(1e9f)));
    g2r::HdLod a = TwoDoors(1e9f);
    a.hinges[1].subs = 2; CHECK(refused(a));
    a = TwoDoors(1e9f); a.hinges[0].firstSub = 0xFFFFFFFF; CHECK(refused(a));
    a = TwoDoors(1e9f); a.hinges[0].turn = NAN; CHECK(refused(a));
    a = TwoDoors(1e9f); a.hinges.assign(5, a.hinges[0]); CHECK(refused(a));
}
// Strange liquids: they hide most of what is behind them, and bubbles rise in them
static void test_liquid_bubbles() {
    static Targets t = MakeTargets(6430, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6430, 64, 64));
    PutTexture(0x6434, 0xFF0000FF);
    auto w = MakeWorld(6430, 90, 0xFFFFFFFF, 0x6434);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6430, 0xFF30A040);
    PutBrothMesh(0x9430, 6430, 0x6430, "", 3.8f);
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(12);
    s.inst()[0].rigid[0][0] = 0x9430; s.inst()[0].rigid[0][1] = 0; s.inst()[0].rigidCount = 1; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 0);
    std::vector<uint32_t> was;
    int moved = 0, own = 0, light = 0;
    for (int k = 0; k < 2; ++k) {
        g2r::SetClock(6000 + 0.4 * k);
        FramePacket p = VobPacket(6430, 0);
        p.modelCount = 1;
        CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
        const auto now = ReadImage(t, 64, 64);
        for (size_t i = 0; i < now.size(); ++i) {
            own += Ch(now[i], 1) > Ch(now[i], 2);
            if (k) moved += abs(Ch(now[i], 1) - Ch(was[i], 1)) > 12;
        }
        for (uint32_t c : now) light = (std::max)(light, (int)Ch(c, 1));
        was = now;
    }
    g2r::SetClock(-1);
    printf("  liquid: %d of 8192 pixels its own, %d changed in 0.4 s, brightest %d\n", own, moved, light);
    CHECK(own > 7800 && moved > 60 && moved < 3500 && light > 185);
}
static void test_liquid_has_no_streaks_on_top() {   // its level surface, seen from above at a slant: round bubbles there, not lines
    static Targets t = MakeTargets(6450, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6450, 64, 64));
    PutTexture(0x6454, 0xFF0000FF);
    auto w = MakeWorld(6450, 90, 0xFFFFFFFF, 0x6454);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6450, 0xFF30A040);
    PutBrothMesh(0x9450, 6450, 0x6450, "", 3.3f);
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(12);
    s.inst()[0].rigid[0][0] = 0x9450; s.inst()[0].rigid[0][1] = 0; s.inst()[0].rigidCount = 1; s.inst()[0].nodeCount = 1;
    const float laid[12] = {1, 0, 0, 0,  0, 0, -1, -9,  0, 1, 0, 40};   // facing up, 9 cm below the eye
    memcpy(s.nodes(), laid, 48);
    g2r::SetClock(6000);
    FramePacket p = VobPacket(6450, 0);
    p.modelCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
    const auto now = ReadImage(t, 64, 64);
    g2r::SetClock(-1);
    std::vector<int> g;
    for (size_t i = now.size() * 5 / 8; i < now.size(); ++i) g.push_back(Ch(now[i], 1));
    std::vector<int> sorted = g;
    std::sort(sorted.begin(), sorted.end());
    const int mid = sorted[sorted.size() / 2];
    int bright = 0, longest = 0;
    for (int x = 0; x < 64; ++x) for (int y = 0, run = 0; y < (int)g.size() / 64; ++y) {
        const bool on = g[y * 64 + x] > mid + 45;
        bright += on; run = on ? run + 1 : 0; longest = (std::max)(longest, run);
    }
    CHECK(bright < (int)g.size() / 5);               // single ones, not foam: one looks through between them
    printf("  the liquid's top: %d bright pixels of %zu, the longest line of them %d\n", bright, g.size(), longest);
    CHECK(bright > 20 && longest <= 12);
}
static void test_liquid_is_clear() {   // what stands behind it is seen through it, and bubbles stand out in it
    static Targets t = MakeTargets(6440, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6440, 64, 64));
    PutTexture(0x6444, 0xFF0000FF);
    auto w = MakeWorld(6440, 90, 0xFFFFFFFF, 0x6444);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6440, 0xFF30A040);
    PutBrothMesh(0x9440, 6440, 0x6440, "", 3.3f);
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(12);
    s.inst()[0].rigid[0][0] = 0x9440; s.inst()[0].rigid[0][1] = 0; s.inst()[0].rigidCount = 1; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 0);
    FramePacket p = VobPacket(6440, 0);
    CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
    const auto bare = ReadImage(t, 64, 64);
    g2r::SetClock(6000);
    p.modelCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
    const auto now = ReadImage(t, 64, 64);
    g2r::SetClock(-1);
    std::vector<int> behind, tint;
    for (size_t i = 0; i < now.size(); ++i) if (Ch(bare[i], 2) > 40) { behind.push_back(100 * Ch(now[i], 2) / Ch(bare[i], 2)); tint.push_back(Ch(now[i], 1) - Ch(bare[i], 1)); }
    CHECK(behind.size() > 400);
    if (behind.empty()) return;
    std::sort(behind.begin(), behind.end()); std::sort(tint.begin(), tint.end());
    const int mid = behind[behind.size() / 2], own = tint[tint.size() / 2], rim = tint[tint.size() * 97 / 100];
    printf("  through the liquid (%zu pixels): %d%% of what is behind, its own colour adds %d, a bubble's rim %d\n", behind.size(), mid, own, rim);
    CHECK(mid > 60 && mid < 88 && own > 20 && rim > own + 70);
}
static void test_broth_is_seen_through() {
    static Targets t = MakeTargets(6420, 64, 64);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6420, 64, 64));
    PutTexture(0x6424, 0xFF0000FF);
    auto w = MakeWorld(6420, 90, 0xFFFFFFFF, 0x6424);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6420, 0xFF408040);
    PutBrothMesh(0x9420, 6420, 0x6420, "OC_FIREPLACE_V5");
    PutBrothMesh(0x9421, 6420, 0x6420, "OC_WELL_V1");
    PutBrothMesh(0x9422, 6420, 0x6420, "", 2.5f);
    uint32_t c[3] = {}; float d[3] = {};
    for (int k = 0; k < 2; ++k) {
        const VobInstance in = InstanceAt(0x9420 + k, 80, 0xFFFFFFFF);
        CHECK(g2r::RenderFrame(VobPacket(6420, 1), &in));
        CHECK(g2r::ReadBack(32, 32, &c[k], &d[k]));
    }
    ModelSlotBuf s;
    s.inst()[0] = ModelAt(70);
    s.inst()[0].rigid[0][0] = 0x9422; s.inst()[0].rigid[0][1] = 0; s.inst()[0].rigidCount = 1; s.inst()[0].nodeCount = 1;
    NodeAt(s.nodes(), 0, 0, 10);
    FramePacket p = VobPacket(6420, 0);
    p.modelCount = 1;
    CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
    CHECK(g2r::ReadBack(32, 32, &c[2], &d[2]));
    printf("  broth over blue %08X, another object %08X, in a jointed model %08X\n", c[0], c[1], c[2]);
    CHECK(fabsf(d[1] - DepthAt(80)) < 1e-4f && Ch(c[1], 2) < 100);
    for (int k : {0, 2}) CHECK(fabsf(d[k] - DepthAt(90)) < 1e-4f && Ch(c[k], 2) > 80 && Ch(c[k], 2) < 200 && Ch(c[k], 1) > 25);
    NodeAt(s.nodes(), 1000, 0, 0);               // it goes with its node
    CHECK(g2r::RenderFrame(p, nullptr, s.b.data()));
    CHECK(g2r::ReadBack(32, 32, &c[2], &d[2]));
    CHECK(Ch(c[2], 1) < 10 && Ch(c[2], 2) > 240);
}
static void test_steam_is_a_soft_puff() {
    static Targets t = MakeTargets(6421, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 6421, 128, 128));
    const FramePacket p = EffectPacket(6421);
    EffectScene none, puff;
    puff.Quad(0, 0, 40, 12, 0xFF40C040, 5, 6, 0, 0, EFFECT_PUFF);
    const uint32_t wall = EffectPixel(p, none);
    std::vector<int> g;
    for (uint32_t x = 64; x < 128; x += 2) g.push_back(Ch(EffectPixel(p, puff, x), 1));
    int step = 0;
    for (size_t i = 1; i < g.size(); ++i) step = (std::max)(step, abs(g[i] - g[i - 1]));
    printf("  wall %08X, puff from its middle %d %d %d .. %d, largest step %d\n", wall, g[0], g[4], g[8], g.back(), step);
    CHECK(g[0] > Ch(wall, 1) + 25 && step < 40 && abs(g.back() - Ch(wall, 1)) <= 2);
    CHECK(Ch(EffectPixel(p, puff), 0) < Ch(EffectPixel(p, puff), 1));
}
static void test_smoke_takes_the_light_of_its_place() {
    if (!g2r::RtAvailable()) return;
    static Targets t = MakeTargets(291, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 291, 128, 128));
    auto w = PaneWorld(437, Room(0, 0));
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = Packet(128, 128, 437);
    p.sky = SkyAt(12);
    EffectScene smoke, flame, window;
    smoke.Quad(0, 0, 60, 20, 0xFFC0C0C0, 5, 6);
    flame.Quad(0, 0, 60, 20, 0xFFC0C0C0, 5, 2);
    window.Quad(0, 0, 60, 20, 0xFFC8C8C8, 5, 6, 0, 0, EFFECT_LEVEL);
    const WorldLight lamp = {{0, 50, 20}, 800, {1, 1, 1}, 1};
    p.rays = 0;
    const uint32_t baked = EffectPixel(p, smoke);
    p.rays = 2;
    for (int i = 0; i < 6; ++i) EffectPixel(p, smoke);
    const uint32_t dark = EffectPixel(p, smoke), fire = EffectPixel(p, flame), glass = EffectPixel(p, window);
    memcpy(G2SlotLights(smoke.slot.data()), &lamp, sizeof(lamp));
    p.lightCount = 1;
    const uint32_t lit = EffectPixel(p, smoke);
    printf("  smoke: as sent %08X, dark room %08X, beside a lamp %08X; flame %08X, stained glass %08X\n", baked, dark, lit, fire, glass);
    CHECK(Ch(dark, 0) < Ch(baked, 0) / 2 && Ch(lit, 0) > Ch(dark, 0) * 3 / 2);
    CHECK(Ch(fire, 0) > 150 && Near(Ch(glass, 0), Ch(baked, 0) * 200 / 192, 8));    // light of their own
}
static void test_water_mirrors_what_the_screen_does_not_show() {
    if (!g2r::RtAvailable()) return;
    static Targets t = MakeTargets(292, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 292, 128, 128));
    auto w = MakeSea(438, WATER_LAKE, 0, 0xFFFFFFFF);
    WorldHeader h; memcpy(&h, w.data(), sizeof(h));
    WorldVertex* v = (WorldVertex*)(w.data() + h.vtxOffset);                        // the ground becomes a red ceiling whose underside the picture leaves out
    for (int i = 0; i < 4; ++i) { v[i].pos[1] = 350; v[i].nrm[1] = -1; v[i].nrm[2] = 0; }
    ((WorldMaterial*)(w.data() + h.matOffset))->texId = 0x6013;
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    PutTexture(0x6013, 0xFFFF1010);
    const WorldLight lamp = {{0, 250, 2500}, 3000, {1.5f, 1.5f, 1.5f}, 1};
    uint32_t c[2] = {}; float d;
    for (int i = 0; i < 2; ++i) {
        FramePacket p = SeaPacket(438);
        p.sky = SkyAt(1);
        p.rays = 1 + i;                                                             // low quality: the screen only
        EffectScene e;
        memcpy(G2SlotLights(e.slot.data()), &lamp, sizeof(lamp));
        p.lightCount = 1;
        for (int f = 0; f < 6; ++f) CHECK(g2r::RenderFrame(Next(p), nullptr, nullptr, nullptr, e.slot.data()));
        CHECK(g2r::ReadBack(64, 48, &c[i], &d));
    }
    printf("  water under a red ceiling: screen only %08X, with rays %08X\n", c[0], c[1]);
    CHECK((int)Ch(c[1], 0) - (int)Ch(c[1], 2) > (int)Ch(c[0], 0) - (int)Ch(c[0], 2) + 15);
}
static void test_blob_shadows_make_way_for_real_ones() {
    if (!g2r::RtAvailable()) return;
    static Targets t = MakeTargets(290, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 290, 128, 128));
    FramePacket p = EffectPacket(290);
    EffectScene none, blob, level;
    blob.Quad(0, 0, 20, 5, 0xFF404040, 9, 1);
    level.Quad(0, 0, 20, 5, 0xFF404040, 9, 1, 0, 0, EFFECT_LEVEL);
    const WorldLight lamp = {{0, 0, 0}, 2000, {1, 1, 1}, 1};
    for (EffectScene* e : {&none, &blob, &level}) memcpy(G2SlotLights(e->slot.data()), &lamp, sizeof(lamp));
    p.lightCount = 1;
    p.rays = 2;
    const uint32_t c0 = EffectPixel(p, none), c1 = EffectPixel(p, blob), c2 = EffectPixel(p, level);
    p.rays = 0;
    const uint32_t c3 = EffectPixel(p, none), c4 = EffectPixel(p, blob);
    printf("  rays: none %08X blob %08X level %08X  without: none %08X blob %08X\n", c0, c1, c2, c3, c4);
    CHECK(Ch(c0, 0) > 40);
    CHECK(Near(Ch(c1, 0), Ch(c0, 0), 3));
    CHECK(Ch(c2, 0) < Ch(c0, 0) * 2 / 3);
    CHECK(Ch(c4, 0) < Ch(c3, 0) * 2 / 3);
}
static void test_effects_blend_as_the_engine_asked() {
    static Targets t = MakeTargets(90, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 90, 128, 128));
    const FramePacket p = EffectPacket(90);
    PutTexture(0x3101, 0x80FF8000);
    EffectScene none, alpha, add, mul, tex, hidden;
    alpha.Quad(0, 0, 20, 5, 0x80FF0000, 5, 6);
    add.Quad(0, 0, 20, 5, 0x80804020, 5, 2);
    mul.Quad(0, 0, 20, 5, 0xFF808080, 9, 1);
    tex.Quad(0, 0, 20, 5, 0xFFFFFFFF, 5, 6, 0x3101);
    hidden.Quad(0, 0, 60, 30, 0xFFFF0000, 5, 6);
    const uint32_t c0 = EffectPixel(p, none), c1 = EffectPixel(p, alpha), c2 = EffectPixel(p, add), c3 = EffectPixel(p, mul), c4 = EffectPixel(p, tex), c5 = EffectPixel(p, hidden);
    printf("  none %08X alpha %08X add %08X mul %08X tex %08X hidden %08X\n", c0, c1, c2, c3, c4, c5);
    CHECK(Near(Ch(c1, 0), 160, 3) && Near(Ch(c1, 1), 32, 3));
    CHECK(Near(Ch(c2, 0), 128, 3) && Near(Ch(c2, 1), 96, 3) && Near(Ch(c2, 2), 80, 3));
    CHECK(Near(Ch(c3, 0), 32, 3));
    CHECK(Near(Ch(c4, 0), 160, 3) && Near(Ch(c4, 1), 96, 3) && Near(Ch(c4, 2), 32, 3));
    CHECK(c5 == c0 && Ch(c1, 3) == 255);
    uint32_t c = 0; float d0 = 0, d1 = 0;
    EffectPixel(p, none); CHECK(g2r::ReadBack(64, 64, &c, &d0));
    EffectPixel(p, alpha); CHECK(g2r::ReadBack(64, 64, &c, &d1));
    CHECK(d0 == d1);   // the wall's depth stays
}
// The game's cobwebs are flat pictures. The pack's threads take their place, in two layers with room between them; a web like a wheel is flat
static void test_cobwebs_are_drawn_from_the_packs_threads() {
    const std::wstring dir = HdFolder();
    Put(dir + L"\\textures\\HD_WEB.g2t", HdTexFile("HD_WEB", 0x80FF0000));
    Put(dir + L"\\textures\\HD_WEB_WHEEL.g2t", HdTexFile("HD_WEB_WHEEL", 0x80FF0000));
    g2r::HdTexOpen(dir.c_str());
    static Targets t = MakeTargets(93, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 93, 128, 128));
    FramePacket p = EffectPacket(93, 0xFF000000);
    PutNamed(0x3111, 0x8000FF00, "OWDISPIDERWEB");
    PutNamed(0x3115, 0x8000FF00, "MODISPIDERSILK01");
    PutNamed(0x3119, 0x8000FF00, "SMOKE");
    EffectScene web, wheel, smoke, slanted, bare;
    bare.Quad(0, 0, 20, 30, 0xFFFFFFFF, 5, 2, 0x3111); ((EffectDraw*)bare.slot.data())->flags = EFFECT_TEX_COLOR;   // how the game draws most of them: the colour alone, on black
    web.Quad(0, 0, 20, 30, 0xFFFFFFFF, 5, 2, 0x3111); wheel.Quad(0, 0, 20, 30, 0xFFFFFFFF, 5, 2, 0x3115); smoke.Quad(0, 0, 20, 30, 0xFFFFFFFF, 5, 2, 0x3119);
    slanted.Quad(0, 0, 20, 30, 0xFFFFFFFF, 5, 6, 0x3111, 0, 0, 0.3f);
    p.highDetail = 0;
    const uint32_t off = EffectPixel(p, web, 104, 24);
    p.highDetail = 1;
    uint32_t c = 0;
    for (int i = 0; i < 300; ++i, Sleep(5)) { c = EffectPixel(p, web, 104, 24); const uint32_t o = EffectPixel(p, wheel, 104, 24); if (Ch(c, 1) == 0 && Ch(o, 1) == 0) break; }
    const uint32_t w = EffectPixel(p, wheel, 104, 24), s = EffectPixel(p, smoke, 104, 24), l = EffectPixel(p, slanted, 104, 24), b = EffectPixel(p, bare, 104, 24);
    printf("  off %08X web %08X wheel %08X smoke %08X slanted %08X colour only %08X\n", off, c, w, s, l, b);
    CHECK(Ch(off, 1) > 100 && Ch(off, 0) == 0);
    CHECK(Near(Ch(c, 0), 191, 4) && Ch(c, 1) == 0);            // two layers of a half
    CHECK(Near(Ch(w, 0), 128, 4) && Ch(w, 1) == 0);            // one
    CHECK(Ch(s, 1) > 100 && Ch(s, 0) == 0);                    // what is no web stays
    CHECK(Near(Ch(l, 0), 191, 4));
    CHECK(Near(Ch(b, 0), 191, 4) && Ch(b, 1) == 0);
    g2r::WaitIdle(); g2r::HdTexClose();
}
// The levels reach 118000 cm: the depth between the two sheets is worked out from places a few hundredths of a cm apart
static void test_cobwebs_are_as_fine_far_from_the_middle_of_the_level() {
    std::vector<uint8_t> file;
    TexRecord r = {};
    r.w = r.h = 256; r.levels = 1; r.fmt = G2TEX_BGRA8; r.bytes = 256 * 256 * 4; strcpy_s(r.name, "HD_WEB");
    Add(file, r);
    for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) Add(file, x / 2 & 1 ? 0xFFFF0000 : 0x00FF0000);
    const std::wstring dir = HdFolder();
    Put(dir + L"\\textures\\HD_WEB.g2t", Packed(g2r::kHdTexMagic, file));
    g2r::HdTexOpen(dir.c_str());
    static Targets t = MakeTargets(98, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 98, 128, 128));
    int row[2][96] = {};
    for (int k = 0; k < 2; ++k) {
        const float off0 = k ? 98304.0f : 0;
        auto w = MakeWorld(98 + k, 90, 0xFF000000, 0);
        WorldVertex* v = (WorldVertex*)(w.data() + ((WorldHeader*)w.data())->vtxOffset);
        for (int i = 0; i < 3; ++i) v[i].pos[0] += off0;
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        FramePacket p = Packet(128, 128, 98 + k);
        p.frameSeq = 98; p.view[12] = -off0; p.highDetail = 1;
        PutNamed(0x3121, 0x8000FF00, "OWDISPIDERWEB");
        EffectScene e;
        e.Quad(off0 - 40, -40, 24, 80, 0xFFFFFFFF, 5, 2, 0x3121, 0, 0, 0.4f);
        for (int i = 0; i < 300; ++i, Sleep(5)) if (Ch(EffectPixel(p, e, 80, 50), 1) == 0) break;
        for (int i = 0; i < 40; ++i) EffectPixel(p, e);
        for (int i = 0; i < 96; ++i) { uint32_t c = 0; float d; CHECK(g2r::ReadBack(16 + i, 52, &c, &d)); row[k][i] = Ch(c, 0); }
    }
    int most = 0, off = 0;
    for (int i = 0; i < 96; ++i) { most = (std::max)(most, row[0][i]); off += abs(row[0][i] - row[1][i]); }
    printf("  brightest %d, %.1f off on average far away\n", most, off / 96.0);
    CHECK(most > 60 && off < 96 / 2);
    g2r::WaitIdle(); g2r::HdTexClose();
}
static void test_effect_texture_arriving_with_a_new_level_is_kept() {
    PutTexture(0x3105, 0xFFFFFFFF);        // odd: known by its surface, sent while the level was still loading
    EffectPacket(94);
    CHECK(g2r::HasTexture(0x3105));
    PutTexture(0x3107, 0xFFFFFFFF);
    EffectPacket(95);
    CHECK(!g2r::HasTexture(0x3105) && g2r::HasTexture(0x3107));   // not sent again since: the old level's
}
static void test_particle_fades_into_the_wall_behind_it() {
    const FramePacket p = EffectPacket(91, 0xFF000000);
    int g[4];
    const float z[4] = {30, 45, 49.5f, 49.5f}, soft[4] = {10, 10, 10, 0};
    for (int i = 0; i < 4; ++i) { EffectScene e; e.Quad(0, 0, z[i], 10, 0xFFC0C0C0, 5, 6, 0, soft[i]); g[i] = Ch(EffectPixel(p, e), 1); }
    printf("  20 cm away %d, 5 cm %d, 0.5 cm %d, a mark %d\n", g[0], g[1], g[2], g[3]);
    CHECK(g[0] > 185 && Near(g[1], g[0] / 2, 8) && g[2] < 20 && g[3] > 185);
}
static void test_haze_fades_into_the_waters_surface() {   // the light shafts under water ended in steps where they met it
    Targets t = MakeTargets(97, 128, 128);
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 97, 128, 128));
    auto w = MakeSea(97, WATER_LAKE, 0, 0xFF000000);
    CHECK(g2r::LoadWorld(w.data(), w.size()));
    FramePacket p = SeaPacket(97);
    const float up = (1 - 2 * 46.5f / 128) / p.proj[5], z = 300 / (0.5f - 0.8660254f * up);   // where the pixel's ray meets the water
    const float at[3] = {0, 300 + z * (0.8660254f * up - 0.5f), z * (0.5f * up + 0.8660254f)};
    int g[3];
    const float before[2] = {2, 400}; 
    { EffectScene none; g[2] = Ch(EffectPixel(p, none, 64, 46), 0); }
    for (int i = 0; i < 2; ++i) { EffectScene e; e.Quad(at[0], at[1], at[2] - before[i], 200, 0xFFFF4040, 5, 6, 0, 100); g[i] = Ch(EffectPixel(p, e, 64, 46), 0); }
    printf("  water %d, haze 2 cm before it %d, 4 m before it %d\n", g[2], g[0], g[1]);
    CHECK(g[1] > g[2] + 60 && g[0] < g[2] + 15);
}
static void test_level_polygon_wins_the_tie_with_the_wall_it_lies_on() {   // waterfalls: a see-through layer on a solid one
    const FramePacket p = EffectPacket(96);
    EffectScene none, tie, behind;
    tie.Quad(0, 0, 50.05f, 5, 0xFFFF0000, 5, 6, 0, 0, EFFECT_LEVEL);      // rounding put it a hair behind
    behind.Quad(0, 0, 52, 5, 0xFFFF0000, 5, 6, 0, 0, EFFECT_LEVEL);
    CHECK(Ch(EffectPixel(p, tie), 0) > 250);
    CHECK(EffectPixel(p, behind) == EffectPixel(p, none));
}
static void test_effect_fog_follows_the_world() {
    FramePacket p = EffectPacket(92, 0xFF000000);
    p.fog = {1, 0xFF0000FF, 0, 40};
    EffectScene fog, clear;
    fog.Quad(0, 0, 20, 5, 0xFFFFFFFF, 5, 6, 0, 0, EFFECT_FOG);
    clear.Quad(0, 0, 20, 5, 0xFFFFFFFF, 5, 6);
    const uint32_t a = EffectPixel(p, fog), b = EffectPixel(p, clear);
    printf("  fogged %08X clear %08X\n", a, b);
    CHECK(Near(Ch(a, 0), 128, 4) && Ch(a, 2) > 250 && Ch(b, 0) > 250);
}
// Another quality in the settings screen: the picture stays, and flames still glow in it
static void test_quality_changed_while_playing() {
    static std::vector<Targets> keep;
    for (uint32_t mode : {1u, 2u}) {
        if (!(g2r::UpscaleAvailable() & mode)) continue;
        keep.push_back(MakeTargets(350 + mode, 128, 128));
        CHECK(g2r::OpenTargets(GetCurrentProcessId(), 350 + mode, 128, 128));
        FramePacket p = EffectPacket(350 + mode, 0xFF8080FF);
        EffectScene flame;
        flame.Quad(0, 0, 20, 2.5f, 0xFFFFA040, 5, 2);
        for (uint32_t quality : {0u, 1u, 3u}) {
            p.upscale = G2Upscale(mode, quality, 0);
            uint32_t dark = 0, lit = 0;
            p.glow = 0; for (int i = 0; i < 12; ++i) dark = EffectPixel(Next(p), flame, 84, 64);
            p.glow = 1; for (int i = 0; i < 12; ++i) lit = EffectPixel(Next(p), flame, 84, 64);
            printf("  %s quality %u: the wall %08X, beside a glowing flame %08X\n", mode == 1 ? "DLSS" : "FSR", quality, dark, lit);
            CHECK(Near(Ch(dark, 0), 128, 12) && Near(Ch(dark, 1), 128, 12) && Ch(dark, 2) > 235);
            CHECK(Ch(lit, 0) > Ch(dark, 0) + 5);
        }
    }
    keep.push_back(MakeTargets(353, 128, 128));
    CHECK(g2r::OpenTargets(GetCurrentProcessId(), 353, 128, 128));
}
static void test_bright_effects_glow() {
    FramePacket p = EffectPacket(93, 0xFF202020);
    EffectScene none, flame, smoke;
    flame.Quad(0, 0, 20, 2.5f, 0xFFFFA040, 5, 2);
    smoke.Quad(0, 0, 20, 2.5f, 0xFFFFA040, 5, 6);
    const uint32_t base = EffectPixel(p, none, 80, 64), off = EffectPixel(p, flame, 80, 64);
    p.glow = 1;
    const uint32_t still = EffectPixel(p, none, 80, 64), lit = EffectPixel(p, flame, 80, 64), grey = EffectPixel(p, smoke, 80, 64);
    printf("  beside it: nothing %08X, flame without glow %08X, with %08X, smoke %08X\n", base, off, lit, grey);   // the quad ends at pixel 72
    CHECK(off == base && still == base && grey == base);
    CHECK(Ch(lit, 0) > Ch(base, 0) + 8 && Ch(lit, 0) > Ch(lit, 2) + 4);
    EffectScene covered = flame;
    covered.Quad(0, 0, 10, 5, 0xFF101010, 5, 6);   // smoke in front of the flame takes its glow
    CHECK(Ch(EffectPixel(p, covered, 80, 64), 0) <= Ch(base, 0) + 2);
    float m[2], here = 0, beside = 0;                // Phase 2: an upscaler must not trust the older frames there
    EffectPixel(p, flame);
    CHECK(g2r::ReadBackMotion(64, 64, m, &here) && g2r::ReadBackMotion(90, 64, m, &beside));
    printf("  reactive: flame %.2f, beside %.2f\n", here, beside);
    CHECK(here > 0.5f && beside == 0);
}
// The trail of an orc's axe fills a third of the screen with a faint light. The glow around flames, twice what they add, made it white.
static void test_faint_trail_stays_faint() {
    FramePacket p = EffectPacket(94, 0xFF202020);
    EffectScene none, trail, bolt;
    trail.Quad(0, 0, 20, 12, 0x40FFFFFF, 5, 2, 0, 0, EFFECT_STRIP);
    bolt.Quad(0, 0, 20, 2.5f, 0xFFFFFFFF, 5, 2, 0, 0, EFFECT_STRIP);
    const uint32_t base = EffectPixel(p, none), plain = EffectPixel(p, trail);
    p.glow = 1;
    const uint32_t lit = EffectPixel(p, trail), beside = EffectPixel(p, bolt, 80, 64);
    printf("  nothing %08X, a trail %08X, glowing %08X; beside lightning %08X\n", base, plain, lit, beside);
    CHECK(Ch(plain, 0) > Ch(base, 0) + 40 && Ch(lit, 0) >= Ch(plain, 0) && Ch(lit, 0) < Ch(plain, 0) + 30);
    CHECK(Ch(beside, 0) > Ch(base, 0) + 8);
}
// ---- Phase 4D: rounded shapes
struct RoundM { std::vector<MeshVertex> v; std::vector<uint32_t> i; };
// every triangle has its own three points, with the normal given or its own
static void RoundTri(RoundM& m, const float a[3], const float b[3], const float c[3]) {
    const float u[3] = {b[0]-a[0], b[1]-a[1], b[2]-a[2]}, w[3] = {c[0]-a[0], c[1]-a[1], c[2]-a[2]};
    float n[3] = {u[1]*w[2]-u[2]*w[1], u[2]*w[0]-u[0]*w[2], u[0]*w[1]-u[1]*w[0]};
    const float l = sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    for (const float* p : {a, b, c}) { MeshVertex x = {}; x.uv[0] = x.uv[1] = 0.5f; memcpy(x.pos, p, 12); for (int k = 0; k < 3; ++k) x.nrm[k] = n[k] / l; m.i.push_back((uint32_t)m.v.size()); m.v.push_back(x); }
}
static RoundM Barrel(int sides, float r, float h, bool smooth) {   // closed at both ends
    RoundM m;
    for (int k = 0; k < sides; ++k) {
        const float a = 6.2831853f * k / sides, b = 6.2831853f * (k + 1) / sides;
        const float p[4][3] = {{r*cosf(a),0,r*sinf(a)},{r*cosf(b),0,r*sinf(b)},{r*cosf(b),h,r*sinf(b)},{r*cosf(a),h,r*sinf(a)}}, o[3] = {0,0,0}, t[3] = {0,h,0};
        RoundTri(m, p[0], p[2], p[1]); RoundTri(m, p[0], p[3], p[2]);
        if (smooth) for (size_t q = m.v.size() - 6; q < m.v.size(); ++q) { MeshVertex& x = m.v[q]; x.nrm[0] = x.pos[0] / r; x.nrm[1] = 0; x.nrm[2] = x.pos[2] / r; }
        RoundTri(m, o, p[0], p[1]); RoundTri(m, t, p[2], p[3]);
    }
    return m;
}
static RoundM Box(float s) {
    RoundM m;
    for (int ax = 0; ax < 3; ++ax) for (int sg = 0; sg < 2; ++sg) {
        float p[4][3];
        for (int k = 0; k < 4; ++k) { const int u = (k == 1 || k == 2), w = k > 1; p[k][ax] = sg ? s : 0; p[k][(ax+1)%3] = u ? s : 0; p[k][(ax+2)%3] = w ? s : 0; }
        if (sg) { RoundTri(m, p[0], p[1], p[2]); RoundTri(m, p[0], p[2], p[3]); } else { RoundTri(m, p[0], p[2], p[1]); RoundTri(m, p[0], p[3], p[2]); }
    }
    return m;
}
static void test_round_shape_of_a_barrel() {
    CHECK(g2r::RoundShape(Box(50).v.data(), 36, Box(50).i.data(), 36, {}).empty());
    const RoundM f = Barrel(8, 30, 80, false);   // a faceted column stays one
    CHECK(g2r::RoundShape(f.v.data(), (uint32_t)f.v.size(), f.i.data(), (uint32_t)f.i.size(), {}).empty());
    const RoundM b = Barrel(8, 30, 80, true);
    const auto s = g2r::RoundShape(b.v.data(), (uint32_t)b.v.size(), b.i.data(), (uint32_t)b.i.size(), {});
    CHECK(s.size() == b.i.size() / 3);
    float most = 0, worst = 0, gap = 0;
    for (size_t t = 0; t < s.size(); ++t) for (int e = 0; e < 3; ++e) {
        const float* p = b.v[b.i[t*3+e]].pos; const float* q = b.v[b.i[t*3+(e+1)%3]].pos;
        float mid[3];
        for (int k = 0; k < 3; ++k) mid[k] = (p[k]+q[k])/2 + 0.375f*(s[t].c[e*2][k]+s[t].c[e*2+1][k]);
        const float rim = sqrtf(mid[0]*mid[0]+mid[2]*mid[2]);
        if (p[1] == q[1] && fabsf(p[0]*p[0]+p[2]*p[2]-900) < 1 && fabsf(q[0]*q[0]+q[2]*q[2]-900) < 1) { most = fmaxf(most, rim); worst = fmaxf(worst, fabsf(rim-30)); CHECK(fabsf(mid[1]-p[1]) < 0.01f); }
        for (size_t t2 = 0; t2 < s.size(); ++t2) for (int e2 = 0; e2 < 3; ++e2) {
            const float* p2 = b.v[b.i[t2*3+e2]].pos; const float* q2 = b.v[b.i[t2*3+(e2+1)%3]].pos;
            if (!memcmp(p, q2, 12) && !memcmp(q, p2, 12)) for (int k = 0; k < 3; ++k) gap = fmaxf(gap, fmaxf(fabsf(s[t].c[e*2][k]-s[t2].c[e2*2+1][k]), fabsf(s[t].c[e*2+1][k]-s[t2].c[e2*2][k])));
        }
    }
    printf("barrel: rim middle %.2f (straight 27.72, round 30), off %.2f, gap %.4f\n", most, worst, gap);
    CHECK(worst < 0.4f); CHECK(gap < 1e-3f);
    const std::vector<bool> flat(b.i.size() / 3, true);
    CHECK(g2r::RoundShape(b.v.data(), (uint32_t)b.v.size(), b.i.data(), (uint32_t)b.i.size(), flat).empty());
}
static void test_a_string_does_not_swell() {   // four sides, 1 cm thick, 60 long, pointed ends, shaded round
    RoundM m;
    const float ring[4][2] = {{0.5f, 0}, {0, 0.5f}, {-0.5f, 0}, {0, -0.5f}};
    for (int k = 0; k < 4; ++k) {
        const float *a = ring[k], *b = ring[(k + 1) % 4];
        const float p[6][3] = {{a[0], 0, a[1]}, {b[0], 0, b[1]}, {b[0], 60, b[1]}, {a[0], 60, a[1]}, {0, -0.3f, 0}, {0, 60.3f, 0}};
        RoundTri(m, p[0], p[2], p[1]); RoundTri(m, p[0], p[3], p[2]); RoundTri(m, p[4], p[0], p[1]); RoundTri(m, p[5], p[2], p[3]);
    }
    for (MeshVertex& v : m.v) { const float y = v.pos[1] < 30 ? -0.7f : 0.7f, x = v.pos[0], z = v.pos[2], l = sqrtf(x * x + y * y + z * z); v.nrm[0] = x / l; v.nrm[1] = y / l; v.nrm[2] = z / l; }
    float most = 0;
    for (const auto& t : g2r::RoundShape(m.v.data(), (uint32_t)m.v.size(), m.i.data(), (uint32_t)m.i.size(), {}))
        for (const float* c : t.c) most = (std::max)(most, sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]));
    printf("  moves by %.2f cm at most\n", most);
    CHECK(most > 0 && most < 0.25f);
    // the same as a bow has it (its points move), and on a bone: the long edges stay straight
    std::vector<SkinVertex> sv(m.v.size());
    for (size_t k = 0; k < sv.size(); ++k) { sv[k] = {}; memcpy(sv[k].local[0], m.v[k].pos, 12); memcpy(sv[k].localNrm[0], m.v[k].nrm, 12); sv[k].weight[0] = 1; }
    const uint32_t nv = (uint32_t)m.v.size(), ni = (uint32_t)m.i.size();
    for (const std::vector<uint32_t>& soft : {g2r::SoftEdges(m.v.data(), nv, m.i.data(), ni, {}), g2r::SoftEdges(sv.data(), nv, m.i.data(), ni, {})}) {
        int bent = 0;
        for (size_t t = 0; t < soft.size(); ++t)
            for (int e = 0; e < 3; ++e)
                if (soft[t] >> e & 1 && fabsf(m.v[m.i[t * 3 + e]].pos[1] - m.v[m.i[t * 3 + (e + 1) % 3]].pos[1]) > 30) ++bent;
        printf("  %d long edges bent\n", bent);
        CHECK(bent == 0);
    }
    const RoundM b = Barrel(8, 30, 80, true);   // a barrel's staves are not thin
    CHECK(!g2r::SoftEdges(b.v.data(), (uint32_t)b.v.size(), b.i.data(), (uint32_t)b.i.size(), {}).empty());
}
// A body's hard rims (a hem, a boot's top) are bent along themselves, by the bones their points hang on
static std::vector<SkinVertex> OnBones(const RoundM& m, bool two) {   // two: the upper points on a second one, which lies 7 further along x
    std::vector<SkinVertex> v(m.v.size());
    for (size_t k = 0; k < v.size(); ++k) {
        v[k] = {}; const int b = two && m.v[k].pos[1] > 20;
        memcpy(v[k].local[0], m.v[k].pos, 12); memcpy(v[k].localNrm[0], m.v[k].nrm, 12);
        if (b) v[k].local[0][0] -= 7;
        v[k].node[0] = (uint8_t)(b ? 5 : 2); v[k].weight[0] = 1;
    }
    return v;
}
static void test_rims_of_a_body_are_bent() {
    for (bool two : {false, true}) {
        const RoundM b = Barrel(8, 30, 80, true);
        const std::vector<SkinVertex> v = OnBones(b, two);
        const std::vector<g2r::SkinTri> s = g2r::RoundSkin(v.data(), (uint32_t)v.size(), b.i.data(), (uint32_t)b.i.size(), {});
        CHECK(s.size() == b.i.size() / 3);
        int rims = 0, apart = 0, wrong = 0; float worst = 0;
        for (size_t t = 0; t < s.size(); ++t) for (int e = 0; e < 3; ++e) {
            const float *p = b.v[b.i[t*3+e]].pos, *q = b.v[b.i[t*3+(e+1)%3]].pos;
            const int16_t *c = s[t].c[e*2], *d = s[t].c[e*2+1];
            const bool rim = p[1] == q[1] && fabsf(p[0]*p[0]+p[2]*p[2]-900) < 1 && fabsf(q[0]*q[0]+q[2]*q[2]-900) < 1;
            if (!rim) { if (c[0] || c[1] || c[2] || d[0] || d[1] || d[2]) ++wrong; continue; }
            ++rims;
            const float x = (p[0]+q[0])/2 + 0.375f*(c[0]+d[0])/256, z = (p[2]+q[2])/2 + 0.375f*(c[2]+d[2])/256;
            worst = fmaxf(worst, fabsf(sqrtf(x*x+z*z) - 30));
            const int bone = two && p[1] > 20 ? 5 : 2;
            if (c[3] != bone || d[3] != bone || s[t].soft >> e & 1) ++wrong;
            for (size_t t2 = 0; t2 < s.size(); ++t2) for (int e2 = 0; e2 < 3; ++e2)
                if (!memcmp(p, b.v[b.i[t2*3+(e2+1)%3]].pos, 12) && !memcmp(q, b.v[b.i[t2*3+e2]].pos, 12) && (memcmp(c, s[t2].c[e2*2+1], 8) || memcmp(d, s[t2].c[e2*2], 8))) ++apart;
        }
        printf("  %d rim edges, off the circle by %.2f, %d apart, %d wrong\n", rims, worst, apart, wrong);
        CHECK(rims == 32); CHECK(worst < 0.4f); CHECK(apart == 0); CHECK(wrong == 0);
    }
    const RoundM b = Box(50);                       // corners stay corners
    const std::vector<SkinVertex> v = OnBones(b, false);
    for (const g2r::SkinTri& t : g2r::RoundSkin(v.data(), (uint32_t)v.size(), b.i.data(), (uint32_t)b.i.size(), {}))
        for (const int16_t* c : t.c) CHECK(!c[0] && !c[1] && !c[2]);
    std::vector<uint32_t> bad = b.i; bad[4] = 9999;
    CHECK(g2r::RoundSkin(v.data(), (uint32_t)v.size(), bad.data(), (uint32_t)bad.size(), {}).empty());
}
static void PutRound(uint32_t id, uint32_t seq, const RoundM& m, int kind, uint32_t secondTex = 0, uint32_t secondAt = 0) {
    const uint32_t n = (uint32_t)m.v.size(), ni = (uint32_t)m.i.size();
    std::vector<uint8_t> pay;
    for (const MeshVertex& v : m.v) {
        if (kind != 1) { Add(pay, v); continue; }
        SkinVertex s = {};
        memcpy(s.local[0], v.pos, 12); memcpy(s.localNrm[0], v.nrm, 12);
        s.weight[0] = 1; s.uv[0] = v.uv[0]; s.uv[1] = v.uv[1];
        Add(pay, s);
    }
    for (uint32_t i : m.i) Add(pay, i);
    const MeshSub sub = {0, WORLD_OPAQUE, 0, secondTex ? secondAt : ni, 1.0f}, sub2 = {secondTex, WORLD_OPAQUE, secondAt, ni - secondAt, 1.0f};
    Add(pay, sub);
    if (secondTex) Add(pay, sub2);
    MeshRecord r = {id, seq, n, ni, secondTex ? 2u : 1u, (uint32_t)pay.size(), (uint32_t)(kind == 1 ? MESH_SKINNED : kind == 3 ? MESH_MORPH_BASE : MESH_STATIC), 0};
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + pay.size() + 4096);
    G2TexRingInit(ring.data(), ring.size());
    memcpy(ring.data() + sizeof(TexRingHeader), &r, sizeof(r));
    memcpy(ring.data() + sizeof(TexRingHeader) + sizeof(r), pay.data(), pay.size());
    ((TexRingHeader*)ring.data())->writePos = G2MeshRecordSize(r.bytes);
    g2r::ConsumeMeshes(ring.data());
}
struct RoundScene {                      // something standing before a far wall; how many pixels of the middle row, and of all, it covers
    double clock = 12000;
    int all = 0, holes = 0;
    int kind;                            // 0 object, 1 skin, 2 a part on a bone, 3 head
    float tilt = 0;                      // towards the camera, radians
    RoundScene(const RoundM& m, int k) : kind(k) {
        static const Targets own = MakeTargets(650, 64, 64);
        CHECK(g2r::OpenTargets(GetCurrentProcessId(), 650, 64, 64));
        auto w = MakeWorld(6500, 99, 0xFF0000FF, 0);
        CHECK(g2r::LoadWorld(w.data(), w.size()));
        PutRound(0x8501, 6500, m, kind);
    }
    ~RoundScene() { g2r::SetClock(-1); g2r::WaitIdle(); }
    void Draw(bool on, double step) {
        g2r::SetClock(clock += step);
        FramePacket p = VobPacket(6500, kind ? 0 : 1);
        p.highDetail = on;
        VobInstance in = InstanceAt(0x8501, 62, 0xFFFFFFFF);
        in.world[13] = -40;
        ModelSlotBuf s;
        s.inst()[0] = ModelAt(62);
        s.inst()[0].world[13] = -40;
        s.inst()[0].nodeCount = 1;
        if (kind == 1) { s.inst()[0].skin[0] = 0x8501; s.inst()[0].skinCount = 1; }
        if (kind == 2) { s.inst()[0].rigid[0][0] = 0x8501; s.inst()[0].rigidCount = 1; }
        if (kind == 3) s.inst()[0].morph = 0x8501;
        NodeAt(s.nodes(), 0, 0, 0);
        if (kind) p.modelCount = 1;
        if (tilt) for (float* w : {in.world, s.inst()[0].world}) { w[5] = w[10] = cosf(tilt); w[6] = -sinf(tilt); w[9] = sinf(tilt); w[13] = -10; }
        CHECK(g2r::RenderFrame(p, &in, kind ? s.b.data() : nullptr));
    }
    int Width(bool on, double step = 1.0 / 60, bool more = false) {   // reading a pixel back takes a while
        Draw(on, step);
        int row = 0, inside = 0; all = holes = 0;   // inside: its other side, seen through a crack
        for (int y = more ? 16 : 32; y <= (more ? 48 : 32); y += 4) {
            int first = -1, last = -1, n = 0;
            for (int x = 0; x < 64; ++x) { uint32_t c; float d = 1; g2r::ReadBack(x, y, &c, &d); if (ViewZ(d) < 97) { if (first < 0) first = x; last = x; ++n; inside += ViewZ(d) > 70; } }
            all += n; if (n) holes += last - first + 1 - n;
            if (y == 32) row = n;
        }
        holes += inside;
        return row;
    }
    int Late(bool on) { for (int i = 0; i < 40; ++i) { Draw(on, 0.05); Sleep(3); } return Width(on, 0.05, true); }
};
// The game draws cloth twice, once for each side: both must bend, and alike.
static void test_round_cloth_of_two_sides() {
    std::vector<MeshVertex> v; std::vector<uint32_t> ix;
    for (int side = 0; side < 2; ++side)
        for (int k = 0; k <= 6; ++k)
            for (int y = 0; y < 2; ++y) {
                const float a = k * 0.4f, s = side ? -1.0f : 1.0f;
                MeshVertex m = {};
                m.pos[0] = 50 * cosf(a); m.pos[1] = y * 60.0f; m.pos[2] = 50 * sinf(a);
                m.nrm[0] = s * cosf(a); m.nrm[2] = s * sinf(a);
                v.push_back(m);
            }
    for (uint32_t side = 0; side < 2; ++side)
        for (uint32_t k = 0; k < 6; ++k) {
            const uint32_t q = side * 14 + k * 2;
            const uint32_t t[6] = {q, q + 1, q + 3, q, q + 3, q + 2};
            for (int j = 0; j < 6; ++j) ix.push_back(t[side ? 5 - j : j]);
        }
    const std::vector<uint32_t> soft = g2r::SoftEdges(v.data(), (uint32_t)v.size(), ix.data(), (uint32_t)ix.size(), {});
    CHECK(soft.size() == 24);
    if (soft.size() != 24) return;
    int bent[2] = {0, 0};
    for (int t = 0; t < 24; ++t) for (int e = 0; e < 3; ++e) bent[t / 12] += soft[t] >> e & 1;
    printf("  bent sides of triangles: %d and %d\n", bent[0], bent[1]);
    CHECK(bent[0] == 22 && bent[1] == 22);              // 6 diagonals and 5 joints, from both their triangles
    // something that is not doubled, on the same edge: that edge stays, or a gap would open beside it
    std::vector<uint32_t> three(ix.begin(), ix.begin() + 36);
    MeshVertex fin = v[6]; fin.pos[0] *= 2; fin.pos[2] *= 2;
    v.push_back(fin);
    three.push_back(6); three.push_back(7); three.push_back((uint32_t)v.size() - 1);
    const std::vector<uint32_t> f = g2r::SoftEdges(v.data(), (uint32_t)v.size(), three.data(), (uint32_t)three.size(), {});
    int one = 0;
    for (uint32_t x : f) for (int e = 0; e < 3; ++e) one += x >> e & 1;
    CHECK(one == 20);
    std::vector<uint32_t> both = ix;                    // and on the cloth of two sides
    both.insert(both.end(), three.end() - 3, three.end());
    one = 0;
    for (uint32_t x : g2r::SoftEdges(v.data(), (uint32_t)v.size(), both.data(), (uint32_t)both.size(), {})) for (int e = 0; e < 3; ++e) one += x >> e & 1;
    CHECK(one == 40);
}
// A standard seen from its hollow side: what is drawn round lies up to 7 cm behind the flat one that the rays meet.
static void test_round_cloth_is_lit_on_its_hollow_side() {
    if (!g2r::RtAvailable()) return;
    for (int sides = 1; sides <= 2; ++sides) {
        RoundM m;
        for (int side = 0; side < sides; ++side) {
            const uint32_t first = (uint32_t)m.v.size();
            for (int k = 0; k < 4; ++k) for (int y = 0; y < 2; ++y) {
                const float a = -1.2f + k * 0.8f, s = side ? -1.0f : 1.0f;      // the first side's normals point away from the camera
                MeshVertex v = {};
                v.pos[0] = 90 * sinf(a); v.pos[1] = y * 80.0f; v.pos[2] = 90 * cosf(a) - 90;
                v.nrm[0] = s * sinf(a); v.nrm[2] = s * cosf(a);
                m.v.push_back(v);
            }
            for (uint32_t k = 0; k < 3; ++k) {
                const uint32_t q = first + k * 2, t[6] = {q, q + 1, q + 3, q, q + 3, q + 2};
                for (int j = 0; j < 6; ++j) m.i.push_back(t[side ? j : 5 - j]);
            }
        }
        RoundScene s(m, 0);
        for (int k = 0; k < 3; ++k) s.Draw(true, 1);
        WorldLight lamp = {{-20, 0, 0}, 900, {1, 1, 1}, 7};
        VobInstance in = InstanceAt(0x8501, 80, 0xFFFFFFFF);
        in.world[13] = -40;
        std::vector<Lit> l[2];
        for (int on = 0; on < 2; ++on) {
            FramePacket p = VobPacket(6500, 1);
            p.highDetail = on;
            for (int k = 0; k < 2; ++k) s.Draw(on != 0, 1);
            l[on] = LightAt(p, &in, &lamp, 1, {{32, 32}, {29, 32}, {35, 32}, {32, 28}, {32, 36}, {30, 35}, {34, 29}});
        }
        for (size_t i = 0; i < l[0].size(); ++i) { printf(" %.3f/%.3f", l[1][i].r, l[0][i].r); CHECK(l[0][i].r > 0.02f && l[1][i].r > 0.7f * l[0][i].r); }
        printf("  %d side(s), round / flat\n", sides);
    }
}
static void test_round_things_drawn_round() {
    for (int kind = 0; kind < 4; ++kind) {
        static const char* const names[4] = {"object", "skin", "part on a bone", "head"};
        RoundScene s(Barrel(6, 30, 80, true), kind);
        const int off = s.Late(false), offAll = s.all;
        int last = off, jump = 0;
        for (int i = 0; i < 40; ++i) { const int w = s.Width(true, 1.0 / 40); jump = (std::max)(jump, abs(w - last)); last = w; }
        const int on = s.Late(true), onAll = s.all, holes = s.holes;
        printf("  %s: %d pixels wide, %d when round, by %d at once; %d and %d in all, %d holes\n", names[kind], off, on, jump, offAll, onAll, holes);
        CHECK(on >= off + 3 && jump <= 2 && onAll > offAll && holes == 0);
        CHECK(s.Late(false) == off && s.all == offAll);
    }
}
static void test_a_bodys_rim_is_as_round_as_a_things() {   // a low barrel, looked into from above
    int all[3] = {}, was[3] = {};
    for (int kind : {0, 1}) {
        RoundScene s(Barrel(6, 30, 20, true), kind);
        s.tilt = 0.7f;
        s.Late(false); was[kind] = s.all;
        s.Late(true); all[kind] = s.all;
        printf("  %s: %d pixels, %d when round, %d holes\n", kind ? "skin" : "object", was[kind], all[kind], s.holes);
        CHECK(s.holes == 0);
    }
    CHECK(was[0] == was[1] && all[0] > was[0] + 8 && abs(all[1] - all[0]) <= 3);
}
static void test_a_lid_with_a_bevel_stays_flat() {   // 100 x 60, a 6 cm bevel of 30 degrees around it, sides of 40
    for (bool smooth : {false, true}) {
        RoundM m;
        const float in = 6, d = 6 * 0.577f;
        const float t[4][3] = {{in, 40 + d, in}, {in, 40 + d, 60 - in}, {100 - in, 40 + d, 60 - in}, {100 - in, 40 + d, in}},
                    o[4][3] = {{0, 40, 0}, {0, 40, 60}, {100, 40, 60}, {100, 40, 0}}, u[4][3] = {{0, 0, 0}, {0, 0, 60}, {100, 0, 60}, {100, 0, 0}};
        RoundTri(m, t[0], t[1], t[2]); RoundTri(m, t[0], t[2], t[3]);
        for (int k = 0; k < 4; ++k) {
            const int n = (k + 1) % 4;
            RoundTri(m, t[k], o[k], o[n]); RoundTri(m, t[k], o[n], t[n]);
            RoundTri(m, o[k], u[k], u[n]); RoundTri(m, o[k], u[n], o[n]);
        }
        if (smooth) for (MeshVertex& v : m.v) if (v.pos[1] > 1) { v.nrm[0] = v.pos[0] < 50 ? -0.3f : 0.3f; v.nrm[1] = 0.9f; v.nrm[2] = v.pos[2] < 30 ? -0.3f : 0.3f; }
        float most = 0;
        for (const auto& s : g2r::RoundShape(m.v.data(), (uint32_t)m.v.size(), m.i.data(), (uint32_t)m.i.size(), {}))
            for (const float* c : s.c) most = (std::max)(most, sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]));
        printf("  moves by %.2f cm at most\n", most);
        CHECK(most < 0.1f);
    }
}
static void test_no_crack_beside_a_late_cutout() {   // one half of every stave has a texture that comes later and has holes elsewhere
    RoundM b = Barrel(6, 30, 80, true), m;
    m.v = b.v;
    for (int half = 0; half < 2; ++half)
        for (size_t t = 0; t < b.i.size() / 3; ++t) if ((t % 4 == 1) == (half == 1)) m.i.insert(m.i.end(), b.i.begin() + t * 3, b.i.begin() + t * 3 + 3);
    RoundScene s(b, false);
    PutRound(0x8501, 6500, m, false, 0x6501, (uint32_t)(m.i.size() / 4 * 3));
    s.Late(true);
    const int before = s.holes;
    uint32_t px[16 * 16];
    for (uint32_t& p : px) p = 0xFFFFFFFF;
    px[0] = 0x00FFFFFF;                   // the barrel's points all have u, v = 0.5: never seen
    PutRecord(0x6501, 16, 16, G2TEX_BGRA8, px, sizeof(px));
    s.Late(true);
    printf("  %d holes before the texture came, %d after\n", before, s.holes);
    CHECK(before == 0 && s.holes == 0);
}
static void test_item_in_the_inventory_drawn_round() {
    RoundM b = Barrel(6, 30, 80, true);
    for (size_t t = 0; t + 2 < b.i.size(); t += 3) std::swap(b.i[t + 1], b.i[t + 2]);   // round the way the game's go: its outside is drawn
    RoundScene s(b, false);
    PreviewInstance pi = {};
    pi.meshId = 0x8501; pi.cell = 3; pi.ambient = 0xFFFFFFFF;
    Identity(pi.objToView);
    pi.objToView[13] = -40; pi.objToView[14] = 75;
    Perspective(pi.proj);
    int wide[2], rowsBad = 0;
    for (int on = 0; on < 2; ++on) {
        for (int i = 0; i < 41; ++i) {
            g2r::SetClock(s.clock += 0.05);
            FramePacket p = VobPacket(6500, 0);
            p.highDetail = on; p.previewCount = 1;
            CHECK(g2r::RenderFrame(p, nullptr, nullptr, &pi));
            Sleep(3);
        }
        int first = -1, last = -1, n = 0;
        for (int x = 0; x < (int)kG2PreviewCell; ++x) { uint32_t c = 0; g2r::ReadBackPreview(3 * kG2PreviewCell + x, kG2PreviewCell / 2, &c); if (Ch(c, 3)) { if (first < 0) first = x; last = x; ++n; } }
        wide[on] = n; rowsBad += last - first + 1 != n;
    }
    printf("  %d pixels wide, %d when round\n", wide[0], wide[1]);
    CHECK(wide[0] > 40 && wide[1] >= wide[0] + 6 && !rowsBad);
}
static void test_box_stays_and_a_new_mesh_has_no_old_curves() {
    RoundScene s(Barrel(6, 30, 80, true), false);
    CHECK(s.Late(true) > 0);
    RoundM b = Box(50);
    for (MeshVertex& v : b.v) { v.pos[0] -= 25; v.pos[2] -= 25; }
    PutRound(0x8501, 6500, b, false);     // at the same address
    const int first = s.Width(true, 1.0 / 60, true), firstAll = s.all;
    PutRound(0x8501, 6500, Barrel(6, 30, 80, true), false);
    s.Width(true);                        // its curves are being worked out: what comes back is not for the box
    PutRound(0x8501, 6500, b, false);
    CHECK(s.Late(true) == first && s.all == firstAll && s.Late(false) == first && s.all == firstAll);
}

static void test_lost_device_is_noticed() {
    CHECK(!g2r::DeviceLost());
    Microsoft::WRL::ComPtr<ID3D12Device5> d;
    CHECK(SUCCEEDED(g2r::Device()->QueryInterface(IID_PPV_ARGS(&d))));
    if (d) d->RemoveDevice();
    CHECK(g2r::DeviceLost());
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!g2r::InitDevice(0)) { printf("InitDevice failed\n"); return 1; }
    if (argc == 3 && strcmp(argv[1], "sky") == 0) return SkySheet(argv[2]);
    if (argc == 3 && strcmp(argv[1], "only") == 0) g_only = argv[2];
    RUN(test_hd_file_round_trip);
    RUN(test_hd_file_of_a_moving_model);
    RUN(test_hd_file_of_fur);
    RUN(test_hd_file_of_hair);
    RUN(test_fur_thins_out_without_a_jump);
    RUN(test_hd_file_broken);
    RUN(test_hd_loads_once);
    RUN(test_hd_what_is_seen_comes_first);
    RUN(test_ground_is_rounded_and_stays_closed);
    RUN(test_openings_are_cut);
    RUN(test_staircase_in_a_tower_is_round);
    RUN(test_towers_are_round);
    RUN(test_window_ends_are_known);
    RUN(test_added_window_has_its_light);
    RUN(test_hd_no_folder);
    RUN(test_tonemap_midtones_near_identity);
    RUN(test_tonemap_highlights_compress);
    RUN(test_tonemap_off_is_identity_clamped);
    RUN(test_triangle_world_renders);
    RUN(test_gpu_frame_time_and_memory_measured);
    RUN(test_tonemap_applied_by_post);
    RUN(test_sky_fills_pixels_without_geometry);
    RUN(test_sky_colours_follow_the_day);
    RUN(test_sun_and_moon_where_the_state_says);
    RUN(test_clouds_cover_the_sky_with_the_weather);
    RUN(test_vertex_colour_modulates);

    RUN(test_fog_linear);
    RUN(test_generation_reopen);
    RUN(test_torn_world_is_not_loaded);
    RUN(test_lightmap_modulates);
    RUN(test_alpha_test_material_cuts_out);
    RUN(test_level_polygon_hides_its_back);
    RUN(test_water_covers_deep_ground_and_leaves_the_shore);
    RUN(test_water_seen_from_above_hides_its_underside);
    RUN(test_clearer_water_shows_more_of_its_bed);
    RUN(test_falls_know_their_sides_and_their_pool);
    RUN(test_waterfall_is_white_water_that_runs);
    RUN(test_pool_mirrors_its_waterfall);
    RUN(test_mist_stands_at_the_foot_of_a_waterfall);
    RUN(test_mist_is_as_dark_as_its_place);
    RUN(test_diver_sees_no_end_of_a_waterfall);
    RUN(test_view_under_water);
    RUN(test_surface_above_a_diver_in_a_falling_river);
    RUN(test_the_game_gets_the_waters_depth);
    RUN(test_water_has_no_broken_pixels_in_any_light);
    RUN(test_shore_points_and_occasional_bursts);
    RUN(test_water_shows_behind_a_fading_object);
    RUN(test_no_outline_on_water_beside_an_object);
    RUN(test_half_scale_fills_the_output);
    RUN(test_history_cut);
    RUN(test_halton_covers_the_pixel);
    RUN(test_still_camera_gives_zero_motion);
    RUN(test_camera_motion);
    RUN(test_moved_object_has_its_own_motion);
    RUN(test_skinned_motion_uses_last_bones);
    RUN(test_ray_hits_level_object_and_character);
    RUN(test_glass_is_dark_in_a_dark_room);
    RUN(test_no_memory_for_the_light_is_told_to_the_game);
    RUN(test_bark_in_the_wind_does_not_shade_itself);
    RUN(test_teleport_into_a_closed_room_brings_no_daylight);
    RUN(test_ray_passes_through_a_hole);
    RUN(test_gbuffer_holds_texture_and_normal);
    RUN(test_gbuffer_marks_grass);
    RUN(test_wall_shadows_the_lamp);
    RUN(test_sun_shadow_edge_softens_with_distance);
    RUN(test_light_is_steady_when_nothing_moves);
    RUN(test_moved_lamp_leaves_no_trail);
    RUN(test_baked_light_has_no_effect_with_ray_tracing);
    RUN(test_without_the_added_light_a_dark_room_is_black);
    RUN(test_far_rooms_fade_like_the_rest_with_rays);
    RUN(test_closed_room_is_dark_without_a_lamp);
    RUN(test_room_with_a_window_gets_daylight);
    RUN(test_heavier_rays_show_where_things_touch);
    RUN(test_heavier_rays_leak_nothing_and_are_steady);
    RUN(test_ground_map_knows_hollows);
    RUN(test_air_shows_the_sun_and_its_shadows);
    RUN(test_air_glows_around_a_lamp_at_night);
    RUN(test_mist_lies_low_and_is_steady);
    RUN(test_mist_in_caves_not_in_houses);
    RUN(test_mist_is_steady_beside_a_house);
    RUN(test_haze_is_golden);
    RUN(test_light_comes_through_leaves);
    RUN(test_light_seeps_onto_open_ground);
    RUN(test_polished_metal_mirrors_the_room);
    RUN(test_armour_keeps_its_shine_without_mirrors);
    RUN(test_mirror_shows_no_lamp_through_a_wall);
    RUN(test_red_wall_tints_the_floor);
    RUN(test_probes_do_not_leak_through_a_wall);
    RUN(test_daylight_stays_when_the_camera_dives);
    RUN(test_new_level_starts_with_fresh_probes);
    RUN(test_ray_scene_follows_a_level_change);
    RUN(test_swaying_leaf_motion);
    RUN(test_water_moves_as_its_surface);
    RUN(test_upscale_ratio);
    RUN(test_thin_bars_stay_at_a_lower_size);
    {
        wchar_t dir[MAX_PATH];
        GetModuleFileNameW(nullptr, dir, MAX_PATH);
        *wcsrchr(dir, L'\\') = 0;
        g2r::UpscaleInit(dir);
        g2r::FrameGenInit(dir);
    }
    RUN(test_dlss_sharpens_a_still_edge);
    RUN(test_fsr_sharpens_a_still_edge);
    RUN(test_empty_places_stay_empty_when_upscaled);
    RUN(test_dlss_between_frame_is_halfway);
    RUN(test_fsr_between_frame_is_halfway);
    RUN(test_no_between_frame_after_a_cut);
    RUN(test_quality_changed_while_playing);
    RUN(test_missing_library_falls_back);
    RUN(test_light_grid_finds_each_light);
    RUN(test_lamp_lights_the_level_around_it);
    RUN(test_light_lut_maps_vertex_intensity);
    RUN(test_sunless_vertex_light_skips_the_day_table);
    RUN(test_texop_modulate2x);
    RUN(test_transparent_texels_cut_out_without_material_flag);
    RUN(test_lightmapped_stages_add_lightmap_and_vertex_light);
    RUN(test_alpha_test_uses_engine_reference);
    RUN(test_new_world_evicts_textures_it_does_not_use);
    RUN(test_match_turned_and_scaled);
    RUN(test_match_two_touching);
    RUN(test_firs_that_touch);
    RUN(test_unmatched_fir_stays_a_fir);
    RUN(test_unmatched_gets_same_size);
    RUN(test_unmatched_ignores_a_stray_branch);
    RUN(test_match_leaves_others);
    RUN(test_match_each_to_its_kind);
    RUN(test_unmatched_crown_and_bush);
    RUN(test_unmatched_crown_with_a_bush_in_its_tree); RUN(test_two_unmatched_kinds_in_one_tree); RUN(test_leaves_beside_a_found_tree_make_no_other); RUN(test_unlike_crown_stays);
    RUN(test_match_no_firs);
    RUN(test_match_many_and_stop);
    RUN(test_hd_pick_is_continuous);
    RUN(test_hd_versions_change_far_away);
    RUN(test_ground_is_drawn_rounded);
    RUN(test_hd_object_drawn_and_back);
    RUN(test_window_shows_what_is_behind);
    RUN(test_window_gets_one_on_the_other_side);
    RUN(test_painted_window_without_its_model);
    RUN(test_hd_part_of_a_jointed_model);
    RUN(test_hd_distance_versions_dissolve);
    RUN(test_hd_veil_is_smooth_when_upscaled);
    RUN(test_hd_part_with_the_games_texture);
    RUN(test_hd_see_through_part_of_its_own);
    RUN(test_hd_shape_inside_the_simple_one_is_lit);
    RUN(test_hd_stone_keeps_the_shadow_of_a_small_thing);
    RUN(test_hd_preview_hides_back_faces);
    RUN(test_hd_preview_has_smooth_edges);
    RUN(test_hd_previews_of_their_own_size);
    RUN(test_hd_item_in_the_inventory);
    RUN(test_hd_bow_in_a_small_square);
    RUN(test_hd_carried_item);
    RUN(test_hd_parts_versions_dissolve);
    RUN(test_hd_part_inside_the_simple_one_is_lit);
    RUN(test_hd_moving_item_follows_the_games_points);
    RUN(test_hd_moving_item_inside_the_simple_one_is_lit);
    RUN(test_hd_fur_follows_the_bones);
    RUN(test_hd_hair_grows_where_the_face_has_it);
    RUN(test_hd_leaves_thin_out_before_the_camera);
    RUN(test_hd_of_another_mesh_not_used);
    RUN(test_hd_unusable_texture_keeps_original);
    RUN(test_hd_fading_object_stays_detailed);
    RUN(test_hd_rays_meet_original);
    RUN(test_round_shape_of_a_barrel);
    RUN(test_a_string_does_not_swell);
    RUN(test_round_cloth_of_two_sides);
    RUN(test_round_cloth_is_lit_on_its_hollow_side);
    RUN(test_round_things_drawn_round);
    RUN(test_rims_of_a_body_are_bent);
    RUN(test_a_bodys_rim_is_as_round_as_a_things);
    RUN(test_a_lid_with_a_bevel_stays_flat);
    RUN(test_no_crack_beside_a_late_cutout);
    RUN(test_item_in_the_inventory_drawn_round);
    RUN(test_box_stays_and_a_new_mesh_has_no_old_curves);
    RUN(test_big_texture_comes_and_goes);
    RUN(test_big_texture_address_reused);
    RUN(test_big_texture_broken_or_no_room);
    RUN(test_big_texture_near_one_first);
    RUN(test_big_texture_given_back_when_off);
    RUN(test_big_texture_level_change_and_close);
    RUN(test_relief_takes_the_light_of_its_side);
    RUN(test_relief_indoors_follows_the_lamp);
    RUN(test_flat_relief_changes_nothing);
    RUN(test_level_fir_replaced);
    RUN(test_level_fir_sways_as_before);
    RUN(test_level_fir_toggled);
    RUN(test_level_without_tree_numbers_keeps_its_firs);
    RUN(test_level_change_while_matching);
    RUN(test_mesh_ring_loads_mesh);
    RUN(test_vob_instance_drawn_at_world_matrix);
    RUN(test_fading_vob_blends_and_writes_depth);
    RUN(test_far_tree_dissolves);
    RUN(test_nearly_gone_vob_leaves_depth_alone);
    RUN(test_glass_part_blends_without_depth);
    RUN(test_shiny_part_reflects_the_sky);
    RUN(test_leaf_seen_from_behind_is_lit);
    RUN(test_vob_lighting_matches_fixed_function);
    RUN(test_vob_alpha_test_uses_reference);
    RUN(test_vobs_occluded_by_world_depth);
    RUN(test_skin_single_node_moves_with_node);
    RUN(test_model_constants_carry_node_count);
    RUN(test_wind_base_fixed);
    RUN(test_wind_top_bounded);
    RUN(test_wind_smooth);
    RUN(test_wind_zero_strength_still);
    RUN(test_skin_blend_of_two_nodes);
    RUN(test_skin_applies_fatness_along_normal);
    RUN(test_morph_positions_drawn_as_given);
    RUN(test_camera_inside_the_head);
    RUN(test_far_creature_dissolves);
    RUN(test_rigid_node_mesh_follows_its_node);
    RUN(test_extra_morph_drawn_with_its_positions);
    RUN(test_rigid_mesh_ignores_head_morph_positions);
    RUN(test_level_mesh_tree_sways);
    RUN(test_level_mesh_tree_follows_the_wind_setting);
    RUN(test_clutter_density);
    RUN(test_clutter_points_stable);
    RUN(test_clutter_reaches_far_and_thins_out);
    RUN(test_clutter_out_of_view_left_out);
    RUN(test_clutter_skips_steep_and_other_ground);
    RUN(test_clutter_rebuilt_for_new_world);
    RUN(test_clutter_drawn_on_the_ground);
    RUN(test_floor_grows_under_trees);
    RUN(test_floor_plants_stay_where_they_are);
    RUN(test_floor_meshes_are_whole);
    RUN(test_floor_is_drawn_and_can_be_switched_off);
    RUN(test_rock_has_ledges);
    RUN(test_stretched_rock_gets_grain);
    RUN(test_rock_grain_changes_slowly);
    RUN(test_fireflies_only_in_dry_nights);
    RUN(test_preview_cell_rect);
    RUN(test_preview_renders_into_its_cell);
    RUN(test_rain_falls_outside_and_not_under_a_roof);
    RUN(test_far_rooms_in_rain_are_not_black);
    RUN(test_snow_falls_in_flakes_not_streaks);
    RUN(test_effects_blend_as_the_engine_asked);
    RUN(test_smoke_takes_the_light_of_its_place);
    RUN(test_broth_is_seen_through);
    RUN(test_doors_of_furniture);
    RUN(test_liquid_bubbles);
    RUN(test_liquid_is_clear);
    RUN(test_liquid_has_no_streaks_on_top);
    RUN(test_steam_is_a_soft_puff);
    RUN(test_water_mirrors_what_the_screen_does_not_show);
    RUN(test_blob_shadows_make_way_for_real_ones);
    RUN(test_cobwebs_are_drawn_from_the_packs_threads);
    RUN(test_cobwebs_are_as_fine_far_from_the_middle_of_the_level);
    RUN(test_effect_texture_arriving_with_a_new_level_is_kept);
    RUN(test_particle_fades_into_the_wall_behind_it);
    RUN(test_haze_fades_into_the_waters_surface);
    RUN(test_level_polygon_wins_the_tie_with_the_wall_it_lies_on);
    RUN(test_effect_fog_follows_the_world);
    RUN(test_bright_effects_glow);
    RUN(test_faint_trail_stays_faint);
    RUN(test_lost_device_is_noticed);             // the last: nothing can be drawn after it
    g2r::ShutdownWorld();
    g2r::ShutdownDevice();
    printf(g_failed ? "FAILED (%d)\n" : "ALL PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
