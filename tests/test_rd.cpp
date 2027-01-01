#include <thread>
// Tests for the D3D12 backend (rd::): renders into a hidden window's scene target and reads pixels back.
#include "sky_state.h"
#include "common.h"
#include "rd/renderer.h"
#include "rd/formats.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <vector>
#include <initializer_list>
#include "render_link.h"
#include "frame_pace.h"
#include "world_frame.h"
#include "vob_frame.h"
#include "vob_mesh.h"
#include "texture_feed.h"
#include "vob_probe.h"
#include "model_frame.h"
#include "preview_frame.h"
#include <string>
#include <wchar.h>

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_failed; } } while (0)
#define RUN(t) do { printf("%s\n", #t); t(); } while (0)

static const UINT W = 64, H = 64;

static HWND MakeWindow() {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "rd_test";
    RegisterClassA(&wc);
    return CreateWindowA("rd_test", "rd_test", WS_OVERLAPPEDWINDOW, 0, 0, W, H, nullptr, nullptr, wc.hInstance, nullptr);
}

static uint32_t Pixel(UINT x, UINT y) {
    std::vector<uint32_t> px;
    RECT r = {(LONG)x, (LONG)y, (LONG)x + 1, (LONG)y + 1};
    if (!rd::ReadRT(r, px) || px.empty()) return 0xDEADBEEF;
    return px[0];
}
static std::vector<uint32_t> All() {
    std::vector<uint32_t> px;
    RECT r = {0, 0, (LONG)W, (LONG)H};
    rd::ReadRT(r, px);
    return px;
}
static bool Near(uint32_t a, uint32_t b, int tol) {
    for (int s = 0; s < 32; s += 8) {
        int d = (int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF);
        if (d < -tol || d > tol) return false;
    }
    return true;
}
static void Clear(uint32_t argb) { rd::Clear(nullptr, 0, true, argb, true, 1.0f); }

// state that outputs the diffuse colour, no depth, no culling
static rd::DrawState Flat() {
    rd::DrawState s;
    s.zEnable = 0; s.zWrite = 0; s.cull = 1;
    s.stage[0].colorOp = 2; s.stage[0].colorArg1 = 0;   // SELECTARG1(DIFFUSE)
    s.stage[0].alphaOp = 2; s.stage[0].alphaArg1 = 0;
    s.viewport = {0, 0, (float)W, (float)H, 0, 1};
    return s;
}
static rd::Vtx Scr(float x, float y, uint32_t c, float u = 0, float v = 0) {
    rd::Vtx o = {}; o.x = x; o.y = y; o.z = 0.5f; o.w = 1.0f; o.dif = c; o.u0 = u; o.v0 = v; return o;
}

static void test_clear_and_readback() {
    Clear(0xFF336699);
    CHECK(Pixel(5, 5) == 0xFF336699);
    CHECK(Pixel(63, 63) == 0xFF336699);
}

static void test_pretransformed_triangle() {
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    rd::Vtx v[3] = {Scr(0, 0, 0xFFFF0000), Scr(40, 0, 0xFFFF0000), Scr(0, 40, 0xFFFF0000)};
    rd::Draw(s, v, 3, nullptr, 0);
    CHECK(Pixel(10, 10) == 0xFFFF0000);
    CHECK(Pixel(50, 50) == 0xFF000000);
}

static void Identity(float* m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }

// A D3D7 viewport maps clip x=-1..1 to pixels 0..W with pixel centres on integers, exactly like XYZRHW input.
static void test_world_matches_pretransformed() {
    rd::DrawState s = Flat();
    const float sx[3] = {3, 50, 7}, sy[3] = {2, 20, 61};
    Clear(0xFF000000);
    rd::Vtx a[3];
    for (int i = 0; i < 3; ++i) a[i] = Scr(sx[i], sy[i], 0xFF00FF00);
    rd::Draw(s, a, 3, nullptr, 0);
    std::vector<uint32_t> ref = All();
    Clear(0xFF000000);
    s.vmode = rd::VM_WORLD;
    Identity(s.world); Identity(s.view); Identity(s.proj);
    rd::Vtx b[3];
    for (int i = 0; i < 3; ++i) {
        b[i] = Scr(sx[i] / W * 2 - 1, 1 - sy[i] / H * 2, 0xFF00FF00);
        b[i].z = 0.5f;
    }
    rd::Draw(s, b, 3, nullptr, 0);
    std::vector<uint32_t> got = All();
    CHECK(ref.size() == got.size() && !ref.empty());
    int diff = 0, green = 0;
    for (size_t i = 0; i < ref.size() && i < got.size(); ++i) { diff += ref[i] != got[i]; green += ref[i] == 0xFF00FF00; }
    if (diff) printf("  %d of %d pixels differ\n", diff, (int)ref.size());
    CHECK(diff == 0);
    CHECK(green > 200);
}

static void FullQuad(rd::DrawState& s, uint32_t c, float z = 0.5f) {
    rd::Vtx v[6] = {Scr(0, 0, c, 0, 0), Scr(W, 0, c, 1, 0), Scr(0, H, c, 0, 1), Scr(0, H, c, 0, 1), Scr(W, 0, c, 1, 0), Scr(W, H, c, 1, 1)};
    for (auto& x : v) x.z = z;
    rd::Draw(s, v, 6, nullptr, 0);
}

static void test_indexed_draw() {
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    rd::Vtx v[4] = {Scr(0, 0, 0xFF0000FF), Scr(W, 0, 0xFF0000FF), Scr(0, H, 0xFF0000FF), Scr(W, H, 0xFF0000FF)};
    uint16_t idx[6] = {0, 1, 2, 2, 1, 3};
    rd::Draw(s, v, 4, idx, 6);
    CHECK(Pixel(60, 60) == 0xFF0000FF);
    CHECK(Pixel(2, 2) == 0xFF0000FF);
}

static void test_bc_and_16bit_formats_upload() {
    // BC1 block: colour0 = pure red (565 0xF800), colour1 = black, all indices 0
    uint8_t bc1[8] = {0x00, 0xF8, 0x00, 0x00, 0, 0, 0, 0};
    rd::Tex* t = rd::CreateTex(4, 4, 1, rd::TexFmt::BC1);
    CHECK(t != nullptr);
    rd::UploadTex(t, 0, bc1, 8);
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    s.tex[0] = t; s.stage[0].colorOp = 2; s.stage[0].colorArg1 = 2;   // SELECTARG1(TEXTURE)
    FullQuad(s, 0xFFFFFFFF);
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    rd::DestroyTex(t);

    // 16-bit 4444 texel with alpha 0 under alpha test GREATEREQUAL 1: the pixel is discarded
    uint16_t texel = 0x0F00;   // A=0 R=F
    std::vector<uint32_t> rgba(1);
    CHECK(rd::Expand16(&texel, 2, 1, 1, rd::Fmt16::ARGB4444, rgba.data(), 4));
    rd::Tex* t2 = rd::CreateTex(1, 1, 1, rd::TexFmt::RGBA8);
    rd::UploadTex(t2, 0, rgba.data(), 4);
    Clear(0xFF000000);
    s.tex[0] = t2; s.alphaFunc = 7; s.alphaRef = 1;
    s.stage[0].alphaOp = 2; s.stage[0].alphaArg1 = 2;
    FullQuad(s, 0xFFFFFFFF);
    CHECK(Pixel(30, 30) == 0xFF000000);
    rd::DestroyTex(t2);
}

static void test_expand16_formats() {
    uint32_t out[4];
    uint16_t in565[1] = {0x07E0};
    CHECK(rd::Expand16(in565, 2, 1, 1, rd::Fmt16::RGB565, out, 4) && out[0] == 0xFF00FF00);
    uint16_t in1555[2] = {0x7C00, 0xFC00};
    CHECK(rd::Expand16(in1555, 4, 2, 1, rd::Fmt16::ARGB1555, out, 8) && out[0] == 0x00FF0000 && out[1] == 0xFFFF0000);
    uint16_t in4444[1] = {0x80F0};
    CHECK(rd::Expand16(in4444, 2, 1, 1, rd::Fmt16::ARGB4444, out, 4));
    CHECK(out[0] == 0x8800FF00);   // A=8 R=0 G=F B=0
}

// Fixed-function lighting: a directional light straight onto the surface, material diffuse 50% grey.
static void test_directional_light() {
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    s.vmode = rd::VM_WORLD;
    Identity(s.world); Identity(s.view); Identity(s.proj);
    s.lighting = 1; s.hasNormal = 1; s.colorVertex = 0;
    s.material.diffuse[0] = s.material.diffuse[1] = s.material.diffuse[2] = 0.5f; s.material.diffuse[3] = 1;
    s.numLights = 1;
    rd::Light& l = s.lights[0];
    l.type = 3; l.dir[0] = 0; l.dir[1] = 0; l.dir[2] = 1;
    l.diffuse[0] = l.diffuse[1] = l.diffuse[2] = 1; l.diffuse[3] = 1;
    rd::Vtx v[3];
    const float p[3][2] = {{-1, 1}, {1, 1}, {-1, -1}};
    for (int i = 0; i < 3; ++i) { v[i] = Scr(p[i][0], p[i][1], 0); v[i].z = 0.5f; v[i].nx = 0; v[i].ny = 0; v[i].nz = -1; }
    rd::Draw(s, v, 3, nullptr, 0);
    uint32_t c = Pixel(5, 5);
    if (!Near(c, 0xFF808080, 2)) printf("  got %08X\n", c);
    CHECK(Near(c, 0xFF808080, 2));
    // light from behind: no contribution, ambient 0 -> black
    l.dir[2] = -1;
    Clear(0xFF000000);
    rd::Draw(s, v, 3, nullptr, 0);
    CHECK(Near(Pixel(5, 5), 0xFF000000, 1));
}

// Linear table fog halfway between start and end mixes the surface 50/50 with the fog colour.
static void test_linear_fog() {
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    s.vmode = rd::VM_WORLD;
    Identity(s.world); Identity(s.view); Identity(s.proj);
    s.fog = 1; s.fogTable = 3; s.fogStart = 0; s.fogEnd = 1; s.fogColor = 0xFF0000FF;
    rd::Vtx v[3];
    const float p[3][2] = {{-1, 1}, {1, 1}, {-1, -1}};
    for (int i = 0; i < 3; ++i) { v[i] = Scr(p[i][0], p[i][1], 0xFFFFFFFF); v[i].z = 0.5f; }
    rd::Draw(s, v, 3, nullptr, 0);
    uint32_t c = Pixel(5, 5);
    if (!Near(c, 0xFF8080FF, 3)) printf("  got %08X\n", c);
    CHECK(Near(c, 0xFF8080FF, 3));
}

// D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR + texture transform: the env-mapping path the game uses.
static void test_reflection_texcoords() {
    uint32_t texels[4] = {0xFFFF0000, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00};   // 2x2, top-left red
    rd::Tex* t = rd::CreateTex(2, 2, 1, rd::TexFmt::RGBA8);
    rd::UploadTex(t, 0, texels, 8);
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    s.vmode = rd::VM_WORLD;
    Identity(s.world); Identity(s.view); Identity(s.proj);
    s.hasNormal = 1;
    s.tex[0] = t; s.samp[0].mag = 1; s.samp[0].min = 1;
    s.stage[0].colorOp = 2; s.stage[0].colorArg1 = 2;
    s.stage[0].texCoordIndex = 0x30000; s.stage[0].ttf = 2;
    // surface facing the camera: N = (0,0,-1), eye at origin, vertex at z>0 -> R = (0,0,-1)
    // texture matrix: u = -0.25 * Rz, v = 0.25 (row-vector convention: uv = (Rx,Ry,Rz,1) * M)
    memset(s.texm[0], 0, 64);
    s.texm[0][8] = -0.25f;   // row 2 (z) -> u
    s.texm[0][13] = 0.25f;   // row 3 (1) -> v
    rd::Vtx v[3];
    const float p[3][2] = {{-1, 1}, {1, 1}, {-1, -1}};
    for (int i = 0; i < 3; ++i) { v[i] = Scr(p[i][0] * 0.001f, p[i][1] * 0.001f, 0xFFFFFFFF); v[i].z = 0.5f; v[i].nz = -1; }
    // proj that keeps the tiny triangle full screen: scale x,y by 1000
    s.proj[0] = 1000; s.proj[5] = 1000;
    rd::Draw(s, v, 3, nullptr, 0);
    uint32_t c = Pixel(5, 5);
    if (c != 0xFFFF0000) printf("  got %08X\n", c);
    CHECK(c == 0xFFFF0000);
    rd::DestroyTex(t);
}

static void test_depth_test() {
    Clear(0xFF000000);
    rd::DrawState s = Flat();
    s.zEnable = 1; s.zWrite = 1; s.zFunc = 4;   // LESSEQUAL
    FullQuad(s, 0xFFFF0000, 0.3f);
    FullQuad(s, 0xFF00FF00, 0.6f);   // behind: rejected
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    FullQuad(s, 0xFF0000FF, 0.1f);   // in front
    CHECK(Pixel(30, 30) == 0xFF0000FF);
}

static void test_blend_modulate_and_add() {
    Clear(0xFF808080);
    rd::DrawState s = Flat();
    s.blend = 1; s.srcBlend = 9; s.dstBlend = 1;   // DESTCOLOR, ZERO: multiply
    FullQuad(s, 0xFF808080);
    CHECK(Near(Pixel(30, 30), 0xFF404040, 1));
    s.srcBlend = 2; s.dstBlend = 2;                // ONE, ONE: add
    FullQuad(s, 0xFF101010);
    CHECK(Near(Pixel(30, 30), 0xFF505050, 1));
}

static rd::Tex* SolidTex(uint32_t c) {
    rd::Tex* t = rd::CreateTex(1, 1, 1, rd::TexFmt::RGBA8);
    rd::UploadTex(t, 0, &c, 4);
    return t;
}
// Final review: a draw whose vertex data does not fit the upload ring flushes the frame halfway through the draw.
// The descriptors it already took must not be handed to the next draw (that one would overwrite its texture).
static void test_draw_survives_mid_draw_ring_flush() {
    rd::Tex* red = SolidTex(0xFFFF0000);
    rd::Tex* green = SolidTex(0xFF00FF00);
    Clear(0xFF000000);
    Pixel(0, 0);   // a readback submits: ring and descriptor slots start over
    rd::Tex* big = rd::CreateTex(512, 512, 1, rd::TexFmt::RGBA8);
    rd::Tex* small = rd::CreateTex(64, 1, 1, rd::TexFmt::RGBA8);
    std::vector<uint32_t> fill(512 * 512, 0xFF123456);
    while (rd::RingSpaceLeft() > (1u << 20) + 16384) rd::UploadTex(big, 0, fill.data(), 512 * 4);   // 1 MB each
    while (rd::RingSpaceLeft() > 16384) rd::UploadTex(small, 0, fill.data(), 64 * 4);                // 512 bytes each
    CHECK(rd::RingSpaceLeft() > 4096);   // room for the constants, not for the vertices below

    rd::DrawState s = Flat();
    s.stage[0].colorOp = 2; s.stage[0].colorArg1 = 2;   // SELECTARG1(TEXTURE)
    std::vector<rd::Vtx> a(2001, Scr(0, 0, 0xFFFFFFFF));  // left half + degenerate padding: ~100 KB of vertices
    a[0] = Scr(0, 0, 0xFFFFFFFF, 0, 0); a[1] = Scr(32, 0, 0xFFFFFFFF, 1, 0); a[2] = Scr(0, H, 0xFFFFFFFF, 0, 1);
    a[3] = Scr(0, H, 0xFFFFFFFF, 0, 1); a[4] = Scr(32, 0, 0xFFFFFFFF, 1, 0); a[5] = Scr(32, H, 0xFFFFFFFF, 1, 1);
    s.tex[0] = red;
    rd::Draw(s, a.data(), (UINT)a.size(), nullptr, 0);
    rd::Vtx b[6] = {Scr(32, 0, 0xFFFFFFFF, 0, 0), Scr(W, 0, 0xFFFFFFFF, 1, 0), Scr(32, H, 0xFFFFFFFF, 0, 1),
                    Scr(32, H, 0xFFFFFFFF, 0, 1), Scr(W, 0, 0xFFFFFFFF, 1, 0), Scr(W, H, 0xFFFFFFFF, 1, 1)};
    s.tex[0] = green;
    rd::Draw(s, b, 6, nullptr, 0);
    CHECK(Pixel(10, 30) == 0xFFFF0000);
    CHECK(Pixel(50, 30) == 0xFF00FF00);
    rd::DestroyTex(big); rd::DestroyTex(small); rd::DestroyTex(red); rd::DestroyTex(green);
}

// rd creates the shared world targets and fence; the real x64 g2render.exe opens them through the link, clears the
// colour target to green and signals the fence; rd waits for it and reads green.
static void test_shared_world_targets_open_in_x64() {
    CHECK(rd::CreateWorldTargets(64, 32, 1));
    CHECK(rd::WorldColor() != nullptr && rd::WorldDepth() != nullptr);
    CHECK(LinkStart(ModuleDir()));
    ControlBlock* c = LinkControl();
    if (!c) return;
    for (int i = 0; i < 400 && c->rendererState == 0; ++i) Sleep(5);
    CHECK(c->rendererState == 1);
    const uint64_t luid = rd::AdapterLuid();
    c->adapterLuidLo = (uint32_t)luid;
    c->adapterLuidHi = (int32_t)(luid >> 32);
    c->rtW = 64; c->rtH = 32;
    c->gen = 1;
    FramePacket* p = LinkNextPacket();
    p->clearColor = 0xFF00FF00;
    p->viewport[2] = 64; p->viewport[3] = 32;
    const uint64_t release = rd::ReleaseWorldTargets();
    p->fenceWait = release;
    p->fenceSignal = release + 1;
    LinkSendFrame();
    CHECK(LinkWaitAck(5000));
    CHECK(c->rendererState == 1);
    if (c->rendererState != 1) printf("  renderer said: %s\n", c->message);
    CHECK(rd::WaitWorldFence(release + 1, 5000));
    std::vector<uint32_t> px;
    CHECK(rd::ReadWorldColor(RECT{0, 0, 64, 32}, px));
    CHECK(px.size() == 64 * 32 && px[0] == 0xFF00FF00 && px[64 * 32 - 1] == 0xFF00FF00);
    if (!px.empty()) printf("  world colour %08X\n", px[0]);
    // a second generation of another size: the renderer reopens
    CHECK(rd::CreateWorldTargets(32, 16, 2));
    c->rtW = 32; c->rtH = 16;
    c->gen = 2;
    p = LinkNextPacket();
    p->clearColor = 0xFFFF0000;
    p->viewport[2] = 32; p->viewport[3] = 16;
    const uint64_t release2 = rd::ReleaseWorldTargets();
    CHECK(release2 > release + 1);
    p->fenceWait = release2;
    p->fenceSignal = release2 + 1;
    LinkSendFrame();
    CHECK(LinkWaitAck(5000));
    CHECK(rd::WaitWorldFence(release2 + 1, 5000));
    CHECK(rd::ReadWorldColor(RECT{0, 0, 32, 16}, px));
    CHECK(px.size() == 32 * 16 && px[0] == 0xFFFF0000);
    LinkStop();
}

// ---- Task 5: composite and the per-frame world driver
static void test_composite_writes_depth() {
    CHECK(rd::CreateWorldTargets(W, H, 3));
    Clear(0xFF000000);
    rd::DebugFillWorld(0xFFFF0000, 0.5f);
    CHECK(rd::CompositeWorld());
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    rd::DrawState s = Flat();
    s.zEnable = 1; s.zWrite = 1; s.zFunc = 4;   // LESSEQUAL
    FullQuad(s, 0xFF00FF00, 0.7f);                // behind the world: hidden
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    FullQuad(s, 0xFF0000FF, 0.3f);                // in front: visible
    CHECK(Pixel(30, 30) == 0xFF0000FF);
}

static void test_composite_converts_depth() {   // the world was drawn with a farther far plane
    CHECK(rd::CreateWorldTargets(W, H, 3));
    const float map[2] = {0.1f, 0.5f};
    Clear(0xFF000000);
    rd::DebugFillWorld(0xFFFF0000, 0.5f);          // 0.35 for the game
    CHECK(rd::CompositeWorld(map));
    rd::DrawState s = Flat();
    s.zEnable = 1; s.zWrite = 1; s.zFunc = 4;
    FullQuad(s, 0xFF00FF00, 0.37f);
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    FullQuad(s, 0xFF0000FF, 0.33f);
    CHECK(Pixel(30, 30) == 0xFF0000FF);
    Clear(0xFF000000);
    const float beyond[2] = {0.6f, 1};
    rd::DebugFillWorld(0xFFFF0000, 0.9f);          // farther than anything the game knows
    CHECK(rd::CompositeWorld(beyond));
    FullQuad(s, 0xFF0000FF, 0.9999f);
    CHECK(Pixel(30, 30) == 0xFF0000FF);
}
static void test_seeing_far_moves_haze_and_far_plane() {
    auto packet = [](float start, float end, float farZ) {
        FramePacket p = {};
        p.sky.on = 1; p.fog = {1, 0x42538B, start, end};
        p.proj[0] = 1; p.proj[5] = 1.7f; p.proj[10] = farZ / (farZ - 1); p.proj[11] = 1; p.proj[14] = -p.proj[10];
        return p;
    };
    auto farOf = [](const FramePacket& p) { return -p.proj[14] / (p.proj[10] - 1); };
    float map[2];
    const FramePacket was = packet(2550, 8500, 9000);
    FramePacket p = was;
    WorldFrameSeeFar(&p, 7500, 8500, map);
    CHECK(!memcmp(&p, &was, sizeof(p)) && map[0] == 0 && map[1] == 1);   // as the game does it
    WorldFrameSeeFar(&p, 34000, 8500, map);
    printf("  haze %.0f to %.0f, far %.0f\n", p.fog.start, p.fog.end, farOf(p));
    CHECK(fabsf(p.fog.end - 34000) < 10 && p.fog.start > 2550 && p.fog.start < 10200 && fabsf(farOf(p) - 36000) < 600);
    for (float z : {50.0f, 500.0f, 5000.0f, 8900.0f}) {
        const float here = p.proj[10] + p.proj[14] / z, game = was.proj[10] + was.proj[14] / z;
        CHECK(fabsf(map[0] + map[1] * here - game) < 3e-7f);
    }
    p = packet(1320, 4400, 4700);                    // a misty place stays mistier than others
    WorldFrameSeeFar(&p, 34000, 8500, map);
    CHECK(p.fog.end > 15000 && p.fog.end < 20000);
    FramePacket wet = was; wet.sky.on = 0;           // under water
    const FramePacket wetWas = wet;
    WorldFrameSeeFar(&wet, 50000, 8500, map);
    CHECK(!memcmp(&wet, &wetWas, sizeof(wet)) && map[1] == 1);
    p = packet(9000, 30000, 32000);                  // a high sight setting: the last kilometre is the end
    WorldFrameSeeFar(&p, 50000, 8500, map);
    CHECK(p.fog.end < farOf(p) && farOf(p) < 101000 && p.fog.start < p.fog.end);
    p = was; p.fog.enabled = 0;
    WorldFrameSeeFar(&p, 50000, 8500, map);
    CHECK(fabsf(farOf(p) - 9000 * 50000 / 8500.0f) < 1500 && p.fog.end == 8500);
}
static void test_composite_blends_see_through_pixels() {   // colour is premultiplied by its coverage
    CHECK(rd::CreateWorldTargets(W, H, 3));
    Clear(0xFF00FF00);
    rd::DebugFillWorld(0x80800000, 0.5f);          // half covered red
    CHECK(rd::CompositeWorld());
    const uint32_t c = Pixel(30, 30);
    CHECK(((c >> 16) & 255) >= 126 && ((c >> 16) & 255) <= 130 && ((c >> 8) & 255) >= 125 && ((c >> 8) & 255) <= 129);
}

static void test_composite_keeps_sky_where_no_world() {
    Clear(0xFF00FF00);                         // the sky, drawn before the world
    rd::DebugFillWorld(0x00000000, 1.0f);      // no world pixels
    CHECK(rd::CompositeWorld());
    CHECK(Pixel(30, 30) == 0xFF00FF00);
    rd::DrawState s = Flat();
    s.zEnable = 1; s.zWrite = 1; s.zFunc = 4;
    FullQuad(s, 0xFF0000FF, 0.99f);            // depth stayed 1: anything is in front
    CHECK(Pixel(30, 30) == 0xFF0000FF);
}

// Fake link: g2render's part is played by FakeRender (fills the world targets, signals the fence, reports).
static ControlBlock g_fc;
static FramePacket g_fp[3];
static int g_sent = 0;
static bool g_ackNow = true;
static uint32_t g_reportWorld = 0;
static bool g_signalNow = true;   // false: g2render acks but its fence signal does not arrive (lost device, ...)
static bool FAlive() { return true; }
static ControlBlock* FControl() { return &g_fc; }
static FramePacket* FNext() { uint32_t n = g_fc.frameSeq + 1; FramePacket* p = &g_fp[n % 3]; p->frameSeq = n; return p; }
static void FSend() { ++g_fc.frameSeq; ++g_sent; }
static void FakeRender() {
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    rd::DebugFillWorld(0xFFFF0000, 0.5f);
    if (g_signalNow) rd::DebugSignalWorldFence(p.fenceSignal);
    g_fc.rendererWorldSeq = g_reportWorld;
    g_fc.rendererFrameDone = g_fc.frameSeq;
}
static int g_waits = 0;
static DWORD g_waitedFor = 0;
static bool FWaitAck(DWORD ms) { ++g_waits; g_waitedFor = ms; if (!g_ackNow) return false; FakeRender(); return true; }
static const WorldLinkOps kFakeOps = {FAlive, FControl, FNext, FSend, FWaitAck};

static bool g_betweenNow = true;
static uint32_t g_betweenMade = 1;
static int g_betweens = 0;
static void FSendBetween() { ++g_fc.betweenSeq; ++g_betweens; }
static bool FWaitBetween(DWORD) {
    if (!g_betweenNow) return false;
    rd::DebugSignalWorldFence(g_fc.betweenSignal);
    g_fc.betweenMade = g_betweenMade;
    g_fc.betweenDone = g_fc.betweenSeq;
    return true;
}
static const WorldLinkOps kFakeBetweenOps = {FAlive, FControl, FNext, FSend, FWaitAck, nullptr, nullptr, nullptr, nullptr, FSendBetween, FWaitBetween};
static WorldDrawInfo WorldDraw(uint32_t fvf = 0x142, bool blend = false) {
    WorldDrawInfo d = {};
    d.fvf = fvf; d.blend = blend; d.inBsp = true;
    Identity(d.worldView); Identity(d.proj);
    d.viewport[2] = W; d.viewport[3] = H; d.viewport[5] = 1;
    return d;
}
static const int kPatient = 1000;   // ms: for tests of what is drawn, on a graphics card that may be busy with something else
static void ResetFake(uint32_t worldSeq, uint32_t report) {
    memset(&g_fc, 0, sizeof(g_fc));
    memset(g_fp, 0, sizeof(g_fp));
    g_fc.worldSeq = worldSeq;
    g_reportWorld = report;
    g_sent = 0;
    g_ackNow = true;
    g_signalNow = true;
    WorldFrameInstall(&kFakeOps, 20);
}
static bool PlainFrame() {   // an ordinary composited frame
    WorldFrameBspBegin();
    const bool composited = WorldFrameOnDraw(WorldDraw());
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    return composited;
}
// Frame generation
static void BetweenFake() {
    ResetFake(7, 7);
    g_betweens = 0; g_betweenNow = true;
    WorldFrameInstall(&kFakeBetweenOps, kPatient);
    WorldFrameSetFrameGen(1);
    g_fc.upscalers = 4;        // DLSS frame generation
    g_betweenMade = 1;
}
static bool WorldOnly() {      // a composited frame up to its present
    WorldFrameBspBegin();
    const bool composited = WorldFrameOnDraw(WorldDraw());
    WorldFrameBspEnd();
    return composited;
}
static void test_between_frame_is_asked_for_with_the_text_in_it() {
    BetweenFake();
    Clear(0xFF000000);
    CHECK(WorldOnly());
    CHECK(g_fp[1].frameGen == 1);
    rd::DrawState s = Flat();
    FullQuad(s, 0xFF102030, 0.1f);                // "text", over the world
    const uint64_t ready = WorldFrameBetween();
    CHECK(ready != 0 && g_betweens == 1 && g_fc.betweenMode == 1);
    CHECK(ready == g_fc.betweenSignal && g_fc.betweenSignal == g_fc.betweenWait + 1);
    std::vector<uint32_t> px;
    CHECK(rd::ReadWorldFinal(px) && px.size() == (size_t)W * H && (px[W * 30 + 30] & 0xFFFFFF) == 0x102030);
    rd::PresentWithBetween(ready);
    WorldFrameOnPresent();
    // the next packet follows on: a fence value that went back would let g2render draw into a picture still in use, or wait for ever
    CHECK(WorldOnly());
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    CHECK(p.fenceWait == ready && p.fenceSignal == ready + 1);
    CHECK(WorldFrameBetween() > ready + 1);
    WorldFrameSetFrameGen(0);
    rd::Present();
}
static void test_no_between_frame_in_menus() {   // nor for frames the game drew itself, nor without the libraries
    BetweenFake();
    CHECK(WorldOnly());
    CHECK(WorldFrameBetween() != 0);
    rd::Present(); WorldFrameOnPresent();
    CHECK(WorldFrameBetween() == 0);             // no world in this frame
    rd::Present(); WorldFrameOnPresent();
    WorldFrameForceStreamOnce();
    CHECK(!WorldOnly());
    CHECK(WorldFrameBetween() == 0);
    rd::Present(); WorldFrameOnPresent();
    g_betweenMade = 0;                        // a cut: asked for, but there is none
    CHECK(WorldOnly());
    CHECK(WorldFrameBetween() == 0 && g_betweens == 2);
    rd::Present(); WorldFrameOnPresent();
    g_fc.upscalers = 3;
    CHECK(WorldOnly());
    CHECK(g_fp[g_fc.frameSeq % 3].frameGen == 0);
    CHECK(WorldFrameBetween() == 0 && g_betweens == 2);
    rd::Present(); WorldFrameOnPresent();
    WorldFrameSetFrameGen(0);
}
static void test_late_between_frame_is_waited_for() {
    BetweenFake();
    CHECK(WorldOnly());
    g_betweenNow = false;
    CHECK(WorldFrameBetween() == 0);             // no answer: this frame alone
    const uint64_t signal = g_fc.betweenSignal;
    rd::Present(); WorldFrameOnPresent();
    CHECK(!WorldOnly());                         // g2render may still read the picture
    rd::Present(); WorldFrameOnPresent();
    g_fc.betweenDone = g_fc.betweenSeq;
    rd::DebugSignalWorldFence(signal);
    CHECK(WorldOnly());
    CHECK(g_fp[g_fc.frameSeq % 3].fenceWait > signal);
    rd::Present(); WorldFrameOnPresent();
    WorldFrameSetFrameGen(0);
}
static void test_both_pictures_are_shown() {
    BetweenFake();
    rd::Present();
    rd::PacingStats(true);
    for (int i = 0; i < 6; ++i) {
        CHECK(WorldOnly());
        const uint64_t ready = WorldFrameBetween();
        CHECK(ready != 0);
        rd::PresentWithBetween(ready);
        WorldFrameOnPresent();
        Sleep(16);
    }
    rd::Present();                               // waits for the last real picture
    const rd::PaceStats s = rd::PacingStats(true);
    printf("  %u between, %u real, %u late\n", s.betweens, s.reals, s.late);
    CHECK(s.betweens == 6 && s.reals == 6 && s.late == 0);
    WorldFrameSetFrameGen(0);
}
static void test_pacing() {   // even gaps, with frames of 15 to 18 ms
    FramePace pace;
    double t = 1000, shown = 0, worst = 0, real = 0;
    for (int i = 0; i < 200; ++i) {
        t = (t + 15 + (i * 7 % 4) > real ? t + 15 + (i * 7 % 4) : real);
        if (shown && i > 20) worst = fmax(worst, fabs(t - shown - 8.25) / 8.25);
        real = pace.RealAt(t);
        if (i > 20) worst = fmax(worst, fabs(real - t - 8.25) / 8.25);
        shown = real;
    }
    printf("  worst gap %.0f %% off\n", worst * 100);
    CHECK(worst < 0.2);
    CHECK(pace.RealAt(t + 5000) - (t + 5000) < 12);   // after a pause (loading) no long wait
}
static int LogCount(const char* needle) {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%sgothic_d3d12.log", ModuleDir());
    FILE* f = _wfsopen(path, L"rb", 0x40);
    if (!f) return -1;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    fclose(f);
    int c = 0;
    for (size_t at = all.find(needle); at != std::string::npos; at = all.find(needle, at + 1)) ++c;
    return c;
}

// Final review: a second zCBspTree rendered in the frame (not the published world) must neither send a packet nor
// have its draws dropped.
static void test_unpublished_tree_does_not_composite() {
    ResetFake(7, 7);
    Clear(0xFF000000);
    WorldFrameBspBegin(false);
    CHECK(!WorldFrameOnDraw(WorldDraw()));
    CHECK(g_sent == 0);
    WorldFrameBspEnd();
    CHECK(!WorldFrameLastComposited());
}

// Phase 1F: the packet carries the [Look] settings (filmic tone curve on by default, exposure 1).
static void test_upscaler_named_in_the_ini() {
    CHECK(UpscaleFromNames("off", "quality", 0) == 0);
    CHECK(UpscaleFromNames("dlss", "native", 0) == G2Upscale(1, 0, 0));
    CHECK(UpscaleFromNames("FSR", "Balanced", 0) == G2Upscale(2, 2, 0));
    CHECK(UpscaleFromNames("dlss", "performance", 13) == G2Upscale(1, 3, 13));
    CHECK(UpscaleFromNames("auto", "ultra", 0) == G2Upscale(3, 4, 0));
    CHECK(UpscaleFromNames("nonsense", "nonsense", 0) == G2Upscale(3, 0, 0));   // the defaults
}
static uint32_t SentUpscale(uint32_t wanted, uint32_t available) {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeOps, kPatient);
    WorldFrameSetUpscale(wanted);
    g_fc.upscalers = available;
    CHECK(PlainFrame());
    WorldFrameSetUpscale(0);
    return g_fp[g_fc.frameSeq % 3].upscale;
}
static void test_automatic_upscaler_is_the_best_there_is() {
    CHECK(SentUpscale(G2Upscale(3, 1, 13), 3) == G2Upscale(1, 1, 13));
    CHECK(SentUpscale(G2Upscale(3, 1, 13), 2) == G2Upscale(2, 1, 13));
    CHECK(SentUpscale(G2Upscale(3, 0, 0), 0) == 0);
    CHECK(SentUpscale(G2Upscale(3, 2, 0), 0) == 0);                   // neither: the plain picture at full size
    CHECK(SentUpscale(G2Upscale(2, 2, 0), 3) == G2Upscale(2, 2, 0));  // named: that one
}
static void test_rays_only_where_the_card_can() {
    for (uint32_t have : {0u, 16u}) for (int on = 0; on < 2; ++on) {
        ResetFake(7, 7);
        WorldFrameInstall(&kFakeOps, kPatient);
        WorldFrameSetRays(on != 0);
        g_fc.upscalers = have;
        CHECK(PlainFrame());
        CHECK(g_fp[g_fc.frameSeq % 3].rays == (on && have ? 1u : 0u));
    }
    WorldFrameSetRays(false);
}
static void test_packet_carries_high_detail() {
    for (int on = 0; on < 2; ++on) {
        ResetFake(7, 7);
        WorldFrameInstall(&kFakeOps, kPatient);
        WorldFrameSetHighDetail(on != 0);
        CHECK(PlainFrame());
        CHECK(g_fp[g_fc.frameSeq % 3].highDetail == (uint32_t)on);
    }
    WorldFrameSetHighDetail(false);
}
static void test_packet_carries_look() {
    ResetFake(7, 7);
    Clear(0xFF000000);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    const FramePacket& a = g_fp[g_fc.frameSeq % 3];
    CHECK(a.look == 1 && a.exposure == 1.0f);
    WorldFrameOnPresent();
    WorldFrameSetLook(false, 1.5f);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    const FramePacket& b = g_fp[g_fc.frameSeq % 3];
    CHECK(b.look == 0 && b.exposure == 1.5f);
    WorldFrameOnPresent();
    WorldFrameSetLook(true, 1.0f);
}


static std::vector<uint8_t> g_modelSlots[3];
static uint8_t* FModelSlot(uint32_t seq) {
    std::vector<uint8_t>& s = g_modelSlots[seq % 3];
    if (s.empty()) s.resize((size_t)G2ModelSlotBytes());
    return s.data();
}
static const WorldLinkOps kFakeModelOps = {FAlive, FControl, FNext, FSend, FWaitAck, nullptr, FModelSlot};
static void test_packet_carries_models() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    static uint8_t model;
    ModelMeshSet set = {};
    set.skin[0] = 5; set.skinCount = 1;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    CHECK(ModelFrameRecord(&model, set, w, node, 1, 0, 1));
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    const ModelInstance* in = (const ModelInstance*)g_modelSlots[p.frameSeq % 3].data();
    CHECK(p.modelCount == 1 && in[0].modelId == (uint32_t)(uintptr_t)&model && in[0].world[12] == 3);
    CHECK(ModelFrameCovered(&model));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEndFrame(10);
    WorldFrameForceStreamOnce();                          // a stream frame: g2render's models are not on screen
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));
    CHECK(!ModelFrameCovered(&model));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}


static void test_extra_morph_positions_reach_the_instance() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    static uint8_t model;
    ModelMeshSet set = {};
    set.skin[0] = 5; set.skinCount = 1;
    set.morph = 9; set.morphNode = 0;
    set.extraMorph[0] = 11; set.extraMorphNode[0] = 1; set.extraMorphCount = 1;
    const float node[24] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    const float head[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, skull[6] = {20, 21, 22, 23, 24, 25};
    CHECK(ModelFrameRecord(&model, set, w, node, 2, 0, 1));
    CHECK(ModelFrameMorphPositions(&model, head, 4) == 4);
    CHECK(ModelFrameMorphPositions(&model, skull, 2, 1) == 2);
    CHECK(ModelFrameMorphPositions(&model, skull, 2, 2) == 0);   // there is no second extra morph
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    const uint8_t* slot = g_modelSlots[p.frameSeq % 3].data();
    const ModelInstance* in = (const ModelInstance*)slot;
    const float* morph = (const float*)(slot + (size_t)kG2MaxModels * sizeof(ModelInstance) + (size_t)kG2MaxNodes * 48);
    CHECK(p.modelCount == 1 && in[0].extraMorphCount == 1);
    CHECK(in[0].extraMorph[0][0] == 11 && in[0].extraMorph[0][1] == 1 && in[0].extraMorph[0][3] == 2);
    CHECK(morph[3 * in[0].extraMorph[0][2]] == 20.0f && morph[3 * in[0].extraMorph[0][2] + 5] == 25.0f);
    CHECK(morph[3 * in[0].firstMorphVert + 4] == 5.0f);           // the head's positions are untouched
    CHECK(ModelFrameCoversPart(&model, (const void*)(uintptr_t)11));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}
static void test_morph_positions_reach_the_instance() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    static uint8_t model;
    ModelMeshSet set = {};
    set.skin[0] = 5; set.skinCount = 1;
    set.morph = 9; set.morphNode = 0;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    const float pos[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    CHECK(ModelFrameRecord(&model, set, w, node, 1, 0, 1));
    CHECK(ModelFrameMorphPositions(&model, pos, 4) == 4);
    static uint8_t notRecorded;
    CHECK(ModelFrameMorphPositions(&notRecorded, pos, 4) == 0);
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    const uint8_t* slot = g_modelSlots[p.frameSeq % 3].data();
    const ModelInstance* in = (const ModelInstance*)slot;
    const float* morph = (const float*)(slot + (size_t)kG2MaxModels * sizeof(ModelInstance) + (size_t)kG2MaxNodes * 48);
    CHECK(p.modelCount == 1 && in[0].morph == 9 && in[0].morphVertCount == 4);
    CHECK(morph[3 * in[0].firstMorphVert + 4] == 5.0f);
    CHECK(ModelFrameCoversPart(&model, (const void*)(uintptr_t)9));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}

static void test_morph_budget_overflow_leaves_head_to_stream() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    static uint8_t big, small;
    ModelMeshSet set = {};
    set.skin[0] = 5; set.skinCount = 1;
    set.morph = 9;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    std::vector<float> many(3 * (size_t)(kG2MaxMorphVerts - 2), 1.0f);
    CHECK(ModelFrameRecord(&big, set, w, node, 1, 0, 1));
    CHECK(ModelFrameMorphPositions(&big, many.data(), kG2MaxMorphVerts - 2) == kG2MaxMorphVerts - 2);
    set.morph = 11;
    CHECK(ModelFrameRecord(&small, set, w, node, 1, 0, 1));
    CHECK(ModelFrameMorphPositions(&small, many.data(), 4) == 4);
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    const ModelInstance* in = (const ModelInstance*)g_modelSlots[p.frameSeq % 3].data();
    CHECK(p.modelCount == 2 && in[0].morph == 9 && in[1].morph == 0 && in[1].morphVertCount == 0);
    CHECK(ModelFrameCovered(&small) && ModelFrameCoversPart(&small, (const void*)(uintptr_t)5));
    CHECK(!ModelFrameCoversPart(&small, (const void*)(uintptr_t)11));   // its head stays with the game
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}

static void test_world_frame_composites_and_drops() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeOps, kPatient);
    Clear(0xFF000000);
    WorldFrameBspBegin();
    const ULONGLONG t0 = GetTickCount64();
    bool first = WorldFrameOnDraw(WorldDraw());           // first world draw: packet, ack, composite; dropped
    if (!first && rd::WorldFenceCompleted() == UINT64_MAX) {   // the g2render of an earlier test took the fence along just now
        printf("  fence lost: once more\n");
        WorldFrameBspEnd();
        WorldFrameOnPresent();
        ResetFake(7, 7);
        WorldFrameInstall(&kFakeOps, kPatient);
        Clear(0xFF000000);
        WorldFrameBspBegin();
        first = WorldFrameOnDraw(WorldDraw());
    }
    if (!first) printf("  refused after %llu ms: %d packets, %d waits, signal %llu, fence at %llu\n", GetTickCount64() - t0, g_sent, g_waits, (unsigned long long)g_fp[1].fenceSignal, (unsigned long long)rd::WorldFenceCompleted());
    CHECK(first);
    CHECK(g_sent == 1);
    CHECK(g_fc.gen != 0 && g_fc.rtW == W && g_fc.rtH == H && g_fc.adapterLuidLo == (uint32_t)rd::AdapterLuid());
    const FramePacket& p = g_fp[1];
    CHECK(p.worldSeq == 7 && p.fenceWait > 0 && p.fenceSignal == p.fenceWait + 1);
    CHECK(p.viewport[2] == W && p.view[0] == 1.0f && p.proj[15] == 1.0f);
    CHECK(WorldFrameOnDraw(WorldDraw(0x242)));            // lightmapped world: dropped, no new packet
    CHECK(g_sent == 1);
    CHECK(!WorldFrameOnDraw(WorldDraw(0x142, true)));     // blended (water): the stream draws it
    WorldDrawInfo onePlusZero = WorldDraw(0x142, true);   // blending on with ONE/ZERO (alpha-tested foliage): no blend,
    onePlusZero.srcBlend = 2; onePlusZero.dstBlend = 1;   // so g2render's copy covers it - the stream must not draw it again
    CHECK(WorldFrameOnDraw(onePlusZero));
    CHECK(!WorldFrameOnDraw(WorldDraw(0x112)));           // vob
    WorldDrawInfo outside = WorldDraw();
    outside.inBsp = false;
    CHECK(!WorldFrameOnDraw(outside));
    WorldFrameBspEnd();
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    CHECK(WorldFrameComposites() == 1);
    WorldFrameOnPresent();
}

// Ctrl+Shift+F12 pairs: the snapshot frame is the engine's, the next one is forced to the stream (same camera).
static void test_force_stream_frame_for_paired_snapshot() {
    ResetFake(7, 7);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    CHECK(WorldFrameLastComposited());
    WorldFrameOnPresent();
    WorldFrameForceStreamOnce();
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));                // forced: the stream draws, no packet
    CHECK(g_sent == 1);
    WorldFrameBspEnd();
    CHECK(!WorldFrameLastComposited());
    WorldFrameOnPresent();
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));                 // once only: back to the engine world
    CHECK(g_sent == 2);
    WorldFrameBspEnd();
    WorldFrameOnPresent();
}

// Phase 4A
static void test_vanilla_leaves_every_frame_to_the_game() {
    ResetFake(7, 7);
    CHECK(PlainFrame() && g_sent == 1);
    WorldFrameSetVanilla(true);
    CHECK(WorldFrameVanilla());
    for (int i = 0; i < 2; ++i) {
        CHECK(!PlainFrame());
        CHECK(!WorldFrameLastComposited());
        rd::Present();
    }
    WorldFrameBspBegin();                                 // looking at the sky: no level polygon
    WorldFrameBspEnd();
    CHECK(!WorldFrameLastComposited() && g_sent == 1);
    WorldFrameOnPresent();
    WorldFrameSetVanilla(false);
    CHECK(PlainFrame() && g_sent == 2);
}
static void test_vanilla_with_a_packet_under_way() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeOps, kPatient);
    g_ackNow = false;
    CHECK(!PlainFrame() && g_sent == 1);                  // missed: g2render is still at it
    WorldFrameSetVanilla(true);
    g_ackNow = true;
    CHECK(!PlainFrame());
    FakeRender();                                         // answers while the game draws
    CHECK(!PlainFrame() && g_sent == 1);
    WorldFrameSetVanilla(false);
    CHECK(PlainFrame() && g_sent == 2);
}

// An ack whose fence signal never comes must not hang rd: the frame draws the stream's world, no new packet goes
// out until the signal arrives (fence values never go backwards), and rd's frames keep completing.
// The fence shared with g2render dies with it, and Windows says so late: also after new targets were made (seen as a rare
// failure of test_world_frame_composites_and_drops). One frame is the game's then, not all that follow.
static void test_lost_fence_is_made_anew() {
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeOps, kPatient);
    CHECK(PlainFrame());
    const uint32_t gen = g_fc.gen;
    rd::DebugSignalWorldFence(UINT64_MAX);
    PlainFrame();
    CHECK(PlainFrame());
    CHECK(g_fc.gen > gen);
    CHECK(PlainFrame());
}

// g2render that ended or does not answer is replaced
static LinkHealth g_health = LinkHealth::Fine;
static int g_relaunched = 0;
static bool g_relaunchOk = true;
static bool FAliveNow() { return g_health == LinkHealth::Fine && g_fc.rendererState == 1; }
static LinkHealth FHealth() { return g_health; }
static bool FRelaunch() {
    ++g_relaunched;
    if (!g_relaunchOk) return false;
    g_health = LinkHealth::Fine;
    g_fc.worldSeq = 7;                                    // published again by the game's next look at the level
    g_fc.rendererFrameDone = g_fc.frameSeq;
    return true;
}
static const WorldLinkOps kFakeMortalOps = {FAliveNow, FControl, FNext, FSend, FWaitAck, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, FHealth, FRelaunch};
static void MortalFake() {
    ResetFake(7, 7);
    g_health = LinkHealth::Fine; g_relaunched = 0; g_relaunchOk = true; g_fc.rendererState = 1;
    WorldFrameInstall(&kFakeMortalOps, kPatient);
}
static void test_ended_g2render_is_replaced_at_once() {
    MortalFake();
    CHECK(PlainFrame() && g_relaunched == 0);
    const uint32_t gen = g_fc.gen;
    TextureFeedReset();
    TextureFeedTrack(0x1001);
    g_health = LinkHealth::Ended;
    CHECK(!PlainFrame());                                 // the game draws this one
    CHECK(g_relaunched == 1);                             // and a new one is on its way before the next
    CHECK(TextureFeedTrackedCount() == 0);                // it knows no texture yet
    CHECK(PlainFrame());
    CHECK(g_fc.gen > gen && g_relaunched == 1);
}
static void test_ended_with_a_packet_under_way() {
    MortalFake();
    CHECK(PlainFrame());
    g_ackNow = false;
    CHECK(!PlainFrame());                                 // sent, and never answered
    g_health = LinkHealth::Ended;
    CHECK(!PlainFrame() && g_relaunched == 1);
    g_ackNow = true;
    CHECK(PlainFrame());
}
static void test_silent_g2render_is_replaced() {
    MortalFake();
    WorldFrameSetPatience(50);
    CHECK(PlainFrame());
    g_ackNow = false;
    CHECK(!PlainFrame() && g_relaunched == 0);
    Sleep(80);
    PlainFrame();
    CHECK(g_relaunched == 1);
    g_ackNow = true;
    CHECK(PlainFrame());
    g_signalNow = false;                                  // answers, but its graphics work never ends
    WorldFrameInstall(&kFakeMortalOps, 20);
    CHECK(!PlainFrame());
    Sleep(80);
    PlainFrame();
    CHECK(g_relaunched == 2);
    g_signalNow = true;
    WorldFrameSetPatience(20000);
}
static void test_g2render_gets_longer_for_its_first_frame() {   // device, DLSS and the level: a slow PC may need more than the usual patience
    MortalFake();
    WorldFrameSetPatience(50, 400);
    g_ackNow = false;
    CHECK(!PlainFrame());
    for (int i = 0; i < 5; ++i) { Sleep(30); PlainFrame(); }
    CHECK(g_relaunched == 0);
    for (int i = 0; i < 20; ++i) { Sleep(30); PlainFrame(); }
    CHECK(g_relaunched == 1);
    MortalFake();
    g_fc.rendererState = 0;                               // stuck before it ever said it runs: silent too
    WorldFrameSetPatience(50, 200);
    for (int i = 0; i < 12; ++i) { g_ackNow = false; Sleep(30); PlainFrame(); }
    CHECK(g_relaunched >= 1);
    g_ackNow = true;
    WorldFrameSetPatience(20000);
}
static void test_new_g2render_that_does_not_start() {
    MortalFake();
    CHECK(PlainFrame());
    WorldFrameSetReviveClock(1);
    g_health = LinkHealth::Ended;
    g_relaunchOk = false;
    CHECK(!PlainFrame() && g_relaunched == 1);
    Sleep(10);
    CHECK(!PlainFrame());
    Sleep(10);
    g_relaunchOk = true;
    PlainFrame();
    CHECK(g_relaunched >= 2);
    CHECK(PlainFrame());                                  // the try that worked
    WorldFrameSetReviveClock(500);
}
static void test_g2render_that_keeps_ending_is_left_alone() {
    MortalFake();
    for (int i = 0; i < 40; ++i) { g_health = LinkHealth::Ended; PlainFrame(); }
    CHECK(g_relaunched == 1);                             // the second waits a while: no process per frame
    WorldFrameSetReviveClock(1);                          // waits of a millisecond
    for (int i = 0; i < 40; ++i) { g_health = LinkHealth::Ended; PlainFrame(); Sleep(40); }
    CHECK(g_relaunched == 6);                             // then it is given up
    WorldFrameSetReviveClock(500);
    MortalFake();
    g_health = LinkHealth::Refused;
    PlainFrame(); PlainFrame();
    CHECK(g_relaunched == 0);                             // another version of the file: a new one says the same
}

static void test_missing_fence_signal_does_not_hang() {
    ResetFake(7, 7);
    g_signalNow = false;
    const DWORD t0 = GetTickCount();
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    Pixel(0, 0);                                           // a CPU wait on rd's queue: forever if it is stalled
    CHECK(GetTickCount() - t0 < 2000);
    CHECK(g_sent == 1);
    CHECK(LogCount("fence signal did not arrive") == 1);
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));                // still waiting for that signal: no new packet
    CHECK(g_sent == 1);
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    rd::DebugSignalWorldFence(g_fp[g_fc.frameSeq % 3].fenceSignal);   // the late signal lands
    g_signalNow = true;
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));                 // composites again
    CHECK(g_sent == 2);
    const FramePacket& p = g_fp[g_fc.frameSeq % 3];
    CHECK(p.fenceWait > g_fp[(g_fc.frameSeq - 1) % 3].fenceSignal - 1 && p.fenceSignal == p.fenceWait + 1);
    WorldFrameBspEnd();
    WorldFrameOnPresent();
}

static void test_no_composite_without_current_world() {
    ResetFake(8, 7);   // the renderer still has world 7
    Clear(0xFF000000);
    const uint32_t before = WorldFrameComposites();
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));
    CHECK(!WorldFrameOnDraw(WorldDraw()));                // the stream keeps drawing the world all frame
    WorldFrameBspEnd();
    CHECK(WorldFrameComposites() == before);
    CHECK(Pixel(30, 30) == 0xFF000000);
    ResetFake(0, 0);   // no world published at all: nothing is sent
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    CHECK(g_sent == 0);
    WorldFrameOnPresent();
}

// A frame that takes long is better than the game's own picture in its place: after loading many take 30 ms. Ultra gets more yet.
static void test_a_long_frame_is_waited_for() {
    WorldFrameInstall(&kFakeOps, 20);
    for (uint32_t q : {(uint32_t)RAYS_OFF, (uint32_t)RAYS_HIGH, (uint32_t)RAYS_VERY_HIGH, (uint32_t)RAYS_ULTRA}) {
        ResetFake(7, 7);
        WorldFrameSetRays(q);
        PlainFrame();                                     // the level's first is another matter
        WorldFrameBspBegin();
        WorldFrameOnDraw(WorldDraw());
        CHECK(g_waitedFor == 1000u);
        WorldFrameBspEnd();
        WorldFrameOnPresent();
    }
    WorldFrameSetRays(RAYS_OFF);
    ResetFake(7, 7);
    WorldFrameInstall(&kFakeOps, 1500);                   // who sets more gets more
    PlainFrame();
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    CHECK(g_waitedFor == 1500);
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    WorldFrameInstall(nullptr, 0);
}
// After loading, the game's own picture must not show up while g2render still loads: the first frame of a level waits.
static void test_first_frame_of_a_level_waits_for_it() {
    ResetFake(7, 7);
    WorldFrameSetLevelPatience(30000);
    CHECK(PlainFrame());
    CHECK(g_waitedFor == 30000);
    CHECK(PlainFrame());
    CHECK(g_waitedFor == 1000);                            // an ordinary one again
    g_ackNow = false;
    CHECK(!PlainFrame());                                  // a packet is under way when the next level comes
    g_ackNow = true;
    g_fc.worldSeq = g_reportWorld = 8;
    CHECK(PlainFrame());                                   // waited for as well: no picture of the game's in between
    CHECK(g_waitedFor == 30000);
    g_ackNow = false;                                      // one that never answers is waited for only once
    g_fc.worldSeq = g_reportWorld = 9;
    CHECK(!PlainFrame() && g_waitedFor == 30000);
    const int waits = g_waits;
    CHECK(!PlainFrame() && g_waits == waits + 1 && g_waitedFor == 1000);
    WorldFrameSetLevelPatience(20);
    WorldFrameInstall(nullptr, 0);
}
// The first pictures of a level lack textures and far trees: they are drawn, but not shown, until nothing new comes.
static void test_unfinished_pictures_are_not_shown() {
    ResetFake(7, 7);
    CHECK(!WorldFrameHoldPicture(0, 0));                   // in the menu
    CHECK(PlainFrame());
    double t = 1000;
    uint64_t sent = 0;
    for (int i = 0; i < 20; ++i) { CHECK(WorldFrameHoldPicture(t += 30, sent += 64)); CHECK(PlainFrame()); }
    int quiet = 0;
    while (quiet < 60 && WorldFrameHoldPicture(t += 30, sent)) { ++quiet; PlainFrame(); }
    printf("  shown after %d quiet frames\n", quiet);
    CHECK(quiet >= 4 && quiet <= 12);
    for (int i = 0; i < 5; ++i) { PlainFrame(); CHECK(!WorldFrameHoldPicture(t += 30, sent += 64)); }   // later ones are just shown
    g_fc.worldSeq = g_reportWorld = 8;
    CHECK(PlainFrame());
    int held = 0;
    while (held < 1000 && WorldFrameHoldPicture(t += 30, sent += 64)) ++held;       // something new all the time: not for ever
    CHECK(held * 30 >= 2000 && held * 30 <= 4000);
    g_fc.worldSeq = g_reportWorld = 9;
    CHECK(PlainFrame() && WorldFrameHoldPicture(t += 30, sent));
    WorldFrameSetVanilla(true);                            // the game draws: nothing to wait for
    CHECK(!WorldFrameHoldPicture(t += 30, sent));
    WorldFrameSetVanilla(false);
    g_reportWorld = 9; g_fc.worldSeq = 10;                 // no picture came: the game's is shown
    CHECK(!PlainFrame() && !WorldFrameHoldPicture(t += 30, sent));
    WorldFrameInstall(nullptr, 0);
}
// A picture between two frames that is late must not cost the next frame.
static void test_late_between_keeps_g2render() {
    BetweenFake();
    CHECK(PlainFrame());
    CHECK(WorldOnly());
    g_betweenNow = false;
    CHECK(WorldFrameBetween() == 0);
    WorldFrameOnPresent();
    std::thread later([s = g_fc.betweenSignal] { Sleep(60); rd::DebugSignalWorldFence(s); });
    CHECK(WorldOnly());                                    // waits those 60 ms
    later.join();
    WorldFrameOnPresent();
    g_betweenNow = true;
    WorldFrameSetFrameGen(0);
    WorldFrameInstall(nullptr, 0);
}
// A new g2render after a crash loads the level while the game goes on: nobody wants to stand still in a fight.
static void test_replaced_g2render_is_not_waited_for() {
    MortalFake();
    CHECK(PlainFrame());
    WorldFrameSetLevelPatience(30000);
    g_health = LinkHealth::Ended;
    PlainFrame();
    g_fc.worldSeq = g_reportWorld = 8;                     // sent again
    PlainFrame();
    CHECK(g_relaunched == 1 && g_waitedFor == 1000);
    WorldFrameSetLevelPatience(20);
    WorldFrameInstall(nullptr, 0);
}
// g2render sets itself up while the game is in its menu: it only needs to know the graphics card.
static void test_graphics_card_is_told_before_any_level() {
    ResetFake(0, 0);
    WorldFrameOnPresent();
    const uint64_t luid = rd::AdapterLuid();
    CHECK(luid && g_fc.adapterLuidLo == (uint32_t)luid && g_fc.adapterLuidHi == (int32_t)(luid >> 32));
    CHECK(g_fc.gen == 0 && g_sent == 0);
    WorldFrameInstall(nullptr, 0);
}
static void test_deadline_miss_uses_stream() {
    ResetFake(9, 9);
    g_ackNow = false;
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));                // missed: stream world this frame
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    CHECK(g_sent == 1);
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw()));                // still busy with the last packet: nothing new is sent
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    CHECK(g_sent == 1);
    CHECK(LogCount("missed the 1000 ms deadline") == 1);
    FakeRender();                                         // the late frame arrives
    g_ackNow = true;
    Clear(0xFF000000);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    CHECK(g_sent == 2);
    CHECK(Pixel(30, 30) == 0xFFFF0000);
    WorldFrameOnPresent();
    WorldFrameInstall(nullptr, 0);   // off
}

// Final review: a g2render that keeps missing must not cost the game the full deadline every other frame. After 3
// misses in a row the stream draws the world for 300 frames without waiting, then g2render gets another chance.
// A wait that timed out must not cut the next one short when its frame arrives after all.
static void test_fence_wait_after_a_late_frame() {
    ResetFake(9, 9);
    CHECK(PlainFrame());                              // the targets and their fence exist
    const uint64_t v = rd::WorldFenceCompleted();
    CHECK(!rd::WaitWorldFence(v + 1, 2));                // late
    rd::DebugSignalWorldFence(v + 1);                    // it arrives
    for (int i = 0; i < 100 && rd::WorldFenceCompleted() < v + 1; ++i) Sleep(1);
    std::thread later([v] { Sleep(30); rd::DebugSignalWorldFence(v + 2); });
    CHECK(rd::WaitWorldFence(v + 2, 500));
    later.join();
    WorldFrameInstall(nullptr, 0);
}
static bool BackoffFrame(bool answers) {   // one frame; g2render's answer comes after the deadline, before the next frame
    WorldFrameBspBegin();
    const bool composited = WorldFrameOnDraw(WorldDraw());
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    if (answers) FakeRender();
    return composited;
}
// Looking straight up: no level polygon is drawn, but the sky must still be ours.
static void test_frame_without_level_draws_composites() {
    ResetFake(11, 11);
    CHECK(PlainFrame());
    const uint32_t before = WorldFrameComposites();
    WorldFrameBspBegin();
    WorldFrameBspEnd();
    CHECK(WorldFrameComposites() == before + 1 && WorldFrameLastComposited());
    WorldFrameOnPresent();
    WorldFrameBspBegin(false);   // an inventory item's own little world: nothing of ours
    WorldFrameBspEnd();
    CHECK(WorldFrameComposites() == before + 1);
    WorldFrameForceStreamOnce();
    WorldFrameBspBegin();
    WorldFrameBspEnd();
    CHECK(WorldFrameComposites() == before + 1);
    WorldFrameOnPresent();
}
static void test_repeated_misses_back_off() {
    ResetFake(9, 9);
    g_ackNow = false;
    for (int i = 0; i < 3; ++i) CHECK(!BackoffFrame(true));
    CHECK(g_sent == 3);
    CHECK(LogCount("backing off") >= 1);
    g_waits = 0;
    for (int i = 0; i < 8; ++i) CHECK(!BackoffFrame(true));   // still sent, to keep g2render going, but never waited for
    CHECK(g_sent == 11 && g_waits == 0);
    g_ackNow = true;
    Clear(0xFF000000);
    int until = 0;
    while (until < 20 && !BackoffFrame(true)) ++until;          // its answers are back before the next frame: used again
    printf("  used again after %d more frames\n", until);
    CHECK(until < 5);
    WorldFrameInstall(nullptr, 0);   // off
}
// The game alone may draw a frame faster than g2render: answers within the deadline count, however many frames pass meanwhile.
static void test_back_off_ends_while_the_game_is_faster() {
    ResetFake(9, 9);
    WorldFrameInstall(&kFakeOps, 400);                          // far longer than these frames take
    g_ackNow = false;
    for (int i = 0; i < 3; ++i) CHECK(!BackoffFrame(true));
    int rounds = 0;
    const int before = LogCount("answers in time again");
    for (; rounds < 30; ++rounds) {
        BackoffFrame(false);
        const int sent = g_sent;
        BackoffFrame(false);                                     // still busy
        CHECK(g_sent == sent);
        FakeRender();
        if (LogCount("answers in time again") > before) break;
    }
    printf("  back after %d rounds\n", rounds);
    CHECK(rounds < 20);
    WorldFrameInstall(nullptr, 0);
}
// A renderer that stays silent is not sent more; one that is always just too late is tried less and less often.
static void test_back_off_silent_or_always_late() {
    ResetFake(9, 9);
    g_ackNow = false;
    for (int i = 0; i < 3; ++i) BackoffFrame(true);
    BackoffFrame(false);
    g_waits = 0;
    for (int i = 0; i < 300; ++i) CHECK(!BackoffFrame(false));
    CHECK(g_sent == 4 && g_waits == 0);
    FakeRender();
    g_waits = 0;
    for (int i = 0; i < 1000; ++i) BackoffFrame(true);
    printf("  %d waits in 1000 frames\n", g_waits);
    CHECK(g_waits >= 3 && g_waits <= 30);
    WorldFrameInstall(nullptr, 0);
}

// ---- Phase 1C Task 5: the stream's copies of g2render's vobs
// A static-mesh visual (one submesh, one triangle) whose material's texture has the surface g_surfA, and vobs.
static bool VobSceneReader(void*, TexRecord* r, std::vector<uint8_t>* bytes) {   // any 2x2 pixels
    r->w = 2; r->h = 2; r->levels = 1; r->fmt = G2TEX_BGRA8;
    bytes->assign(16, 0x80);
    return true;
}
struct VobScene {
    alignas(4) uint8_t proto[0x100] = {}, sub[0x58] = {}, mat[0x100] = {}, tex[0x100] = {};
    float pos[3][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    uint16_t tri[3] = {0, 1, 2};
    alignas(4) uint8_t wedge[3][24] = {};
    char name[8] = "ROCK";
    alignas(4) uint8_t vob[0x120] = {}, other[0x120] = {}, npc[0x120] = {};
    int surfA = 0, surfB = 0;   // stand-ins for the bound IDirectDrawSurface7*
    std::vector<uint8_t> ring = std::vector<uint8_t>(sizeof(TexRingHeader) + 4096);
    std::vector<uint8_t> texRing = std::vector<uint8_t>(sizeof(TexRingHeader) + 4096);
    static void put(uint8_t* b, size_t off, const void* p) { const uint32_t v = (uint32_t)(uintptr_t)p; memcpy(b + off, &v, 4); }
    static void put32(uint8_t* b, size_t off, uint32_t v) { memcpy(b + off, &v, 4); }
    VobScene() {
        put(proto, 0x34, pos); put32(proto, 0x38, 3); put(proto, 0xA4, sub); put32(proto, 0xA8, 1);
        put(sub, 0x00, mat); put(sub, 0x04, tri); put32(sub, 0x08, 1); put(sub, 0x0C, wedge); put32(sub, 0x10, 3);
        for (uint16_t i = 0; i < 3; ++i) memcpy(wedge[i] + 20, &i, 2);
        put(mat, 0x18, name); put32(mat, 0x1C, 4);           // zSTRING name at +0x10 (chars +8, length +12)
        put(mat, 0x34, tex); put32(mat, 0x38, 0xFFFFFFFF);   // an opaque colour
        put(tex, 0xD4, &surfA);                              // zCTexture -> surface
        put(vob, 0xC8, proto); put(other, 0xC8, proto);      // zCVob::visual
        put32(npc, 0xC8, 0x12345678);                        // a model: the mesh is only something it holds
        G2TexRingInit(ring.data(), ring.size());
        G2TexRingInit(texRing.data(), texRing.size());
        TextureFeedReset();
        TextureFeedSetReader(&VobSceneReader);
        MeshFeedReset(11);
        MeshFeedRequest(proto);
        MeshFeedFlushTo(ring.data());
        TextureFeedFlushTo(texRing.data());                  // the texture reached g2render too
        VobFrameReset();
    }
    VobDraw Draw(const void* v) const { VobDraw d = {}; d.vob = v; d.visual = proto; d.worldPass = true; Identity(d.world); d.world[14] = 50; return d; }
};
// ---- Phase 1D Task 6: the stream's copies of g2render's models
// One covered model whose soft skin is the scene's mesh (texture surface surfA). The engine's body draws carry no
// mesh marker (its soft skins do not render through the hooked vtable slot), so a draw is matched by its bound surface.
static uint8_t g_coverModel;
static void CoverOneModel(VobScene& sc, bool engineSource) {
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(engineSource);
    ModelMeshSet set = {};
    set.skin[0] = (uint32_t)(uintptr_t)sc.proto; set.skinCount = 1;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    ModelFrameRecord(&g_coverModel, set, w, node, 1, 0, 1);
    ModelFrameEndFrame(0);
}
static void test_model_draws_dropped_when_composited() {
    VobScene sc;
    CoverOneModel(sc, true);
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));   // before the world draw: nothing composited yet
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameModelDrawStats(true);                                      // reset the counters
    CHECK(WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));    // g2render drew it into this frame: the stream must not
    static uint8_t other;
    CHECK(!WorldFrameDropModelDraw(&other, &sc.surfA, false));          // a model g2render does not have this frame
    {
        const ModelDrawStats st = WorldFrameModelDrawStats(false);       // composited-frame model draws: 1 dropped, 1 kept
        CHECK(st.dropped == 1);
        CHECK(st.kept == 1);
    }
    CHECK(!WorldFrameDropModelDraw(nullptr, &sc.surfA, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    CoverOneModel(sc, false);                                 // [Models] Source=stream: every model stays on the stream
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    WorldFrameInstall(nullptr, 0);
}
static void test_covered_model_marked_when_recording_fails() {
    // final review 1: a model g2render drew from last frame's record keeps its draws dropped even if this frame's
    // record fails (armour queued, nodes unreadable) - otherwise its body is drawn by both for a frame
    VobScene sc;
    CoverOneModel(sc, true);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));                    // the packet is committed: g2render draws it
    static uint8_t other;
    CHECK(ModelFrameShouldMark(&g_coverModel, false));
    CHECK(ModelFrameShouldMark(&other, true));
    CHECK(!ModelFrameShouldMark(&other, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}
static void test_model_in_other_world_not_dropped() {
    VobScene sc;
    CoverOneModel(sc, true);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    WorldFrameBspEnd();
    WorldFrameBspBegin(false);                               // an inventory or preview world's pass
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}
static void test_blended_model_submesh_kept() {
    VobScene sc;
    CoverOneModel(sc, true);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, true));    // see-through parts (hair, effects) stay on the stream
    CHECK(WorldFrameDropModelShine(&g_coverModel) && !WorldFrameDropModelShine(&sc));   // reflections: g2render has its own
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}

static void test_head_left_to_stream_keeps_its_swapped_face() {   // else the character has no head
    VobScene sc;
    alignas(4) static uint8_t face[0x100];
    VobScene::put(face, 0xD4, &sc.surfB);
    TextureFeedTrack((uintptr_t)face);
    TextureFeedFlushTo(sc.texRing.data());
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    ModelMeshSet set = {};
    set.skin[0] = 5; set.skinCount = 1;                       // the body: some other mesh
    set.morph = (uint32_t)(uintptr_t)sc.proto;                // the head: no positions this frame, so not in the packet
    set.texRemap[0][0] = (uint32_t)(uintptr_t)sc.tex; set.texRemap[0][1] = (uint32_t)(uintptr_t)face; set.texRemapCount = 1;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    ModelFrameRecord(&g_coverModel, set, w, node, 1, 0, 1);
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(ModelFrameCovers(&g_coverModel));
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfB, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}
static void test_model_swapped_texture_dropped() {   // a body drawn with the NPC's variant texture (surfB) is g2render's too
    VobScene sc;
    alignas(4) static uint8_t tex2[0x100];
    VobScene::put(tex2, 0xD4, &sc.surfB);
    TextureFeedTrack((uintptr_t)tex2);
    TextureFeedFlushTo(sc.texRing.data());
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeModelOps, kPatient);
    ModelFrameReset();
    ModelFrameEnable(true);
    ModelMeshSet set = {};
    set.skin[0] = (uint32_t)(uintptr_t)sc.proto; set.skinCount = 1;
    set.texRemap[0][0] = (uint32_t)(uintptr_t)sc.tex; set.texRemap[0][1] = (uint32_t)(uintptr_t)tex2; set.texRemapCount = 1;
    const float node[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 5, 1};
    ModelFrameRecord(&g_coverModel, set, w, node, 1, 0, 1);
    ModelFrameEndFrame(0);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(WorldFrameDropModelDraw(&g_coverModel, &sc.surfB, false));   // the swapped-in texture
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));  // the prototype's: replaced, so not what g2render drew
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}

static void test_model_part_g2render_lacks_kept() {
    VobScene sc;
    CoverOneModel(sc, true);
    WorldFrameBspBegin();
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, &sc.surfB, false));   // the head's texture: not in g2render's parts, kept
    CHECK(!WorldFrameDropModelDraw(&g_coverModel, nullptr, false));     // no texture bound
    CHECK(WorldFrameDropModelDraw(&g_coverModel, &sc.surfA, false));
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    ModelFrameEnable(false);
    WorldFrameInstall(nullptr, 0);
}

static VobInstance g_slots[3][8];
static VobInstance* FInstanceSlot(uint32_t seq) { return g_slots[seq % 3]; }
static const WorldLinkOps kFakeVobOps = {FAlive, FControl, FNext, FSend, FWaitAck, FInstanceSlot};
// One frame: the world draw (packet, composite), then the vob draws the engine issues; returns the frame's packet.
static const FramePacket& VobFrame(VobScene& sc, std::initializer_list<const void*> vobs) {
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    for (const void* v : vobs) VobFrameNote(sc.Draw(v));
    return g_fp[g_fc.frameSeq % 3];
}
static void EndVobFrame() { WorldFrameBspEnd(); WorldFrameOnPresent(); VobFrameEndFrame(); }

// ---- Phase 1E Task 6: inventory previews replaced by g2render's atlas cell
static PreviewInstance g_pslots[3][kG2MaxPreviews];
static uint8_t* FPreviewSlot(uint32_t seq) { return (uint8_t*)g_pslots[seq % 3]; }
static const WorldLinkOps kFakePreviewOps = {FAlive, FControl, FNext, FSend, FWaitAck, FInstanceSlot, nullptr, FPreviewSlot};
static VobDraw PreviewDraw(VobScene& sc, const void* vob) { VobDraw d = sc.Draw(vob); d.worldPass = false; return d; }
static const float kItemVp[4] = {300, 200, 70, 70};
// One frame: the world draw (packet with last frame's previews, composite), then the previews the engine draws.
static const FramePacket& PreviewFrame() { WorldFrameBspBegin(); WorldFrameOnDraw(WorldDraw()); WorldFrameBspEnd(); return g_fp[g_fc.frameSeq % 3]; }
static void EndPreviewFrame() { WorldFrameOnPresent(); VobFrameEndFrame(); PreviewFrameEndFrame(); }
static void StartPreviews(VobScene& sc, bool on) {
    ResetFake(11, 11);
    WorldFrameInstall(&kFakePreviewOps, kPatient);
    PreviewFrameReset();
    PreviewFrameEnable(on);
}
static void StopPreviews() { PreviewFrameEnable(false); WorldFrameInstall(nullptr, 0); }
static void test_preview_without_rendered_cell_left_to_stream() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    PreviewFrame();
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);   // its second submesh
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == 0);
    EndPreviewFrame();
    StopPreviews();
}
static void test_preview_replaced_after_cell_rendered() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    PreviewFrame();
    PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q);
    EndPreviewFrame();
    const FramePacket& p = PreviewFrame();
    CHECK(p.previewCount == 1);
    const PreviewInstance& pi = g_pslots[p.frameSeq % 3][0];
    CHECK(pi.meshId == (uint32_t)(uintptr_t)sc.proto && pi.cell == 0);
    CHECK(pi.size[0] == 70 && pi.size[1] == 70);
    CHECK(fabsf(pi.objToView[14] - 50) < 1e-6f);                 // the draw's WORLD (object -> item camera)
    const float s = 70.0f / kG2PreviewCell;                       // the 70 px viewport onto the cell's top-left 70 px
    CHECK(fabsf(pi.proj[0] - s) < 1e-6f && fabsf(pi.proj[5] - s) < 1e-6f);
    CHECK(fabsf(pi.proj[12] - (s - 1)) < 1e-6f && fabsf(pi.proj[13] - (1 - s)) < 1e-6f);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Quad);
    CHECK(q.cell == 0 && q.dst[0] == 300 && q.dst[1] == 200 && q.dst[2] == 370 && q.dst[3] == 270);
    CHECK(q.src[0] == 0 && q.src[1] == 0 && q.src[2] == 70 && q.src[3] == 70);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Drop);   // the rest of it
    EndPreviewFrame();
    StopPreviews();
}
static void test_preview_waits_for_its_textures() {   // else g2render's cell shows the item white
    VobScene sc;
    TextureFeedReset();
    TextureFeedTrack((uintptr_t)sc.tex);   // known, but its pixels are not over there yet
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    for (int i = 0; i < 2; ++i) {
        const FramePacket& p = PreviewFrame();
        CHECK(p.previewCount == 0);
        CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);
        EndPreviewFrame();
    }
    TextureFeedFlushTo(sc.texRing.data());
    CHECK(PreviewFrame().previewCount == 1);
    EndPreviewFrame();
    StopPreviews();
}
static void test_preview_larger_than_cell_left_to_stream() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    const float big[4] = {0, 0, 400, 90};
    PreviewQuad q;
    PreviewFrame();
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, big, &q) == PreviewAction::Stream);
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == -1);
    EndPreviewFrame();
    CHECK(PreviewFrame().previewCount == 0);
    EndPreviewFrame();
    StopPreviews();
}
static void test_preview_view_told_from_the_world_by_its_share() {
    CHECK(!PreviewIsWorldView(163, 1920) && !PreviewIsWorldView(435, 5120) && !PreviewIsWorldView(650, 7680));   // the selected item
    CHECK(PreviewIsWorldView(640, 640) && PreviewIsWorldView(1920, 1920) && PreviewIsWorldView(7680, 7680));
}
static void test_preview_world_draw_not_a_preview() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    PreviewFrame();
    CHECK(PreviewFrameNote(sc.Draw(sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);   // drawn in the world pass
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == -1);
    EndPreviewFrame();
    StopPreviews();
}
static void test_preview_cells_freed_when_unused() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    PreviewFrame();
    PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q);
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == 0);
    EndPreviewFrame();
    PreviewFrame(); EndPreviewFrame();                            // absent one frame: kept
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == 0);
    PreviewFrame(); EndPreviewFrame();                            // absent two frames: freed
    CHECK(PreviewFrameCellOf(sc.vob, sc.proto) == -1);
    PreviewFrame();
    PreviewFrameNote(PreviewDraw(sc, sc.other), proj, kItemVp, &q);
    CHECK(PreviewFrameCellOf(sc.other, sc.proto) == 0);           // the freed cell is reused
    EndPreviewFrame();
    StopPreviews();
}
// The selected item: the same vob drawn again in a larger viewport in the same frame - its own cell, its own quad.
static void test_preview_same_item_in_two_viewports() {
    VobScene sc;
    StartPreviews(sc, true);
    float proj[16]; Identity(proj);
    const float big[4] = {1105, 887, 163, 163};
    PreviewQuad q;
    PreviewFrame();
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, big, &q) == PreviewAction::Stream);
    EndPreviewFrame();
    CHECK(PreviewFrame().previewCount == 2);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Quad && q.dst[2] == 370);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, big, &q) == PreviewAction::Quad);
    CHECK(q.dst[0] == 1105 && q.dst[1] == 887 && q.dst[2] == 1268 && q.dst[3] == 1050 && q.src[2] - q.src[0] == 163);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, big, &q) == PreviewAction::Drop);   // its second submesh
    EndPreviewFrame();
    StopPreviews();
}
static void test_previews_stream_switch() {
    VobScene sc;
    StartPreviews(sc, false);
    float proj[16]; Identity(proj);
    PreviewQuad q;
    PreviewFrame();
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);
    EndPreviewFrame();
    CHECK(PreviewFrame().previewCount == 0);
    CHECK(PreviewFrameNote(PreviewDraw(sc, sc.vob), proj, kItemVp, &q) == PreviewAction::Stream);
    EndPreviewFrame();
    StopPreviews();
}

static void test_static_vob_draws_dropped_when_composited() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    VobFrame(sc, {sc.vob});
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));   // first frame: g2render has no instance yet
    EndVobFrame();
    const FramePacket& p = VobFrame(sc, {sc.vob});
    CHECK(p.instanceCount == 1 && g_slots[p.frameSeq % 3][0].meshId == (uint32_t)(uintptr_t)sc.proto);
    CHECK(WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
    CHECK(!WorldFrameDropVobDraw(sc.other, sc.proto, &sc.surfA)); // newly in view: the stream draws it this frame
    EndVobFrame();
    WorldFrameInstall(nullptr, 0);
}

// A fading object (the engine blends its opaque parts with TFACTOR's alpha) is g2render's too, with its opacity.
static void test_fading_vob_sent_with_transparency() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    for (int f = 0; f < 2; ++f) {
        WorldFrameBspBegin();
        WorldFrameOnDraw(WorldDraw());
        VobDraw d = sc.Draw(sc.vob);
        d.blended = true; d.surface = &sc.surfA; d.transparency = 0.25f;
        VobFrameNote(d);
        if (f == 1) {
            const FramePacket& p = g_fp[g_fc.frameSeq % 3];
            CHECK(p.instanceCount == 1 && g_slots[p.frameSeq % 3][0].transparency == 0.25f);
            CHECK(WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
        }
        EndVobFrame();
    }
    WorldFrameInstall(nullptr, 0);
}
// The engine's reflection pass over a shiny object goes with the object g2render drew.
static void test_shine_pass_dropped_with_its_object() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    VobFrame(sc, {sc.vob});
    EndVobFrame();
    VobFrame(sc, {sc.vob});
    CHECK(WorldFrameDropVobShine(sc.vob, sc.proto));
    CHECK(!WorldFrameDropVobShine(sc.other, sc.proto));
    EndVobFrame();
    WorldFrameInstall(nullptr, 0);
}
// A glass part of a solid object: the part's own opacity is in the mesh, the object does not fade.
static void test_glass_part_is_not_a_fade() {
    VobScene sc;
    VobScene::put32(sc.mat, 0x74, 2);                       // alphaFunc BLEND
    VobScene::put32(sc.mat, 0x38, 0x33FFFFFF);
    MeshFeedReset(11);
    MeshFeedRequest(sc.proto);
    MeshFeedFlushTo(sc.ring.data());
    TextureFeedFlushTo(sc.texRing.data());
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    for (int f = 0; f < 2; ++f) {
        WorldFrameBspBegin();
        WorldFrameOnDraw(WorldDraw());
        VobDraw d = sc.Draw(sc.vob);
        d.blended = true; d.surface = &sc.surfA; d.transparency = 0.8f;
        VobFrameNote(d);
        if (f == 1) {
            const FramePacket& p = g_fp[g_fc.frameSeq % 3];
            CHECK(p.instanceCount == 1 && g_slots[p.frameSeq % 3][0].transparency == 0.0f);
            CHECK(WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
        }
        EndVobFrame();
    }
    WorldFrameInstall(nullptr, 0);
}

static void test_only_covered_submesh_draws_dropped() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    VobFrame(sc, {sc.vob});
    EndVobFrame();
    VobFrame(sc, {sc.vob});
    CHECK(WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfB));   // another texture (a blended submesh): kept
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, nullptr));
    EndVobFrame();
    WorldFrameInstall(nullptr, 0);
}

// Phase 1E: trees, bushes and plants the level gave no wind still sway in g2render (user: some trees never moved)
static void test_default_wind_for_unmarked_vegetation() {
    CHECK(DefaultVegetationWind("NW_NATURE_BIGTREE_356P.3DS") > 0);
    CHECK(DefaultVegetationWind("nw_nature_tanne_p1.3ds") > 0);
    CHECK(DefaultVegetationWind("OW_BUSH_01.3DS") > 0);
    CHECK(DefaultVegetationWind("NW_CITY_STREETLAMP_01.3DS") == 0);
    CHECK(DefaultVegetationWind("NW_NATURE_FARN_01.3DS") > 0);
    CHECK(DefaultVegetationWind("NW_NATURE_PLANT_05.3DS") > 0);
    CHECK(DefaultVegetationWind("NW_NATURE_BIGTREE_356P.3DS") > DefaultVegetationWind("OW_BUSH_01.3DS"));
    CHECK(DefaultVegetationWind("NW_NATURE_TREESTUMP_01.3DS") == 0);   // stumps, trunks and logs stay still
    CHECK(DefaultVegetationWind("NW_NATURE_TREETRUNK_01.3DS") == 0);
    CHECK(DefaultVegetationWind("NW_CITY_HOUSE_01.3DS") == 0);
    CHECK(DefaultVegetationWind("") == 0 && DefaultVegetationWind(nullptr) == 0);
}

// Phase 1E grass clutter: the level's own grass meshes are its prototypes, per world
static void test_clutter_uses_the_worlds_grass_meshes() {
    VobScene sc;
    uint32_t id[4] = {9, 9, 9, 9};
    VobFrameNote(sc.Draw(sc.vob));                                // a rock
    VobFrameClutterMeshes(id);
    CHECK(!id[0] && !id[1] && !id[2] && !id[3]);
    VobScene g;
    char name[] = "nw_nature_grassgroup_01.3ds";
    VobScene::put(g.proto, 0x18, name); VobScene::put32(g.proto, 0x1C, (uint32_t)strlen(name));   // zCObject::objectName
    MeshFeedReset(12);
    MeshFeedRequest(g.proto);
    MeshFeedFlushTo(g.ring.data());
    TextureFeedFlushTo(g.texRing.data());
    VobFrameNote(g.Draw(g.vob));
    VobFrameNote(g.Draw(g.other));                                // the same mesh once
    VobFrameClutterMeshes(id);
    CHECK(id[0] == (uint32_t)(uintptr_t)g.proto && !id[1]);
    MeshFeedReset(13);                                            // another level: its meshes are not sent yet
    VobFrameClutterMeshes(id);
    CHECK(!id[0]);
}

static void test_vob_draws_kept_on_fallback_frame() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    VobFrame(sc, {sc.vob});
    EndVobFrame();
    g_ackNow = false;                                             // g2render misses this frame
    VobFrame(sc, {sc.vob});
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
    EndVobFrame();
    WorldFrameInstall(nullptr, 0);
}

// Phase 1E: the engine draws some vobs (fading trees, ferns, bushes) in the poly flush after the world's
// zCBspTree::Render: they are world vobs too, sent to g2render and dropped from the stream like the others.
static void LateVobFrame(VobScene& sc) {
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    WorldFrameBspEnd();
    CHECK(WorldFrameAfterWorldBsp());
    VobFrameNote(sc.Draw(sc.vob));
}
static void test_late_pass_vob_dropped_when_composited() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    LateVobFrame(sc);
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));   // first frame: no instance yet
    WorldFrameOnPresent(); VobFrameEndFrame();
    CHECK(!WorldFrameAfterWorldBsp());                            // Present ends the frame's late pass
    LateVobFrame(sc);
    CHECK(WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
    WorldFrameOnPresent(); VobFrameEndFrame();
    g_ackNow = false;                                             // g2render misses this frame
    LateVobFrame(sc);
    CHECK(!WorldFrameDropVobDraw(sc.vob, sc.proto, &sc.surfA));
    WorldFrameOnPresent(); VobFrameEndFrame();
    WorldFrameInstall(nullptr, 0);
}
// Phase 1E census: every 3D draw the game still makes while g2render's world is on screen, by kind
static void test_game_draw_census_counts_composited_frames_only() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    WorldFrameGameDrawStats(true);
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    WorldFrameNoteGameDraw(GameDraw::ObjectBlend);
    WorldFrameBspEnd();
    WorldFrameNoteGameDraw(GameDraw::Other3D);                    // the late pass of a composited frame counts too
    WorldFrameOnPresent();
    WorldFrameNoteGameDraw(GameDraw::Other3D);                    // after Present: outside any world frame
    g_ackNow = false;
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    WorldFrameNoteGameDraw(GameDraw::Model);                      // a stream frame: the game draws everything anyway
    WorldFrameBspEnd();
    WorldFrameOnPresent();
    const GameDrawStats s = WorldFrameGameDrawStats(true);
    CHECK(s.count[(int)GameDraw::ObjectBlend] == 1 && s.count[(int)GameDraw::Other3D] == 1 && s.count[(int)GameDraw::Model] == 0);
    CHECK(WorldFrameGameDrawStats(false).count[(int)GameDraw::ObjectBlend] == 0);
    WorldFrameInstall(nullptr, 0);
}
static void test_model_draws_never_dropped() {
    VobScene sc;
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeVobOps, kPatient);
    VobFrame(sc, {sc.npc});                                       // the mesh rendered for a vob that does not own it
    EndVobFrame();
    const FramePacket& p = VobFrame(sc, {sc.npc});
    CHECK(p.instanceCount == 0);
    CHECK(!WorldFrameDropVobDraw(sc.npc, sc.proto, &sc.surfA));
    EndVobFrame();
    WorldFrameInstall(nullptr, 0);
}

// Session 1C-2: vob draws are only taken from inside the published world's bsp pass (inventory previews are not).
static void test_in_world_bsp_only_inside_published_pass() {
    CHECK(!WorldFrameInWorldBsp());
    WorldFrameBspBegin(true);
    CHECK(WorldFrameInWorldBsp());
    WorldFrameBspEnd();
    CHECK(!WorldFrameInWorldBsp());
    WorldFrameBspBegin(false);                 // another world's tree (an inventory or preview world)
    CHECK(!WorldFrameInWorldBsp());
    WorldFrameBspEnd();
    CHECK(!WorldFrameInWorldBsp());
}

// ---- Phase 1H: effects caught from the stream, turned back into world space
struct RhwVertex { float x, y, z, rhw; uint32_t color; float u, v; };
static EffectCamera TiltedCamera() {   // somewhere in a level, looking along a slope, 16:9
    EffectCamera c = {};
    const float a = 0.7f, b = 0.3f, cam[3] = {53017, 1603, -21581};
    const float r[3] = {cosf(a), 0, -sinf(a)}, f[3] = {sinf(a) * cosf(b), sinf(b), cosf(a) * cosf(b)};
    const float u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
    for (int i = 0; i < 3; ++i) { c.view[i * 4] = r[i]; c.view[i * 4 + 1] = u[i]; c.view[i * 4 + 2] = f[i]; }
    for (int i = 0; i < 3; ++i) c.view[12 + i] = -(cam[0] * c.view[i] + cam[1] * c.view[4 + i] + cam[2] * c.view[8 + i]);
    c.view[15] = 1;
    c.proj[0] = 1.1f; c.proj[5] = 1.95f; c.proj[10] = 1.001f; c.proj[11] = 1; c.proj[14] = -10;
    c.viewport[0] = 40; c.viewport[1] = 20; c.viewport[2] = 1920; c.viewport[3] = 1080;
    return c;
}
static RhwVertex Projected(const EffectCamera& c, const float w[3], uint32_t color = 0xFFFFFFFF) {
    float v[3];
    for (int i = 0; i < 3; ++i) v[i] = w[0] * c.view[i] + w[1] * c.view[4 + i] + w[2] * c.view[8 + i] + c.view[12 + i];
    return {c.viewport[0] + (v[0] * c.proj[0] / v[2] + 1) * 0.5f * c.viewport[2], c.viewport[1] + (1 - v[1] * c.proj[5] / v[2]) * 0.5f * c.viewport[3],
            (v[2] * c.proj[10] + c.proj[14]) / v[2], 1 / v[2], color, 0.25f, 0.75f};
}
static EffectInput SmokeDraw(const RhwVertex* v, uint32_t n) {   // the states the engine draws smoke with
    EffectInput e = {};
    e.verts = (const uint8_t*)v; e.fvf = 0x144; e.count = n;
    Identity(e.worldView);
    e.blend = 1; e.srcBlend = 5; e.dstBlend = 6; e.zEnable = 1; e.zFunc = 2; e.fog = 1; e.cull = 1; e.factor = 0xFFFFFFFF; e.nextOp = 1;
    e.op[0] = e.op[1] = 4; e.arg1[0] = e.arg1[1] = 2;   // texture x diffuse
    return e;
}
static std::vector<uint8_t> g_effSlots[3];
static uint8_t* FEffectSlot(uint32_t seq) { auto& s = g_effSlots[seq % 3]; s.resize((size_t)G2EffectSlotBytes()); return s.data(); }
static const WorldLinkOps kFakeEffectOps = {FAlive, FControl, FNext, FSend, FWaitAck, nullptr, nullptr, nullptr, FEffectSlot};
static const EffectDraw* SlotDraws(uint8_t* s) { return (const EffectDraw*)s; }
static const EffectVertex* SlotVerts(uint8_t* s) { return (const EffectVertex*)(s + kG2MaxEffectDraws * sizeof(EffectDraw)); }
static uint8_t* CommitEffects(uint32_t* draws, uint32_t* verts) {
    EffectFrameBegin();
    uint8_t* s = FEffectSlot(0);
    *draws = EffectFrameCommit(s, verts);
    return s;
}
static void test_effect_corners_return_to_the_world() {
    EffectFrameReset(); EffectFrameEnable(true);
    const EffectCamera c = TiltedCamera();
    float w[3][3];   // 50 m ahead
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) w[k][i] = 53017.0f * (i == 0) + 1603.0f * (i == 1) - 21581.0f * (i == 2) + 5000 * c.view[i * 4 + 2] + (k == 1 ? 90 : 0) * c.view[i * 4] + (k == 2 ? 60 : 0) * c.view[i * 4 + 1];
    RhwVertex v[3] = {Projected(c, w[0], 0x80FF4020), Projected(c, w[1]), Projected(c, w[2])};
    EffectFrameNote(SmokeDraw(v, 3), c);
    uint32_t nd = 0, nv = 0;
    uint8_t* s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && nv == 3);
    if (nd == 1 && nv == 3) {
        float worst = 0;
        for (int k = 0; k < 3; ++k) for (int i = 0; i < 3; ++i) worst = fmaxf(worst, fabsf(SlotVerts(s)[k].pos[i] - w[k][i]));
        printf("  worst error %.3f cm at 50 m, fade %.1f cm\n", worst, SlotVerts(s)[0].soft);
        CHECK(worst < 1.0f);
        CHECK(SlotVerts(s)[0].color == 0x80FF4020 && SlotVerts(s)[0].uv[0] == 0.25f && SlotVerts(s)[0].uv[1] == 0.75f);
        CHECK(SlotVerts(s)[0].soft > 4);   // it faces the camera: a particle, fades into walls
        CHECK(SlotDraws(s)[0].srcBlend == 5 && SlotDraws(s)[0].dstBlend == 6 && SlotDraws(s)[0].flags == EFFECT_FOG);   // no texture bound
    }
    for (int i = 0; i < 3; ++i) w[2][i] += 40 * c.view[i * 4 + 2];   // leans away: a mark on a surface
    v[2] = Projected(c, w[2]);
    EffectFrameNote(SmokeDraw(v, 3), c);
    s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && SlotVerts(s)[0].soft == 0 && !(SlotDraws(s)[0].flags & EFFECT_STRIP));
    EffectInput trail = SmokeDraw(v, 3);   // the same shape adding light: a weapon's trail
    trail.dstBlend = 2;
    EffectFrameNote(trail, c);
    s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && (SlotDraws(s)[0].flags & EFFECT_STRIP));
    v[2] = v[1]; v[2].y += 30;             // a spark faces the camera
    v[0].rhw = v[2].rhw = v[1].rhw;
    EffectFrameNote(trail, c);
    s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && SlotVerts(s)[0].soft > 0 && !(SlotDraws(s)[0].flags & EFFECT_STRIP));
    EffectFrameEnable(false);
}
static void test_panels_in_doorways_are_left_out() {   // user 2026-12-27: rooms looked dark through their doors
    EffectFrameReset(); EffectFrameEnable(true);
    const EffectCamera c = TiltedCamera();
    static float s_x;
    float w[6][3];
    for (int k = 0; k < 6; ++k)
        for (int i = 0; i < 3; ++i)
            w[k][i] = 53017.0f * (i == 0) + 1603.0f * (i == 1) - 21581.0f * (i == 2) + 1000 * c.view[i * 4 + 2] + ((k % 3 == 1 ? 90 : 0) + (k > 2 ? 300 : 0)) * c.view[i * 4] + (k % 3 == 2 ? 60 : 0) * c.view[i * 4 + 1];
    RhwVertex v[6];
    for (int k = 0; k < 6; ++k) v[k] = Projected(c, w[k], 0xFE000000);
    s_x = w[0][0];
    EffectFrameSetDoorways([](const float (*p)[3], int n) { return n == 3 && fabsf(p[0][0] - s_x) < 1; });
    uint32_t nd = 0, nv = 0;
    CHECK(EffectFrameNote(SmokeDraw(v, 3), c));        // taken from the game all the same
    CommitEffects(&nd, &nv);
    CHECK(nd == 0 && nv == 0);
    CHECK(EffectFrameNote(SmokeDraw(v, 6), c));        // of the two only the other one stays
    uint8_t* s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && nv == 3 && fabsf(SlotVerts(s)[0].pos[0] - w[3][0]) < 1);
    EffectInput web = SmokeDraw(v, 3);                 // a cobweb across the door has a picture
    web.texId = 0x1234;
    CHECK(!EffectFrameNote(web, c));                   // which is not here yet: the game's stays
    CommitEffects(&nd, &nv);
    EffectFrameSetDoorways(nullptr);
    EffectFrameNote(SmokeDraw(v, 3), c);
    CommitEffects(&nd, &nv);
    CHECK(nd == 1);
    EffectFrameEnable(false);
}
static void test_effect_colour_sources_and_states() {
    EffectFrameReset(); EffectFrameEnable(true);
    const EffectCamera c = TiltedCamera();
    const float at[3] = {c.view[2] * 500 + 53017, c.view[6] * 500 + 1603, c.view[10] * 500 - 21581};
    RhwVertex v[3] = {Projected(c, at, 0xFF804020), Projected(c, at, 0xFF804020), Projected(c, at, 0xFF804020)};
    v[1].x += 30; v[2].y += 30;
    EffectInput e = SmokeDraw(v, 3);
    e.op[1] = 3; e.arg2[1] = 3; e.factor = 0x40FFFFFF;   // alpha from the texture factor
    EffectFrameNote(e, c);
    uint32_t nd = 0, nv = 0;
    uint8_t* s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && SlotVerts(s)[0].color == 0x40804020);
    // the engine's interface, solid polygons, water's second stage and odd combiners stay with the game
    EffectInput bad[7] = {SmokeDraw(v, 3), SmokeDraw(v, 3), SmokeDraw(v, 3), SmokeDraw(v, 3), SmokeDraw(v, 3), SmokeDraw(v, 3), SmokeDraw(v, 3)};
    bad[0].zEnable = 0; bad[1].zFunc = 8; bad[2].blend = 0; bad[3].nextOp = 4; bad[4].op[0] = 5; bad[5].zWrite = 1; bad[6].fvf = 0x1C4;
    for (auto& b : bad) CHECK(!EffectFrameNote(b, c));
    CommitEffects(&nd, &nv);
    CHECK(nd == 0 && nv == 0);
    EffectFrameEnable(false);
}
static void test_level_polygon_effect_keeps_its_corners_and_drops_backs() {
    EffectFrameReset(); EffectFrameEnable(true);
    const EffectCamera c = TiltedCamera();
    struct V { float p[3]; uint32_t color; float u, v; } v[6] = {};
    for (int i = 0; i < 3; ++i) {
        const float o = (i == 0 ? 53017.0f : i == 1 ? 1603.0f : -21581.0f) + 800 * c.view[i * 4 + 2];
        v[0].p[i] = v[3].p[i] = o; v[1].p[i] = v[5].p[i] = o + 100 * c.view[i * 4 + 1]; v[2].p[i] = v[4].p[i] = o + 100 * c.view[i * 4];
    }
    v[0].u = 0.5f;
    EffectInput e = SmokeDraw(nullptr, 6);
    e.verts = (const uint8_t*)v; e.fvf = 0x142; e.zFunc = 4; e.cull = 2;   // D3DCULL_CW: the first triangle is clockwise
    memcpy(e.worldView, c.view, 64);
    float tm[16]; Identity(tm); tm[8] = 0.25f;   // scrolls: third row, as D3D7 2D texture matrices
    e.texMatrix = tm;
    EffectFrameNote(e, c);
    uint32_t nd = 0, nv = 0;
    uint8_t* s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && nv == 3 && (SlotDraws(s)[0].flags & EFFECT_LEVEL));
    CHECK(memcmp(SlotVerts(s)[1].pos, v[4].p, 12) == 0 && SlotVerts(s)[0].uv[0] == 0.25f && SlotVerts(s)[0].soft == 0);
    EffectFrameEnable(false);
}
static bool EffectShown(uint32_t* sent) {   // one frame with one untextured effect: did the game's draw go?
    WorldFrameBspBegin(); WorldFrameOnDraw(WorldDraw()); WorldFrameBspEnd();
    *sent = g_fp[g_fc.frameSeq % 3].effectDraws;
    RhwVertex v[3] = {{10, 10, 0.5f, 0.01f, 0xFFFFFFFF, 0, 0}, {40, 10, 0.5f, 0.01f, 0xFFFFFFFF, 1, 0}, {10, 40, 0.5f, 0.01f, 0xFFFFFFFF, 0, 1}};
    const float vp[4] = {0, 0, (float)W, (float)H};
    const bool drop = WorldFrameEffect(SmokeDraw(v, 3), vp);
    WorldFrameOnPresent();
    return drop;
}
static void test_sky_keeps_the_open_airs_fog_seen_from_a_room() {   // the room is drawn first, its fog black; then what is outside
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeEffectOps, kPatient);
    WorldDrawInfo open = WorldDraw(), room = WorldDraw(0x242);
    open.fog = {1, 0x0042538B, 2462, 8205};
    room.fog = {1, 0, 2462, 8205};
    auto frame = [&](const WorldDrawInfo& a, const WorldDrawInfo& b) -> const FramePacket& {
        WorldFrameBspBegin(); WorldFrameOnDraw(a); WorldFrameOnDraw(b); WorldFrameBspEnd(); WorldFrameOnPresent();
        return g_fp[g_fc.frameSeq % 3];
    };
    CHECK(frame(open, open).fog.color == 0x0042538B && frame(open, open).darkRooms == 0);
    const FramePacket& in = frame(room, open);
    CHECK(in.fog.color == 0x0042538B && in.fog.start == 2462 && in.darkRooms == 1);
    g_fc.worldSeq = 12; g_reportWorld = 12;        // a level without open air
    CHECK(frame(room, room).fog.color == 0);
}
static void OpenSky(SkyState* s);
static void test_frame_sees_far_only_if_all_is_drawn_here() {
    ResetFake(21, 21);
    static const WorldLinkOps ops = {FAlive, FControl, FNext, FSend, FWaitAck, FInstanceSlot, nullptr, nullptr, FEffectSlot};
    WorldFrameInstall(&ops, kPatient);
    SkyStateSetSource(&OpenSky);
    WorldFrameSetTreeDistance(30000);
    WorldFrameSetWater(true); VobFrameEnableVegetation(true); ModelFrameEnable(true); EffectFrameEnable(true);
    WorldDrawInfo d = WorldDraw();
    d.proj[10] = 9000 / 8999.0f; d.proj[11] = 1; d.proj[14] = -d.proj[10]; d.proj[15] = 0;
    d.fog = {1, 0x42538B, 2000, 6000};               // a lower sight setting: its haze ends nearer
    float start = 2000, end = 6000, other[2] = {100, 200};
    uint32_t color = 0, otherColor = 0;
    bool shown = false;
    auto frame = [&]() -> const FramePacket& {
        WorldFrameBspBegin(); shown = WorldFrameOnDraw(d); WorldFrameBspEnd();
        start = d.fog.start; end = d.fog.end;
        color = 0xFF42538B; otherColor = 0;
        WorldFrameGameFog(&start, &end, &color); WorldFrameGameFog(&other[0], &other[1], &otherColor);
        WorldFrameOnPresent();
        return g_fp[g_fc.frameSeq % 3];
    };
    const FramePacket& p = frame();
    CHECK(shown && fabsf(p.fog.end - 30000) < 10 && p.proj[10] != d.proj[10]);
    CHECK(start == p.fog.start && end == p.fog.end && other[0] == 100 && other[1] == 200);   // the game's own drawing gets the same haze
    d.fog.end = 3000;
    CHECK(fabsf(frame().fog.end - 15000) < 10);      // a misty place
    d.fog.end = 6000;
    WorldFrameSetWater(false);                       // the game draws the water, and only as far as it sees
    CHECK(frame().fog.end == 6000 && end == 6000 && color == 0xFF42538B);
    g_fc.upscalers |= 16; WorldFrameSetRays(RAYS_MEDIUM); WorldFrameSetAir(1);
    frame();                                         // with mist g2render's haze is golden: the game's water gets that colour
    CHECK(end == 6000 && color >> 24 == 0xFF && (color >> 16 & 255) > (color & 255) && otherColor == 0);
    WorldFrameSetAir(0);
    frame();
    CHECK(color == 0xFF42538B);
    WorldFrameSetAir(1); WorldFrameSetRays(RAYS_OFF); g_fc.upscalers &= ~16u;
    WorldFrameSetWater(true); VobFrameEnableVegetation(false);
    CHECK(frame().fog.end == 6000);
    VobFrameEnableVegetation(true); WorldFrameSetTreeDistance(0);
    CHECK(frame().fog.end == 6000);
    EffectFrameEnable(false); ModelFrameEnable(false); VobFrameEnableVegetation(false); WorldFrameSetWater(false);
    SkyStateSetSource(nullptr);
}
static void OpenSky(SkyState* s) { s->on = 1; }
static void test_waterfall_sheets_are_the_waters() {
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeEffectOps, kPatient);
    WorldFrameSetWater(true);
    WorldFrameBspBegin();
    CHECK(!WorldFrameIsFall(0x142, true));              // g2render's picture is not there yet
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(WorldFrameIsFall(0x142, true) && WorldFrameLevelShown());   // under water the game draws them before the level's pass ends
    WorldFrameBspEnd();
    CHECK(WorldFrameIsFall(0x142, true) && WorldFrameLevelShown());
    CHECK(!WorldFrameIsFall(0x142, false) && !WorldFrameIsFall(0x144, true));   // another see-through sheet; a particle with such a picture
    WorldFrameSetWater(false);                          // [Water] Source=stream
    CHECK(!WorldFrameIsFall(0x142, true));
}
static void test_two_texture_level_polygons_go_with_the_level() {   // waterfalls: fvf 252, solid pass and shine passes
    ResetFake(11, 11);
    WorldFrameInstall(&kFakeEffectOps, kPatient);
    WorldFrameBspBegin();
    CHECK(!WorldFrameOnDraw(WorldDraw(0x252)));         // nothing of g2render's on screen yet: they do not start a frame
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(WorldFrameOnDraw(WorldDraw(0x252)));
    CHECK(WorldFrameOnDraw(WorldDraw(0x252, true)));    // the detail and shine passes on top of it
    CHECK(!WorldFrameOnDraw(WorldDraw(0x142, true)));
    WorldFrameBspEnd();
    WorldDrawInfo late = WorldDraw(0x252, true);        // water, after the level
    late.inBsp = false; late.waterTex = true; late.srcBlend = 5; late.dstBlend = 6;
    CHECK(!WorldFrameOnDraw(late));                     // [Water] Source=stream: the game's
    WorldFrameSetWater(true);
    CHECK(WorldFrameOnDraw(late));
    WorldDrawInfo shine = late;                         // its detail and shine passes have other textures
    shine.waterTex = false; shine.srcBlend = 9; shine.dstBlend = 3;
    CHECK(WorldFrameOnDraw(shine));
    shine.srcBlend = 5; shine.dstBlend = 2;
    CHECK(WorldFrameOnDraw(shine));
    WorldDrawInfo pane = late;                          // a shining glass pane of the level: g2render does not draw it
    pane.waterTex = false;
    CHECK(!WorldFrameOnDraw(pane));
    CHECK(!WorldFrameOnDraw(shine));                    // nor its shine
    CHECK(WorldFrameOnDraw(late) && WorldFrameOnDraw(shine));
    WorldDrawInfo iron = WorldDraw(0x252);              // solid shining ones come late too (sewer pipes, user 2026-12-27)
    iron.inBsp = false;
    WorldDrawInfo gloss = pane;
    gloss.onTop = true;
    CHECK(!WorldFrameOnDraw(pane) && !WorldFrameOnDraw(gloss));   // the pane's
    CHECK(WorldFrameOnDraw(iron) && WorldFrameOnDraw(gloss));     // the pipe's
    CHECK(!WorldFrameOnDraw(pane));                     // a pane's first pass is no shine of the pipe's
    WorldFrameSetWater(false);                          // nothing to do with the water
    CHECK(WorldFrameOnDraw(iron) && WorldFrameOnDraw(gloss) && !WorldFrameOnDraw(late));
    WorldFrameSetWater(true);
    WorldFrameOnPresent();
    WorldFrameForceStreamOnce();
    WorldFrameBspBegin();
    WorldFrameOnDraw(WorldDraw());
    CHECK(!WorldFrameOnDraw(WorldDraw(0x252)));         // the game draws this frame itself
    WorldFrameBspEnd();
    CHECK(!WorldFrameOnDraw(late) && !WorldFrameOnDraw(iron) && !WorldFrameOnDraw(gloss));
    WorldFrameOnPresent();
    WorldFrameSetWater(false);
}
static void SunkenSky(SkyState* s) { s->on = 0; s->sunDir[1] = 1; }
static void test_under_water_the_game_adds_no_water_or_tint() {
    ResetFake(11, 11);
    SkyStateSetSource(&SunkenSky);
    WorldFrameInstall(&kFakeEffectOps, kPatient);
    WorldFrameSetWater(true);
    WorldDrawInfo late = WorldDraw(0x252, true);        // under water the late polygons come before the level's pass ends
    late.inBsp = false; late.waterTex = true; late.srcBlend = 5; late.dstBlend = 6;
    const float full[4] = {0, 0, (float)W, (float)H};
    RhwVertex v[6] = {{0, 0, 0.5f, 1, 0xA9003131, 0, 0}, {(float)W, 0, 0.5f, 1, 0xA9003131, 0, 0}, {(float)W, (float)H, 0.5f, 1, 0xA9003131, 0, 0},
                      {0, 0, 0.5f, 1, 0xA9003131, 0, 0}, {(float)W, (float)H, 0.5f, 1, 0xA9003131, 0, 0}, {0, (float)H, 0.5f, 1, 0xA9003131, 0, 0}};
    EffectInput sheet = SmokeDraw(v, 6);
    sheet.zEnable = 0; sheet.op[0] = sheet.op[1] = 3;   // the corners' colour alone
    WorldFrameBspBegin();
    CHECK(!WorldFrameLevelShown());
    CHECK(!WorldFrameOnDraw(late));                     // nothing of g2render's on screen yet
    CHECK(!WorldFrameWaterSheet(sheet, full));
    CHECK(WorldFrameOnDraw(WorldDraw()));
    CHECK(WorldFrameOnDraw(late));
    CHECK(WorldFrameWaterSheet(sheet, full));
    CHECK(WorldFrameLevelShown() && !WorldFrameAfterWorldBsp());   // fading objects come here too, and are g2render's
    WorldFrameBspEnd();
    CHECK(WorldFrameLevelShown());
    CHECK(WorldFrameOnDraw(late) && WorldFrameWaterSheet(sheet, full));
    for (RhwVertex& c : v) c.color = 0xA9000000;      // a fade to black stays
    CHECK(!WorldFrameWaterSheet(sheet, full));
    for (RhwVertex& c : v) c.color = 0xA9003131;
    v[2].x = v[4].x = v[1].x = W / 2.0f;                // something small on the screen stays too
    CHECK(!WorldFrameWaterSheet(sheet, full));
    v[2].x = v[4].x = v[1].x = (float)W;
    sheet.texId = 77;
    CHECK(!WorldFrameWaterSheet(sheet, full));
    sheet.texId = 0;
    WorldFrameSetWater(false);                          // the game's own water keeps its look
    CHECK(!WorldFrameWaterSheet(sheet, full));
    WorldFrameSetWater(true);
    WorldFrameOnPresent();
    CHECK(!WorldFrameWaterSheet(sheet, full));          // a menu
    SkyStateSetSource(&OpenSky);
    WorldFrameBspBegin(); WorldFrameOnDraw(WorldDraw()); WorldFrameBspEnd();
    CHECK(!WorldFrameWaterSheet(sheet, full));          // above water
    WorldFrameOnPresent();
    WorldFrameSetWater(false);
    SkyStateSetSource(nullptr);
    WorldFrameInstall(nullptr, 0);
}
static void test_effect_goes_out_with_the_next_packet() {
    ResetFake(11, 11);
    SkyStateSetSource(&OpenSky);
    WorldFrameInstall(&kFakeEffectOps, kPatient);
    EffectFrameReset(); EffectFrameEnable(true);
    uint32_t sent = 9;
    EffectShown(&sent); CHECK(sent == 0);
    CHECK(EffectShown(&sent) && sent == 1);
    CHECK(EffectShown(&sent) && sent == 1);        // not collected twice
    SkyStateSetSource(nullptr);                    // under water, in odd levels: g2render's picture has holes where nothing solid is
    CHECK(!EffectShown(&sent) && sent == 0);
    SkyStateSetSource(&OpenSky);
    CHECK(EffectShown(&sent) && sent == 1);
    WorldFrameForceStreamOnce();                   // a frame g2render is not on
    CHECK(!EffectShown(&sent));
    CHECK(EffectShown(&sent) && sent == 1);
    const float small[4] = {300, 200, 70, 70};     // an item's little viewport
    WorldFrameBspBegin(); WorldFrameOnDraw(WorldDraw()); WorldFrameBspEnd();
    RhwVertex v[3] = {{10, 10, 0.5f, 0.01f, 0xFFFFFFFF, 0, 0}, {40, 10, 0.5f, 0.01f, 0xFFFFFFFF, 1, 0}, {10, 40, 0.5f, 0.01f, 0xFFFFFFFF, 0, 1}};
    CHECK(!WorldFrameEffect(SmokeDraw(v, 3), small));
    WorldFrameOnPresent();
    const float full[4] = {0, 0, (float)W, (float)H};
    CHECK(!WorldFrameEffect(SmokeDraw(v, 3), full));   // after Present: a menu
    EffectFrameEnable(false);
    CHECK(!EffectShown(&sent) && sent == 0);
    SkyStateSetSource(nullptr);
    WorldFrameInstall(nullptr, 0);
}
static bool EffectReader(void*, TexRecord* r, std::vector<uint8_t>* out) { r->w = r->h = r->levels = 1; r->fmt = G2TEX_BGRA8; out->assign(4, 200); return true; }
static void test_effect_with_unsent_texture_and_overflow_stay_with_the_game() {
    EffectFrameReset(); EffectFrameEnable(true);
    TextureFeedReset();
    TextureFeedSetReader(&EffectReader);
    std::vector<uint8_t> ring(sizeof(TexRingHeader) + 65536);
    G2TexRingInit(ring.data(), ring.size());
    const EffectCamera c = TiltedCamera();
    RhwVertex v[3] = {{100, 100, 0.99f, 0.001f, ~0u, 0, 0}, {140, 100, 0.99f, 0.001f, ~0u, 1, 0}, {100, 140, 0.99f, 0.001f, ~0u, 0, 1}};
    EffectInput e = SmokeDraw(v, 3);
    static int surface;
    e.texId = (uint32_t)(uintptr_t)&surface | 1;   // a texture known by its surface
    CHECK(!EffectFrameNote(e, c));
    uint32_t nd = 0, nv = 0;
    CommitEffects(&nd, &nv);
    CHECK(nd == 0);
    CHECK(!EffectFrameNote(e, c));
    TextureFeedFlushTo(ring.data());        // at Present
    CHECK(TextureFeedSent(e.texId));
    uint8_t* s = CommitEffects(&nd, &nv);
    CHECK(nd == 1 && SlotDraws(s)[0].texId == e.texId && SlotDraws(s)[0].flags == (EFFECT_TEX_COLOR | EFFECT_TEX_ALPHA | EFFECT_FOG));
    CHECK(EffectFrameNote(e, c));
    CommitEffects(&nd, &nv);
    static int nextPicture;
    e.texId = (uint32_t)(uintptr_t)&nextPicture | 1;   // a flame at its next picture, not here yet: the packet shows the flame already
    CHECK(EffectFrameNote(e, c));
    RhwVertex far1[3] = {v[0], v[1], v[2]};
    for (auto& q : far1) q.x += 900;
    EffectInput other = e;
    other.verts = (const uint8_t*)far1;                // another flame, which it does not show
    CHECK(!EffectFrameNote(other, c));
    CHECK(!EffectFrameNote(e, c));                     // one drawn effect stands for one of the game's
    CommitEffects(&nd, &nv);
    e.texId = 0;
    uint32_t taken = 0;
    for (uint32_t i = 0; i < kG2MaxEffectDraws + 50; ++i) { e.dstBlend = i & 1 ? 2 : 6; taken += EffectFrameNote(e, c); }
    CHECK(taken == kG2MaxEffectDraws);
    CommitEffects(&nd, &nv);
    CHECK(nd == kG2MaxEffectDraws);
    std::vector<RhwVertex> many(kG2MaxEffectVerts + 3, v[0]);
    CHECK(!EffectFrameNote(SmokeDraw(many.data(), kG2MaxEffectVerts + 3), c));
    TextureFeedReset();
    EffectFrameEnable(false);
}
int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    HWND hwnd = MakeWindow();
    if (!rd::Init(hwnd, W, H)) { printf("rd::Init failed\n"); return 1; }
    WorldFrameSetLevelPatience(20);   // renderers that never answer are tested here; the long wait has its own test
    RUN(test_clear_and_readback);
    RUN(test_pretransformed_triangle);
    RUN(test_world_matches_pretransformed);
    RUN(test_indexed_draw);
    RUN(test_expand16_formats);
    RUN(test_bc_and_16bit_formats_upload);
    RUN(test_directional_light);
    RUN(test_linear_fog);
    RUN(test_reflection_texcoords);
    RUN(test_depth_test);
    RUN(test_blend_modulate_and_add);
    RUN(test_draw_survives_mid_draw_ring_flush);
    RUN(test_shared_world_targets_open_in_x64);
    RUN(test_composite_writes_depth);
    RUN(test_composite_converts_depth);
    RUN(test_seeing_far_moves_haze_and_far_plane);
    RUN(test_composite_blends_see_through_pixels);
    RUN(test_composite_keeps_sky_where_no_world);
    RUN(test_unpublished_tree_does_not_composite);
    RUN(test_world_frame_composites_and_drops);
    RUN(test_upscaler_named_in_the_ini);
    RUN(test_between_frame_is_asked_for_with_the_text_in_it);
    RUN(test_no_between_frame_in_menus);
    RUN(test_late_between_frame_is_waited_for);
    RUN(test_both_pictures_are_shown);
    RUN(test_pacing);
    RUN(test_automatic_upscaler_is_the_best_there_is);
    RUN(test_packet_carries_high_detail);
    RUN(test_packet_carries_look);
    RUN(test_rays_only_where_the_card_can);
    RUN(test_packet_carries_models);
    RUN(test_morph_positions_reach_the_instance);
    RUN(test_extra_morph_positions_reach_the_instance);
    RUN(test_morph_budget_overflow_leaves_head_to_stream);
    RUN(test_force_stream_frame_for_paired_snapshot);
    RUN(test_vanilla_leaves_every_frame_to_the_game);
    RUN(test_lost_fence_is_made_anew);
    RUN(test_missing_fence_signal_does_not_hang);
    RUN(test_no_composite_without_current_world);
    RUN(test_a_long_frame_is_waited_for);
    RUN(test_first_frame_of_a_level_waits_for_it);
    RUN(test_unfinished_pictures_are_not_shown);
    RUN(test_late_between_keeps_g2render);
    RUN(test_replaced_g2render_is_not_waited_for);
    RUN(test_graphics_card_is_told_before_any_level);
    RUN(test_deadline_miss_uses_stream);
    RUN(test_vanilla_with_a_packet_under_way);
    RUN(test_fence_wait_after_a_late_frame);
    RUN(test_repeated_misses_back_off);
    RUN(test_frame_without_level_draws_composites);
    RUN(test_back_off_ends_while_the_game_is_faster);
    RUN(test_back_off_silent_or_always_late);
    RUN(test_ended_g2render_is_replaced_at_once);
    RUN(test_ended_with_a_packet_under_way);
    RUN(test_silent_g2render_is_replaced);
    RUN(test_g2render_gets_longer_for_its_first_frame);
    RUN(test_new_g2render_that_does_not_start);
    RUN(test_g2render_that_keeps_ending_is_left_alone);
    RUN(test_static_vob_draws_dropped_when_composited);
    RUN(test_preview_without_rendered_cell_left_to_stream);
    RUN(test_preview_replaced_after_cell_rendered);
    RUN(test_preview_waits_for_its_textures);
    RUN(test_preview_larger_than_cell_left_to_stream);
    RUN(test_preview_view_told_from_the_world_by_its_share);
    RUN(test_preview_world_draw_not_a_preview);
    RUN(test_preview_cells_freed_when_unused);
    RUN(test_previews_stream_switch);
    RUN(test_preview_same_item_in_two_viewports);
    RUN(test_only_covered_submesh_draws_dropped);
    RUN(test_fading_vob_sent_with_transparency);
    RUN(test_glass_part_is_not_a_fade);
    RUN(test_shine_pass_dropped_with_its_object);
    RUN(test_vob_draws_kept_on_fallback_frame);
    RUN(test_default_wind_for_unmarked_vegetation);
    RUN(test_late_pass_vob_dropped_when_composited);
    RUN(test_clutter_uses_the_worlds_grass_meshes);
    RUN(test_game_draw_census_counts_composited_frames_only);
    RUN(test_model_draws_never_dropped);
    RUN(test_in_world_bsp_only_inside_published_pass);
    RUN(test_model_draws_dropped_when_composited);
    RUN(test_model_in_other_world_not_dropped);
    RUN(test_covered_model_marked_when_recording_fails);
    RUN(test_blended_model_submesh_kept);
    RUN(test_model_part_g2render_lacks_kept);
    RUN(test_model_swapped_texture_dropped);
    RUN(test_head_left_to_stream_keeps_its_swapped_face);
    RUN(test_effect_corners_return_to_the_world);
    RUN(test_effect_colour_sources_and_states);
    RUN(test_panels_in_doorways_are_left_out);
    RUN(test_level_polygon_effect_keeps_its_corners_and_drops_backs);
    RUN(test_sky_keeps_the_open_airs_fog_seen_from_a_room);
    RUN(test_frame_sees_far_only_if_all_is_drawn_here);
    RUN(test_two_texture_level_polygons_go_with_the_level);
    RUN(test_waterfall_sheets_are_the_waters);
    RUN(test_under_water_the_game_adds_no_water_or_tint);
    RUN(test_effect_goes_out_with_the_next_packet);
    RUN(test_effect_with_unsent_texture_and_overflow_stay_with_the_game);
    rd::Shutdown();
    DestroyWindow(hwnd);
    printf(g_failed ? "FAILED (%d)\n" : "ALL PASSED\n", g_failed);
    return g_failed ? 1 : 0;
}
