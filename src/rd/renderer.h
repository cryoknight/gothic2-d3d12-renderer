// D3D12 backend for the Direct3D 7 front-end: one scene render target at the game's display-mode size,
// presented (scaled, gamma ramp applied) into a flip-model swap chain that fills the window.
// Vertex processing (D3D7 fixed-function transform, lighting, fog, texture-coordinate generation) runs in the
// vertex shader from a per-draw constant block. Adapted from the user's Drakan wrapper backend.
#pragma once
#include "common.h"
#include <stdint.h>
#include <vector>

namespace rd {

struct Tex;   // GPU texture (opaque)
enum class TexFmt { RGBA8, BC1, BC2, BC3 };   // RGBA8 data is D3DCOLOR (A8R8G8B8: bytes B,G,R,A)

// One vertex as the front-end hands it over (FVF already decoded). VM_SCREEN: x,y pixels, z depth, w = rhw.
// VM_WORLD: x,y,z model space (w ignored), transformed by world * view * proj and the viewport.
struct Vtx {
    float x, y, z, w;
    float nx, ny, nz;
    uint32_t dif, spec;     // D3DCOLOR
    float u0, v0, u1, v1;
};
static_assert(sizeof(Vtx) == 52, "Vtx layout is the input layout");

enum VMode : uint8_t { VM_SCREEN = 0, VM_WORLD = 1 };
enum Topo : uint8_t { TOPO_TRI = 0, TOPO_LINE = 1, TOPO_POINT = 2 };

struct Sampler { uint8_t addrU = 1, addrV = 1, mag = 2, min = 2, mip = 1, maxAniso = 1, pad[2] = {}; };   // D3D7 TSS values

struct Stage {          // D3D7 texture stage (colour/alpha combiner and coordinates)
    uint8_t colorOp = 1, colorArg1 = 2, colorArg2 = 1, alphaOp = 1, alphaArg1 = 2, alphaArg2 = 1;
    uint32_t texCoordIndex = 0;   // low 16 bits: set; 0x10000 normal, 0x20000 position, 0x30000 reflection (camera space)
    uint32_t ttf = 0;             // D3DTSS_TEXTURETRANSFORMFLAGS (0 = off, 2 = COUNT2, | 256 projected)
};

struct Light {          // D3DLIGHT7 as the game set it (world space); the vertex shader applies VIEW
    uint32_t type = 0;  // 1 point, 2 spot, 3 directional
    float diffuse[4] = {}, specular[4] = {}, ambient[4] = {};
    float pos[3] = {}, dir[3] = {0, 0, 1};
    float range = 0, falloff = 0, att0 = 1, att1 = 0, att2 = 0, theta = 0, phi = 0;
};
struct Material { float diffuse[4] = {1, 1, 1, 1}, ambient[4] = {}, specular[4] = {}, emissive[4] = {}; float power = 0; };
struct Viewport { float x = 0, y = 0, w = 0, h = 0, minZ = 0, maxZ = 1; };   // w = 0: whole render target

static const int kMaxLights = 8;

struct DrawState {
    // pipeline
    uint8_t blend = 0, srcBlend = 2, dstBlend = 1, zEnable = 1, zWrite = 1, zFunc = 4, cull = 1, topo = TOPO_TRI;
    int32_t zbias = 0;
    // vertex processing
    uint8_t vmode = VM_SCREEN, hasNormal = 0, hasDiffuse = 1, hasSpecular = 0;
    uint8_t lighting = 0, colorVertex = 1, specularEnable = 0, rangeFog = 0;
    uint8_t diffuseSrc = 1, ambientSrc = 0, specularSrc = 2, emissiveSrc = 0;   // D3DMCS_*: 0 material, 1 colour1, 2 colour2
    float world[16], view[16], proj[16], texm[2][16];   // row-vector D3D matrices
    Viewport viewport;
    uint32_t ambient = 0;            // D3DRENDERSTATE_AMBIENT
    Material material;
    Light lights[kMaxLights];
    int numLights = 0;
    // fog
    uint8_t fog = 0, fogTable = 0, fogVertex = 0, pad0 = 0;   // fogTable/fogVertex: D3DFOGMODE (3 = linear)
    float fogStart = 0, fogEnd = 1, fogDensity = 1;
    uint32_t fogColor = 0;
    // pixel
    Stage stage[2];
    Tex* tex[2] = {nullptr, nullptr};
    Sampler samp[2];
    uint8_t alphaFunc = 0, alphaRef = 0, pad1[2] = {};   // alphaFunc: D3DCMPFUNC, 0 = alpha test off
    uint32_t tfactor = 0xFFFFFFFF;
    DrawState();
};

bool Init(HWND hwnd, UINT rtW, UINT rtH);
bool Ready();
void SetWindow(HWND hwnd);
void ResizeRT(UINT w, UINT h);
void GetRTSize(UINT& w, UINT& h);

Tex* CreateTex(UINT w, UINT h, UINT levels, TexFmt fmt);
void DestroyTex(Tex* t);   // deferred until the GPU is done with it
// data: level `level` in the texture's format; rowPitch in bytes (BC: per row of 4x4 blocks).
void UploadTex(Tex* t, UINT level, const void* data, UINT rowPitch);
void GetTexSize(Tex* t, UINT& w, UINT& h);

// Triangle/line/point lists. idx may be null (non-indexed).
void Draw(const DrawState& s, const Vtx* v, UINT nv, const uint16_t* idx, UINT ni);
void Clear(const RECT* rects, UINT n, bool color, uint32_t argb, bool depth, float z);
void Blit(Tex* src, const RECT& srcRect, const RECT& dstRect, bool keyed, bool linear);
void BlitPremultiplied(Tex* src, const RECT& srcRect, const RECT& dstRect);   // Phase 1E: blended, point-sampled
// Bytes left in this frame's upload ring before the next allocation flushes the frame (diagnostics and tests).
UINT64 RingSpaceLeft();
// The window the swap chain presents to.
HWND Window();
bool ReadRT(const RECT& r, std::vector<uint32_t>& out);   // D3DCOLOR pixels, row by row
void SetGamma(const uint16_t* r, const uint16_t* g, const uint16_t* b);   // 256 entries each; null = identity
void Present();
void SkipPresent();   // ends the frame like Present, but the screen keeps its last picture
void SetVSync(bool on);
// Phase 2: shows g2render's picture between (once the shared fence reaches `ready`), and this frame's half a frame later, from a
// thread of its own. As Present() when a capture is asked for or anything is missing.
void PresentWithBetween(uint64_t ready);
struct PaceStats { uint32_t betweens, reals, late; double gapSum, gapMax; };   // late: between pictures that came too late
PaceStats PacingStats(bool reset);
// The next Present also copies the presented image (gamma applied, window size) for GetCapture.
void CaptureNextPresent();
bool GetCapture(std::vector<uint32_t>& out, UINT& w, UINT& h);   // D3DCOLOR rows, top first; false if none
uint32_t FrameIndex();
void Shutdown();

// ---- shared world targets (g2render.exe draws the static world into them; see src/ipc/g2ipc.h)
// Colour R8G8B8A8 and depth R32F render targets of w x h, shared as Local\g2r_<pid>_g<gen>_color / _depth, plus the
// shared fence Local\g2r_<pid>_fence (created once). Replaces the previous generation. Both stay in COMMON state
// between uses.
bool CreateWorldTargets(UINT w, UINT h, uint32_t gen);
Tex* WorldColor();   // null before CreateWorldTargets
Tex* WorldPreview();   // Phase 1E: the shared inventory preview atlas; null when it failed
Tex* WorldDepth();
uint64_t AdapterLuid();
// Signals the shared fence once rd's submitted work no longer uses the world targets; returns the value (the
// frame packet's fenceWait). Submits (and waits for) an open command list first.
uint64_t ReleaseWorldTargets();
// True once g2render's signal of `value` (the packet's fenceSignal) has completed, waiting up to ms on the CPU.
// rd's queue never waits for g2render on the GPU: a signal that does not come cannot stall rd (a hang). False for a
// fence that is lost (UINT64_MAX: its other process died).
bool WaitWorldFence(uint64_t value, DWORD ms);
// Phase 2: the finished picture into the shared "final" target. Returns the fence value that says it is there; the value after it
// belongs to g2render's answer. 0: no such targets.
uint64_t ReleaseFinal();
Tex* WorldFinal();                                   // null: no frame generation
bool ReadWorldFinal(std::vector<uint32_t>& out);     // tests, snapshots: the whole target, D3DCOLOR
bool ReadWorldBetween(std::vector<uint32_t>& out);
bool ReadWorldColor(const RECT& r, std::vector<uint32_t>& out);   // D3DCOLOR pixels (tests, diagnostics)
// Draws the world targets into the scene: colour where the world colour has alpha (and depth < 1), SV_Depth = the
// world depth, depth test LESS_EQUAL against what is already drawn. False without targets of the scene's size.
bool CompositeWorld(const float toGame[2] = nullptr);   // the depth it writes = [0] + [1] * the world's, for a world seen with another far plane
// Tests: fill the world targets (ARGB colour, depth) on rd's queue / signal the shared fence from the CPU.
void DebugFillWorld(uint32_t argb, float depth);
void DebugSignalWorldFence(uint64_t value);
void RenewWorldFence();           // the next CreateWorldTargets makes a new shared fence, whatever became of the old one
bool DeviceAlive();               // false once the graphics card has dropped our device
uint64_t WorldFenceCompleted();   // the shared fence's completed value (0 without one)

}  // namespace rd
