// Per-frame driver of the engine world ([World] Source=engine). At the frame's first static-world draw inside
// zCBspTree::Render (fvf 0x142/0x242, blending off; Task 1 ruling) it sends g2render a packet with that draw's own
// WORLD*VIEW, PROJECTION, viewport and fog, waits for the ack ([World] DeadlineMs), makes rd's queue wait for
// g2render's fence and composites the world (colour + depth) into the scene. That draw and the frame's later
// static-world draws are then dropped. Anything that goes wrong leaves the frame to the stream.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"
#include "effect_frame.h"
#include "render_link.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

struct WorldLinkOps {   // the link (render_link.h) or a test fake
    bool (*alive)();
    ControlBlock* (*control)();
    FramePacket* (*nextPacket)();
    void (*send)();
    bool (*waitAck)(DWORD ms);
    VobInstance* (*instanceSlot)(uint32_t frameSeq);   // Phase 1C; null: no vob instances
    uint8_t* (*modelSlot)(uint32_t frameSeq);          // Phase 1D: ModelInstance[], nodes, morph; null: no models
    uint8_t* (*previewSlot)(uint32_t frameSeq);        // Phase 1E: PreviewInstance[]; null: no previews
    uint8_t* (*effectSlot)(uint32_t frameSeq);         // Phase 1H: EffectDraw[], EffectVertex[]; null: no effects
    void (*sendBetween)();                             // Phase 2: ++betweenSeq; null: no frame generation
    bool (*waitBetween)(DWORD ms);
    LinkHealth (*health)();                            // null: never looked after
    bool (*relaunch)();
};

struct WorldDrawInfo {
    uint32_t fvf;
    bool blend;          // D3DRENDERSTATE_ALPHABLENDENABLE
    uint32_t srcBlend, dstBlend;   // D3DBLEND_*; ONE (2) / ZERO (1) with blending on is no blending
    bool inBsp;          // inside zCBspTree::Render
    float worldView[16]; // WORLD * VIEW of the draw (row vectors)
    float proj[16];
    float viewport[6];   // x, y, w, h, minZ, maxZ (w = 0: whole target)
    FogParams fog;
    uint32_t colorOp[2]; // D3DTSS_COLOROP of stages 0 and 1
    uint32_t alphaRef;   // D3DRENDERSTATE_ALPHAREF when alpha testing is on, else 0
    uint32_t texCoordIndex[2];   // D3DTSS_TEXCOORDINDEX (low word) of stages 0 and 1: 1 = the lightmap's coordinates
    bool onTop;          // late draws: a further pass over polygons drawn already (z LESSEQUAL, not written, coordinates by a matrix)
    bool waterTex;       // late draws: stage 0 has a texture of the level's water (WorldIsWaterSurface)
};

// ops null: the real link. deadlineMs <= 0 turns the driver off.
void WorldFrameInstall(const WorldLinkOps* ops, int deadlineMs);
// Once per present: true while a new level's picture still fills up (textures, objects): it is not shown yet, the loading screen stays.
bool WorldFrameHoldPicture(double nowMs, uint64_t feedTraffic);
void WorldFrameSetLevelPatience(double ms);   // how long the first picture of a level is waited for: until then the loading screen stays
bool WorldFrameEnabled();
void WorldFrameSetPatience(double ms, double start = 120000);   // how long g2render may leave a frame unanswered before it is replaced (20 s); until it has drawn the level once (120 s)
void WorldFrameSetReviveClock(double ms);   // one that ends soon after its start: the next waits this long, twice, four times... (500)
// Phase 1C: a static-mesh vob draw (fvf 0x112, not blended) whose pixels g2render drew this frame - the stream
// must not draw it again. True only in a composited frame of the published world, for a (vob, visual) committed with
// this frame's packet whose sent submeshes include one textured with surface.
// Phase 1D: true when a draw issued inside this model's Render must not reach the stream: a composited frame of the
// published world whose packet carried the model (drawn), the draw comes from one of the model's meshes g2render drew
// (part: the mesh whose render issued it, CurrentStaticVisual), and it does not blend.
struct ModelDrawStats { uint32_t dropped, kept; };   // solid model draws on composited frames since the last reset
ModelDrawStats WorldFrameModelDrawStats(bool reset);
// Phase 1E census: 3D draws the game still makes while g2render's world is on screen (composited frames only).
enum class GameDraw { Model, Object, ObjectBlend, World, WorldBlend, Other3D, Count };
struct GameDrawStats { uint32_t count[(int)GameDraw::Count]; };
bool WorldFrameNoteGameDraw(GameDraw kind);   // true: it counted (a composited frame)
GameDrawStats WorldFrameGameDrawStats(bool reset);
bool WorldFrameDropModelDraw(const void* model, const void* surface, bool blends);   // surface: the bound texture's
// The engine's reflection pass over an object: g2render drew the object with its own reflection.
bool WorldFrameDropModelShine(const void* model);
bool WorldFrameDropVobShine(const void* vob, const void* visual);
bool WorldFrameDropVobDraw(const void* vob, const void* visual, const void* surface);
// zCBspTree::Render entry: the frame may composite once. publishedWorld false (another tree, or a level that did
// not extract): this render's draws all stay on the stream.
void WorldFrameBspBegin(bool publishedWorld = true);
void WorldFrameBspEnd();
bool WorldFrameInWorldBsp();   // inside the published world's zCBspTree::Render now
bool WorldFrameOnDraw(const WorldDrawInfo& d);   // true: drop this draw (the engine world covers it)
void WorldFrameOnPresent();  // after rd::Present: rd no longer reads the world targets
// Phase 1F [Look]: filmic tone curve on/off and exposure, sent with every packet (defaults: on, 1.0).
void WorldFrameSetLook(bool filmic, float exposure);
// Phase 1E [Clutter]: grass per m2 and its radius in metres (density 0: off, the default).
void WorldFrameSetClutter(float density, float radiusM);
uint32_t WorldFrameComposites();
// Phase 1E: after the published world's zCBspTree::Render and before Present (the engine's late poly flush draws
// fading trees, ferns and bushes there): such static-mesh draws are world vobs too.
bool WorldFrameAfterWorldBsp();
bool WorldFrameLevelShown();   // g2render's level is in this frame's picture: under water late draws come before the pass ends
// Phase 1H: a draw of the engine's late pass over the main view. True: g2render draws it, the stream must not.
void WorldFrameSetHero(const void* (*hero)());   // the player's vob
bool WorldFrameEffect(const EffectInput& in, const float viewport[4]);
bool WorldFrameIsFall(uint32_t fvf, bool waterTex);   // a see-through sheet of a waterfall: g2render's water has it, so it is no effect, and not the game's on a composited frame
bool WorldFrameWaterSheet(const EffectInput& in, const float viewport[4]);   // the coloured sheet the game lays over the screen under water, where g2render's own haze is
uint32_t WorldFrameRayQuality();
void WorldFrameZoom(float times, const float at[3]);   // autotest only: g2render's picture, not the game's
void WorldFrameSetRays(uint32_t quality);      // [RayTracing] Enable: ray-traced light where the card can (Phase 3)
void WorldFrameSetWater(bool on);     // [Water] Source=engine: g2render draws the water, the game's is dropped
float WorldFrameAir();                         // what the packets carry when rays are on
float WorldFrameClutter();   // grass blades' density in use, 0: none
float WorldFrameGlow();
bool WorldFrameWater();
float WorldFrameClutterRadius();   // m
float WorldFrameTreeWind();
bool WorldFrameFilmic();
// So far as trees are drawn one sees everything: the game's haze, and where its scene ends just behind it, move back by the same share.
// hazeEnds: where the haze ends in this level's open country; a misty place stays mistier.
// toGame: depth of the picture so drawn -> the game's depth = [0] + [1] * depth. Under water, or for a reach as the game's, nothing changes.
bool WorldFrameSeeFar(FramePacket* p, float reach, float hazeEnds, float toGame[2]);   // false: as the game sees it
void WorldFrameGameFog(float* start, float* end, uint32_t* color);   // what the game itself still draws into g2render's picture gets that one's haze and its colour
void WorldFrameSetTreeDistance(float cm);      // [Vegetation] Distance; 0: none beyond what the game draws
float WorldFrameTreeDistance();
void WorldFrameSetFloor(float amount);         // [Floor] Plants
void WorldFrameSetAir(float amount);           // [Air] Mist
void WorldFrameSetPureRays(bool on);           // [RayTracing] Full
void WorldFrameSetClarity(float clear);        // [Water] Clarity
bool WorldFramePureRays();
float WorldFrameClarity();
void WorldFrameSetTreeWind(float scale);       // [Wind] Amplitude, for the trees built into the level
uint32_t WorldFrameUpscalers(const char** frameGenNote);   // ControlBlock::upscalers; why DLSS frame generation is missing
void WorldFrameSetFrameGen(uint32_t mode);     // Phase 2: 0 off, 1 DLSS, 2 FSR
uint32_t WorldFrameFrameGen();
uint32_t FrameGenFromName(const char* mode);   // off, dlss, fsr
// Before rd::Present, with the frame's picture finished: asks g2render for the picture halfway to it. The shared fence value
// that says it is ready (for rd::Present), or 0: show this frame alone (no g2render world in it, a cut, nothing to make it with).
uint64_t WorldFrameBetween();
void WorldFrameSetUpscale(uint32_t upscale);   // Phase 2: G2Upscale(), mode 3 = the best this PC has
uint32_t UpscaleFromNames(const char* mode, const char* quality, uint32_t model);   // [Upscale] Mode, Quality, Model
void WorldFrameSetRenderScale(float scale);   // Phase 2: FramePacket::renderScale
void WorldFrameSetHighDetail(bool on);          // [HighDetail] Models (Phase 4B)
void WorldFrameSetGlow(float strength);   // [Effects] Glow
bool WorldFrameLastComposited();   // the last zCBspTree::Render's world came from g2render
void WorldFrameSetVanilla(bool on);  // Phase 4A: the game draws every frame
bool WorldFrameVanilla();
void WorldFrameCreatureReport();   // to the log (autotest: who)
void WorldFrameForceStreamOnce();  // the next zCBspTree::Render draws the stream's world (paired snapshots)

// zCCamera -> connected vob's trafo -> D3D view matrix (row vectors). False if unreadable (diagnostics, tests).
bool WorldViewFromCamera(const void* camera, float view[16]);
