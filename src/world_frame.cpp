#include "cauldron.h"
#include "doors.h"
#include "sky_state.h"
#include "world_frame.h"
#include "ipc/air_warm.h"
#include "dyn_lights.h"
#include "ray_vobs.h"
#include "creature_range.h"
#include "window_state.h"
#include "probe1e.h"
#include "render_link.h"
#include "world_extract.h"
#include "rd/renderer.h"
#include "world_light.h"
#include "texture_feed.h"
#include "vob_mesh.h"
#include "vob_frame.h"
#include "model_frame.h"
#include "preview_frame.h"
static uint64_t g_modelSum = 0;   // models in the packets since the last frames line
static uint32_t g_modelMax = 0;
#include "frame_profile.h"
#include "common.h"
#include "g2_addresses.h"
#include <algorithm>
#include <math.h>
#include <string.h>

static float g_clutterDensity = 0.0f, g_clutterRadius = 12000.0f;   // Phase 1E [Clutter]
namespace {
VobInstance* LinkInstanceSlot(uint32_t frameSeq) {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    return blob ? (VobInstance*)(blob + G2InstanceSlotOffset(size, frameSeq)) : nullptr;
}
uint8_t* LinkModelSlot(uint32_t frameSeq) {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    return blob ? blob + G2ModelSlotOffset(size, frameSeq) : nullptr;
}
uint8_t* LinkPreviewSlot(uint32_t frameSeq) {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    return blob ? blob + G2PreviewSlotOffset(size, frameSeq) : nullptr;
}
uint8_t* LinkEffectSlot(uint32_t frameSeq) {
    size_t size = 0;
    uint8_t* blob = LinkBlob(&size);
    return blob ? blob + G2EffectSlotOffset(size, frameSeq) : nullptr;
}
uint32_t g_upscale = 0;            // G2Upscale(): off
uint32_t g_frameGen = 0;           // 0 off, 1 DLSS, 2 FSR
bool g_frameGenSent = false;       // this frame's packet asked for the motion it needs
int g_betweenMisses = 0, g_betweenPause = 0;   // answers in a row that did not come; frames without asking after that
float g_renderScale = 0;           // 0: the full size
bool g_highDetail = false;         // [HighDetail] Models
float g_glow = 1.0f;                // [Effects] Glow
static uint32_t g_previews = 0;                 // items the last frame showed in an inventory, a chest or a trade
uint32_t g_rayObjects = 0, g_rayFlames = 0;   // the last packet's, for the log
float g_zoom = 1, g_zoomAt[3] = {};
uint32_t g_rays = RAYS_OFF;
bool g_water = false;
float g_treeWind = 1;
bool g_seesFar = false;
FogParams g_gameFog = {}, g_farFog = {};   // of the packet that is out
float g_hazeEnds = 0;             // cm: the farthest end of the game's haze in this level so far
uint32_t g_hazeWorld = 0;
constexpr uint32_t kSlotsNear = 1024, kSlotsWindows = 512;   // far trees leave that many places for near things' shadows, and for windows
float g_toGame[2] = {0, 1};       // WorldFrameSeeFar, of the packet that is out
uint32_t g_farCreatures = 0;
struct { double ms = 0; uint32_t frames = 0; } g_creatureCost;   // since the last WorldFrameCreatureReport
uint32_t g_farTrees = 0;          // of the last packet, for the log
float g_treeReach = 0;            // [Vegetation] Distance, cm
float g_floorPlants = 1;           // [Floor] Plants
float g_air = 1;                   // [Air] Mist
bool g_pureRays = true;            // [RayTracing] Full
float g_clarity = 1;               // [Water] Clarity
const WorldLinkOps kRealOps = {LinkAlive, LinkControl, LinkNextPacket, LinkSendFrame, LinkWaitAck, LinkInstanceSlot, LinkModelSlot,
                               LinkPreviewSlot, LinkEffectSlot, LinkSendBetween, LinkWaitBetween, LinkState, LinkRelaunch};

enum class Frame { Idle, Composited, Stream };
const WorldLinkOps* g_ops = nullptr;
int g_deadline = 0;
Frame g_frame = Frame::Idle;
uint32_t g_gen = 0;
UINT g_tw = 0, g_th = 0;           // size of the world targets of g_gen
uint64_t g_released = 0;           // rd signalled this after its last use of the targets; 0 = not yet
bool g_outstanding = false;        // a packet whose ack has not arrived
uint32_t g_outSeq = 0;
uint64_t g_outSignal = 0;
uint64_t g_pendingSignal = 0;      // acked, but g2render's fence signal had not completed: no packets until it has
uint32_t g_lateSignals = 0;
double g_pendingSince = 0;
double g_ackSum = 0, g_ackMax = 0, g_doneSum = 0, g_doneMax = 0;   // per stats window: send->ack, send->fence done
uint32_t g_timed = 0;
bool g_pendingLogged = false;
uint32_t g_composites = 0, g_misses = 0, g_frames = 0;
float g_frameView[16];
uint32_t g_texOp[2][2];            // last colour ops seen on vertex-lit / lightmapped world draws
uint32_t g_texSrc[2][2];           // 1 material texture, 2 lightmap (FramePacket::texSrc)
uint32_t g_look = 1;                // [Look] Tonemap (FramePacket::look bit 0)
float g_exposure = 1.0f;            // [Look] Exposure
uint32_t g_alphaRef = 0;           // the engine's alpha-test reference for world foliage (FramePacket::alphaRef)
bool g_inWorldBsp = false;          // between BspBegin(published) and its BspEnd
bool g_bspIsWorld = true;          // the zCBspTree being rendered is the published world
// Backing off: the stream draws the world and nothing waits for g2render, but it is still sent frames - left idle, it
// starts slowly again and would miss every time. It is used again once it answers in time.
constexpr int kMissesBeforeBackoff = 3, kBackoffMin = 10, kBackoffMax = 300, kAnswersBeforeReturn = 3;
int g_missesInRow = 0;             // deadline misses / late signals since the last composite
bool g_backingOff = false;
int g_backoffAge = 0;              // frames since it began
int g_backoffLength = kBackoffMin; // at least this many; doubles each time, short again after a good stretch
int g_answers = 0;                 // packets in a row that were done within the deadline, or by the next frame
uint32_t g_goodFrames = 0;         // composited since the last back-off

void NoteMiss() {
    if (++g_missesInRow < kMissesBeforeBackoff) return;
    g_missesInRow = 0;
    if (g_goodFrames >= (uint32_t)kBackoffMax) g_backoffLength = kBackoffMin;
    g_goodFrames = 0;
    g_backingOff = true;
    g_backoffAge = g_answers = 0;
    Log("world: g2render missed %d frames in a row - backing off: the stream draws the world for at least %d frames",
        kMissesBeforeBackoff, g_backoffLength);
}
double g_sentAt = 0;                // the packet under way
// the game alone may draw several frames in the time g2render has for one
// How long a frame waits for g2render, in ms: a long frame is better than the game's own picture in its place, which is for a g2render that hangs.
int Deadline() { return (std::max)(g_deadline, g_rays >= RAYS_ULTRA ? 150 : 60); }
// The level's picture is waited for longer: one of the game's own in between, lit in another way, is worse than a stutter.
int Patience() { return (std::max)(Deadline(), 1000); }
// And longest for the first one of a level, while g2render still loads it: the loading screen stays until then.
double g_levelPatience = 60000;
uint32_t g_awaited = 0;             // the level whose first picture came, or was waited for in vain
bool g_settling = false;            // the level's first pictures: drawn, not shown (WorldFrameHoldPicture)
double g_settleSince = 0;           // 0: no present yet
int g_settleFrames = 0, g_settleQuiet = 0;
uint64_t g_settleTraffic = 0;
bool g_revivedNow = false;          // its next level is the same one for a new g2render: the game goes on meanwhile
void StillBusy() { if (NowMs() - g_sentAt > Patience()) g_answers = 0; }
bool g_vanilla = false, g_forceStream = false, g_lastComposited = false, g_afterWorldBsp = false;
uint32_t g_openFog = 0, g_openFogWorld = 0;   // the last fog colour of the open air in this world
enum { LATE_GAME, LATE_WATER, LATE_SOLID } g_late = LATE_GAME;   // the last late polygons drawn through once: whose they are (the shine passes that follow belong to them)
const void* (*g_hero)() = nullptr;
bool g_viewLogged = false;

bool IsWorldFvf(uint32_t fvf) { return fvf == 0x142 || fvf == 0x242; }

bool EnsureTargets(ControlBlock* c) {
    UINT w = 0, h = 0;
    rd::GetRTSize(w, h);
    if (rd::WorldColor() && w == g_tw && h == g_th) return true;
    if (g_released) {   // g2render may still have that signal to give; a higher one before it would send the fence backwards
        static uint64_t s_waited = 0;
        const DWORD ms = s_waited == g_released ? 0 : 200;
        s_waited = g_released;
        if (!rd::WaitWorldFence(g_released, ms)) return false;
    }
    if (!rd::CreateWorldTargets(w, h, g_gen + 1)) return false;
    ++g_gen;
    g_tw = w; g_th = h;
    const uint64_t luid = rd::AdapterLuid();
    c->adapterLuidLo = (uint32_t)luid;
    c->adapterLuidHi = (int32_t)(luid >> 32);
    c->rtW = w; c->rtH = h;
    MemoryBarrier();
    c->gen = g_gen;
    g_released = 0;
    return true;
}

bool ActiveCameraView(float v[16]) {
    const void* cam = nullptr;
    __try { cam = *(const void* const*)g2::Var_ActiveCam; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return cam && WorldViewFromCamera(cam, v);
}

// Once per 600 frames: how far the camera vob's view is from the draw's WORLD*VIEW (diagnostic for Task 7).
void CompareCameraView(const float* drawView) {
    if (g_viewLogged && g_frames % 600) return;
    g_viewLogged = true;
    float v[16];
    if (!ActiveCameraView(v)) return;
    float worst = 0;
    for (int i = 0; i < 16; ++i) worst = fmaxf(worst, fabsf(v[i] - drawView[i]));
    Log("world: camera-vob view vs the draw's WORLD*VIEW: max difference %.4f", worst);
}

WorldDrawInfo g_lastDraw = {};   // the last level draw that started a frame
bool g_haveDraw = false;
bool g_sunken = false;          // this frame's camera is under water
bool g_drawSeen = false;         // g_lastDraw is this frame's

uint32_t UpscaleHere(uint32_t wanted, uint32_t available) {   // "auto": DLSS, else FSR, else the plain picture
    if ((wanted & 255) != 3) return wanted;
    const uint32_t mode = available & 1 ? 1 : available & 2 ? 2 : 0;
    return mode ? (wanted & ~255u) | mode : 0;
}

// Looking after g2render: one that ended, or left a frame unanswered for g_patience, is replaced by a new one, which gets
// everything again. The first at once; those that end soon after their start with growing pauses, and then no more.
constexpr int kMaxRevivals = 6;
constexpr double kStableMs = 60000;
double g_patience = 20000, g_startPatience = 120000, g_reviveClock = 500;
double g_lookedAt = 0, g_silentFor = 0;   // counted in steps of at most 250 ms: time in which the game stood still is no silence
double g_revivedAt = 0, g_endedAt = 0;    // 0: not yet
int g_revivals = 0;                       // in a row

bool Unanswered() {
    const ControlBlock* c = g_ops->control();
    if (c && !*(volatile const int32_t*)&c->rendererState) return true;   // still starting
    if (g_outstanding) {
        return c && *(volatile const uint32_t*)&c->rendererFrameDone != g_outSeq;
    }
    return g_pendingSignal && rd::WorldFenceCompleted() < g_pendingSignal;
}
bool Revive() {   // true: a new one was started just now
    if (!g_ops || !g_ops->health || !WorldFrameEnabled() || !rd::DeviceAlive()) return false;
    const double now = NowMs(), step = now - g_lookedAt;
    g_silentFor = Unanswered() ? g_silentFor + (step < 250 ? step : 250) : 0;
    g_lookedAt = now;
    const LinkHealth health = g_ops->health();
    if (health == LinkHealth::Refused) return false;
    const ControlBlock* c = g_ops->control();   // until it has drawn the level once it may be busy with the device, DLSS and the level
    const bool silent = health == LinkHealth::Fine && g_silentFor > (c && c->rendererWorldSeq ? g_patience : g_startPatience);
    if (health == LinkHealth::Fine && !silent) { g_endedAt = 0; return false; }
    if (!g_endedAt) {
        g_endedAt = now;
        if (g_revivals && now - g_revivedAt > kStableMs) g_revivals = 0;
        Log("world: g2render %s - the game draws until a new one is ready", silent ? "does not answer any more" : "has ended");
    }
    if (g_revivals >= kMaxRevivals) {
        if (g_revivals++ == kMaxRevivals) Log("world: g2render ended %d times in a row - it stays off", kMaxRevivals);
        return false;
    }
    if (g_revivals && now - g_endedAt < g_reviveClock * (1 << (g_revivals - 1))) return false;
    ++g_revivals;
    WorldSendAgain(g_ops->control());
    rd::RenewWorldFence();            // the old one's signals will not come
    g_tw = g_th = 0;                  // and new targets with it
    g_outstanding = g_frameGenSent = false;
    g_pendingSignal = g_released = 0;
    g_silentFor = 0;
    g_missesInRow = g_betweenMisses = g_betweenPause = 0;
    g_backingOff = false;
    g_backoffLength = kBackoffMin;
    g_endedAt = 0;
    g_revivedAt = now;
    g_revivedNow = true;
    return g_ops->relaunch();
}

bool StartFrame(const WorldDrawInfo& d) {
    g_frameGenSent = false;
    ControlBlock* c = g_ops->alive() ? g_ops->control() : nullptr;
    if (!c || !c->worldSeq) return false;
    if (!rd::DeviceAlive()) {                        // no targets to be had any more; once in the log, not every frame
        static bool said = false;
        if (!said) Log("world: the game's own D3D12 device is gone - g2render's picture stays off");
        said = true;
        return false;
    }
    // Lost with an earlier g2render, which Windows may say late: all anew (Revive
    // does so itself; this is for the test program, which starts several in its own way).
    if (rd::WorldFenceCompleted() == UINT64_MAX) {
        Log("world: the fence shared with g2render is lost - new targets");
        g_outstanding = false;
        g_pendingSignal = g_released = 0;
        g_tw = g_th = 0;
    }
    int patience = Patience();
    bool firstOfLevel = false;
    if (c->worldSeq != g_awaited) {
        g_awaited = c->worldSeq;
        if (!g_revivedNow) {
            firstOfLevel = true;
            patience = (std::max)(patience, (int)g_levelPatience);
            DisableProcessWindowsGhosting();             // Windows would call the game hung and paint over the loading screen
            g_backingOff = false;
            g_missesInRow = 0;
        }
        g_revivedNow = false;
    }
    const bool answered = g_outstanding || g_pendingSignal;   // so far: a packet is under way
    if (g_outstanding) {
        if (*(volatile uint32_t*)&c->rendererFrameDone != g_outSeq && (g_backingOff || !g_ops->waitAck((DWORD)patience))) {   // with an old packet
            if (g_backingOff) StillBusy(); else NoteMiss();
            return false;
        }
        g_outstanding = false;
        g_pendingSignal = g_outSignal;          // a late ack: its signal must complete before the next packet
        g_pendingSince = NowMs();
        g_pendingLogged = false;
    }
    if (g_pendingSignal) {
        if (!rd::WaitWorldFence(g_pendingSignal, g_backingOff ? 0 : (DWORD)patience)) {
            if (g_backingOff) StillBusy(); else NoteMiss();
            const double waited = NowMs() - g_pendingSince;
            if (waited > 2000 && !g_pendingLogged) {
                g_pendingLogged = true;
                Log("world: fence signal %llu still missing after %.0f ms (fence at %llu)", (unsigned long long)g_pendingSignal,
                    waited, (unsigned long long)rd::WorldFenceCompleted());
            }
            return false;
        }
        if (g_lateSignals <= 5 && !g_backingOff)
            Log("world: late fence signal %llu arrived after about %.1f ms", (unsigned long long)g_pendingSignal, NowMs() - g_pendingSince);
        g_pendingSignal = 0;
    }
    if (g_backingOff) {
        if (answered) ++g_answers;
        if (g_answers >= kAnswersBeforeReturn && g_backoffAge >= g_backoffLength) {
            g_backingOff = false;
            g_backoffLength = g_backoffLength * 2 < kBackoffMax ? g_backoffLength * 2 : kBackoffMax;
            Log("world: g2render answers in time again after %d frames", g_backoffAge);
        }
    }
    if (!EnsureTargets(c)) return false;
    if (!g_released) g_released = rd::ReleaseWorldTargets();
    if (!g_released) return false;
    FramePacket* p = g_ops->nextPacket();
    if (!p) return false;
    const uint32_t seq = p->frameSeq;
    memset(p, 0, sizeof(*p));
    p->frameSeq = seq;
    p->worldSeq = c->worldSeq;
    memcpy(p->view, d.worldView, sizeof(p->view));
    memcpy(p->proj, d.proj, sizeof(p->proj));
    if (g_zoom > 1) {
        float c[4];
        for (int i = 0; i < 3; ++i) c[i] = g_zoomAt[0] * p->view[i] + g_zoomAt[1] * p->view[4 + i] + g_zoomAt[2] * p->view[8 + i] + p->view[12 + i];
        if (c[2] > 1) {
            p->proj[8] = -g_zoom * p->proj[0] * c[0] / c[2]; p->proj[9] = -g_zoom * p->proj[5] * c[1] / c[2];
            p->proj[0] *= g_zoom; p->proj[5] *= g_zoom;
        }
    }
    p->viewport[0] = d.viewport[0]; p->viewport[1] = d.viewport[1];
    p->viewport[2] = d.viewport[2] > 0 ? d.viewport[2] : (float)g_tw;
    p->viewport[3] = d.viewport[3] > 0 ? d.viewport[3] : (float)g_th;
    p->fog = d.fog;
    // from inside a room the game draws the room first, with black fog, then what is outside: sky and land need that one's
    if (g_openFogWorld != c->worldSeq) { g_openFogWorld = c->worldSeq; g_openFog = 0; }
    p->darkRooms = d.fog.enabled && !(d.fog.color & 0xFFFFFF) ? 1 : 0;
    if (p->darkRooms) p->fog.color = g_openFog;
    memcpy(p->lightLut[0], LightLut(0), sizeof(p->lightLut[0]));
    memcpy(p->lightLut[1], LightLut(1), sizeof(p->lightLut[1]));
    memcpy(p->texOp, g_texOp, sizeof(p->texOp));
    memcpy(p->texSrc, g_texSrc, sizeof(p->texSrc));
    p->alphaRef = g_alphaRef;
    p->look = g_look;
    p->exposure = g_exposure;
    SkyStateForFrame(&p->sky);
    g_sunken = AirUnderWater(p->sky);
    // Seen from farther away only if all of it is drawn here: water, objects and effects of the game's own end where its view does
    const bool own = g_water && VobFrameEnabled() && VobFrameVegetation() && ModelFrameEnabled() && EffectFrameEnabled();
    if (g_hazeWorld != c->worldSeq) { g_hazeWorld = c->worldSeq; g_hazeEnds = 0; }
    if (p->sky.on && d.fog.enabled && d.fog.end > g_hazeEnds) g_hazeEnds = d.fog.end;   // it depends on the game's sight setting
    const float reach = own && p->sky.on ? g_treeReach : 0;
    g_gameFog = p->fog;
    g_seesFar = WorldFrameSeeFar(p, reach, g_hazeEnds, g_toGame);
    g_farFog = p->fog;
    // last frame's static-mesh vobs (one frame late: they are drawn during this pass, after this packet goes out)
    VobInstance* slot = g_ops->instanceSlot ? g_ops->instanceSlot(seq) : nullptr;
    const uint32_t vobs = slot ? VobFrameCommit(slot, kG2MaxInstances) : 0;
    p->instanceCount = vobs == UINT32_MAX ? 0 : vobs;
    p->rays = c->upscalers & 16 ? g_rays : RAYS_OFF;
    DynLightsWantStatic(p->rays != 0);
    ModelFrameKeepNear(p->rays != 0);
    float cam[3];
    for (int i = 0; i < 3; ++i) cam[i] = -(p->view[12] * p->view[i * 4] + p->view[13] * p->view[i * 4 + 1] + p->view[14] * p->view[i * 4 + 2]);
    float hour = 0;                          // of day, as SkyState::time
    if (SkyTimeOfDay(&hour)) {               // windows open and close
        static double was = 0;
        const double now = NowMs();
        DoorsFrame(p->view, g_highDetail);
        DoorsHave(c->doorModels);
        WindowsFrame(hour, now - was < 250 ? (now - was) / 1000 : 0.25, g_previews > 0);
        was = now;
    }
    if (slot) {                              // before what only casts shadows, of which there may be too many: a painted window left out is a hole
        const float ahead[3] = {p->view[2], p->view[6], p->view[10]};
        p->instanceCount += WindowsPainted(slot + p->instanceCount, kG2MaxInstances - p->instanceCount, cam, ahead, LightLut(0));
    }
    const FarView trees = {{cam[0], cam[1], cam[2]}, p->view, p->proj, LightLut(0), own, g_hero ? g_hero() : nullptr};
    g_farTrees = slot && vobs != UINT32_MAX ? RayVobFar(slot, vobs, p->instanceCount, kG2MaxInstances - kSlotsNear, reach, trees) : 0;
    p->instanceCount += g_farTrees;
    const double before = NowMs();
    g_farCreatures = RayVobCreatures(reach > 0 || own ? (std::min)(CreatureRange(), (std::max)(reach, kTreesAsTheGame)) : 0, trees);   // they exist no farther away than that
    g_creatureCost.ms += NowMs() - before; ++g_creatureCost.frames;
    if (p->rays) {   // Phase 3: what is out of view still casts shadows, and flames without a light get one
        g_rayObjects = slot ? RayVobsCommit(slot + p->instanceCount, kG2MaxInstances - p->instanceCount, cam) : 0;
        p->instanceCount += g_rayObjects;
        if (slot && p->instanceCount < kG2MaxInstances - kSlotsWindows)
            p->instanceCount += RayVobFarBehind(slot + p->instanceCount, kG2MaxInstances - kSlotsWindows - p->instanceCount, reach, trees);
        static WorldLight flames[256];
        g_rayFlames = RayFlames(flames, 256, cam);
        DynLightsFlames(flames, g_rayFlames);
    } else DynLightsFlames(nullptr, 0);
    if (slot) { WindowsDress(slot, p->instanceCount); DoorsDress(slot, p->instanceCount); }
    WindowsPoses(p->windowClosed, kG2MaxWindows);
    WindowsBoth(c->windowBoth);
    RayVobWindowModels();
    p->clutterDensity = g_clutterDensity;
    p->clutterRadius = g_clutterRadius;
    if (g_clutterDensity > 0) VobFrameClutterMeshes(p->clutterMesh);
    else memset(p->clutterMesh, 0, sizeof(p->clutterMesh));
    // Phase 1D: models with the pose of this frame (read again from the engine at commit)
    uint8_t* ms = g_ops->modelSlot ? g_ops->modelSlot(seq) : nullptr;
    p->modelCount = ms ? ModelFrameCommit((ModelInstance*)ms, (float*)(ms + (size_t)kG2MaxModels * sizeof(ModelInstance)),
                                          (float*)(ms + (size_t)kG2MaxModels * sizeof(ModelInstance) + (size_t)kG2MaxNodes * 48))
                       : 0;
    if (ms) DoorsDressModels((ModelInstance*)ms, p->modelCount, (const float*)(ms + (size_t)kG2MaxModels * sizeof(ModelInstance)));
    // Phase 1E: last frame's inventory previews, rendered into their atlas cells
    uint8_t* ps = g_ops->previewSlot ? g_ops->previewSlot(seq) : nullptr;
    p->previewCount = ps ? PreviewFrameCommit((PreviewInstance*)ps, kG2MaxPreviews) : 0;
    g_previews = p->previewCount;
    uint8_t* es = g_ops->effectSlot ? g_ops->effectSlot(seq) : nullptr;   // Phase 1H: last frame's effects
    // without a sky g2render's picture has holes (water, odd levels) that effects would not show in: the game draws them
    p->effectDraws = es && p->sky.on ? EffectFrameCommit(es, &p->effectVerts) : 0;
    if (es && p->sky.on && EffectFrameEnabled()) p->effectDraws += CauldronsSteam(es, p->effectDraws, &p->effectVerts, p->view, NowMs() / 1000);
    p->glow = g_glow;
    p->highDetail = g_highDetail;
    p->renderScale = g_renderScale;
    p->upscale = UpscaleHere(g_upscale, c->upscalers);
    p->water = g_water ? 1 : 0;
    p->treeWind = g_treeWind;
    p->air = p->rays ? g_air : 0;
    if (AirIsWarm(*p)) g_farFog.color = AirWarm(p->fog.color, p->air, p->sky.rain);
    p->floor = g_floorPlants;
    p->pureRays = p->rays && g_pureRays ? 1 : 0;
    p->waterClear = g_clarity;
    g_frameGenSent = g_frameGen && g_ops->sendBetween && (c->upscalers >> 2 & g_frameGen) && rd::WorldFinal();
    p->frameGen = g_frameGenSent ? 1 : 0;
    if (g_frameGen && !(c->upscalers >> 2 & g_frameGen)) LOG_ONCE("frame generation: not available: %s", g_frameGen == 1 ? c->frameGenNote : "FSR's libraries are not installed");
    if (es) {   // the light of lamps, fires and spells, as it is now
        p->lightCount = DynLightsCommit((WorldLight*)G2SlotLights(es), kG2MaxWorldLights, cam);
    }
    g_modelSum += p->modelCount;
    if (p->modelCount > g_modelMax) g_modelMax = p->modelCount;
    p->fenceWait = g_released;
    p->fenceSignal = g_released + 1;
    const double t0 = NowMs();
    g_sentAt = t0;
    g_ops->send();
    g_outstanding = true;
    g_outSeq = seq;
    g_outSignal = g_released + 1;
    g_released = 0;
    if (g_backingOff) return false;
    if (!g_ops->waitAck((DWORD)patience)) {
        ++g_misses;
        NoteMiss();
        LOG_ONCE("world: g2render missed the %d ms deadline - the stream draws the world in such frames", patience);
        return false;
    }
    g_outstanding = false;
    const double acked = NowMs() - t0;
    const uint64_t release = g_outSignal - 1;   // the game's own queue has to reach this first
    const bool reached = rd::WaitWorldFence(release, acked < patience ? (DWORD)(patience - acked) + 1 : 1);
    const double ownQueue = NowMs() - t0;
    if (!rd::WaitWorldFence(g_outSignal, ownQueue < patience ? (DWORD)(patience - ownQueue) + 1 : 1)) {
        if (g_lateSignals < 40)
            Log("world: late frame: asked after %.1f ms, the game's own queue %s after %.1f ms, given up after %.1f ms", acked,
                reached ? "done" : "still busy", ownQueue, NowMs() - t0);
        g_pendingSignal = g_outSignal;
        g_pendingSince = NowMs();
        g_pendingLogged = false;
        ++g_lateSignals;
        NoteMiss();
        LOG_ONCE("world: g2render acked frame %u but its fence signal did not arrive within %d ms (fence at %llu, want %llu) - "
                 "the stream draws the world until it does", g_outSeq, patience, (unsigned long long)rd::WorldFenceCompleted(),
                 (unsigned long long)g_outSignal);
        return false;
    }
    if (c->rendererWorldSeq != p->worldSeq) {
        LOG_ONCE("world: g2render has not loaded world %u yet - the stream draws the world meanwhile", p->worldSeq);
        return false;
    }
    const double done = NowMs() - t0;
    g_ackSum += acked; g_doneSum += done; ++g_timed;
    if (acked > g_ackMax) g_ackMax = acked;
    if (done > g_doneMax) g_doneMax = done;
    if (!rd::CompositeWorld(g_toGame)) return false;
    if (firstOfLevel) {
        g_settling = true;
        g_settleSince = 0;
        Log("world: the first picture of level %u came after %.0f ms", p->worldSeq, NowMs() - t0);
    }
    PreviewFrameCover();
    ++g_composites;
    ++g_goodFrames;
    g_missesInRow = 0;
    memcpy(g_frameView, d.worldView, sizeof(g_frameView));
    CompareCameraView(d.worldView);
    return true;
}
}  // namespace

bool WorldFrameHoldPicture(double now, uint64_t feedTraffic) {
    constexpr int kQuiet = 6;              // frames in a row without a new texture or mesh
    constexpr double kLongest = 2500;      // ms; somewhere new ones come all the time
    if (!g_settling) return false;
    if (!WorldFrameEnabled() || g_vanilla) { g_settling = false; return false; }
    if (!g_settleSince) { g_settleSince = now; g_settleFrames = 0; g_settleQuiet = 0; g_settleTraffic = ~0ull; }
    ++g_settleFrames;
    g_settleQuiet = feedTraffic == g_settleTraffic ? g_settleQuiet + 1 : 0;
    g_settleTraffic = feedTraffic;
    if (g_settleQuiet < kQuiet && now - g_settleSince < kLongest) return true;
    g_settling = false;
    Log("world: the level's picture is complete after %d frames, %.0f ms - shown from here on", g_settleFrames, now - g_settleSince);
    return false;
}
void WorldFrameSetLevelPatience(double ms) { g_levelPatience = ms; }
void WorldFrameInstall(const WorldLinkOps* ops, int deadlineMs) {
    g_ops = ops ? ops : &kRealOps;
    g_deadline = deadlineMs;
    g_frame = Frame::Idle;
    g_outstanding = false;
    g_pendingSignal = 0;
    g_released = 0;
    g_tw = g_th = 0;
    g_missesInRow = 0;
    g_backingOff = false;
    g_backoffLength = kBackoffMin;
    g_goodFrames = 0;
    g_awaited = 0;
    g_settling = false;
    g_revivedNow = false;
    g_haveDraw = false;
    g_silentFor = g_revivedAt = g_endedAt = 0;
    g_lookedAt = NowMs();
    g_revivals = 0;
}
void WorldFrameSetPatience(double ms, double start) { g_patience = ms; g_startPatience = start; }
void WorldFrameSetReviveClock(double ms) { g_reviveClock = ms; }
bool WorldFrameEnabled() { return g_ops && g_deadline > 0; }

bool WorldFrameDropModelShine(const void* model) {
    const bool composited = g_bspIsWorld && (g_frame == Frame::Composited || (g_afterWorldBsp && g_lastComposited));
    return model && WorldFrameEnabled() && composited && ModelFrameEnabled() && ModelFrameCovers(model);
}
bool WorldFrameDropVobShine(const void* vob, const void* visual) {
    const bool composited = g_bspIsWorld && (g_frame == Frame::Composited || (g_afterWorldBsp && g_lastComposited));
    return WorldFrameEnabled() && composited && VobFrameCoveredVob(vob, visual);
}
bool WorldFrameDropVobDraw(const void* vob, const void* visual, const void* surface) {
    const bool composited = g_bspIsWorld && (g_frame == Frame::Composited || (g_afterWorldBsp && g_lastComposited));
    return WorldFrameEnabled() && composited && VobFrameCoveredSurface(vob, visual, surface);
}

static ModelDrawStats g_modelDraws = {};
static GameDrawStats g_gameDraws = {};
void WorldFrameSetClutter(float density, float radiusM) {
    g_clutterDensity = density > 0 && density <= 50 ? density : 0.0f;
    g_clutterRadius = (radiusM >= 1 && radiusM <= 200 ? radiusM : 120.0f) * 100.0f;
}
bool WorldFrameNoteGameDraw(GameDraw kind) {
    if (kind >= GameDraw::Count || !WorldFrameEnabled() || !g_bspIsWorld) return false;
    if (g_frame != Frame::Composited && !(g_afterWorldBsp && g_lastComposited)) return false;
    ++g_gameDraws.count[(int)kind];
    return true;
}
GameDrawStats WorldFrameGameDrawStats(bool reset) {
    const GameDrawStats s = g_gameDraws;
    if (reset) g_gameDraws = {};
    return s;
}
ModelDrawStats WorldFrameModelDrawStats(bool reset) {
    const ModelDrawStats s = g_modelDraws;
    if (reset) g_modelDraws = {};
    return s;
}
bool WorldFrameDropModelDraw(const void* model, const void* surface, bool blends) {
    if (!model || blends || !WorldFrameEnabled() || !g_bspIsWorld || g_frame != Frame::Composited || !ModelFrameEnabled()) return false;
    const bool drop = surface && ModelFrameCoversSurface(model, surface);
    ++(drop ? g_modelDraws.dropped : g_modelDraws.kept);
    return drop;
}

void WorldFrameCreatureReport() {
    Log("world: %u creatures farther than the game draws them, %.2f ms a frame over %u frames", g_farCreatures,
        g_creatureCost.frames ? g_creatureCost.ms / g_creatureCost.frames : 0.0, g_creatureCost.frames);
    g_creatureCost = {};
}

void WorldFrameBspBegin(bool publishedWorld) {
    if (Revive()) publishedWorld = false;   // this frame is the game's; the level is published again with the next
    g_afterWorldBsp = false;
    g_late = LATE_GAME;
    g_bspIsWorld = publishedWorld;
    g_inWorldBsp = publishedWorld;
    if (!publishedWorld) return;
    VobFrameUncover();   // until this frame's packet commits its instances
    ModelFrameUncover();
    PreviewFrameUncover();
    EffectFrameBegin();
    g_drawSeen = false;
    if (g_backingOff) ++g_backoffAge;
    g_frame = g_forceStream || g_vanilla ? Frame::Stream : Frame::Idle;
    g_forceStream = false;
    if (++g_frames % 3600 == 0 || g_frames == 300) {
        Log("world: %u frames: %u composited, %u deadline misses, %u late fence signals; g2render answer avg %.1f max %.1f ms, "
            "done avg %.1f max %.1f ms; models per packet avg %.1f max %u; model draws left to g2render %u, kept by the game %u",
            g_frames, g_composites, g_misses, g_lateSignals,
            g_timed ? g_ackSum / g_timed : 0.0, g_ackMax, g_timed ? g_doneSum / g_timed : 0.0, g_doneMax,
            g_timed ? (double)g_modelSum / g_timed : 0.0, g_modelMax, g_modelDraws.dropped, g_modelDraws.kept);
        g_modelDraws = {};
        Log("rays: %u objects out of view, %u flames near; %u trees and objects, %u creatures farther than the game draws them", g_rayObjects, g_rayFlames, g_farTrees, g_farCreatures);
        {
            const GameDrawStats gs = WorldFrameGameDrawStats(true);
            Log("world: 3D draws the game still made on composited frames: models %u, objects %u, see-through objects %u, "
                "world %u, see-through world %u, other 3D (sky, particles, effects) %u",
                gs.count[0], gs.count[1], gs.count[2], gs.count[3], gs.count[4], gs.count[5]);
            CensusReport();
            Probe1EEffectReport();
        }
        g_modelSum = 0;
        g_modelMax = 0;
        g_ackSum = g_ackMax = g_doneSum = g_doneMax = 0;
        g_timed = 0;
        LightLogTables();
        LightDiagRequest();
    }
}
void WorldFrameBspEnd() {
    g_inWorldBsp = false;
    if (!g_bspIsWorld) { g_lastComposited = false; g_bspIsWorld = true; return; }
    if (g_frame == Frame::Idle && g_haveDraw && WorldFrameEnabled()) {   // no level polygon in view (looking at the sky): still our frame
        WorldDrawInfo d = g_lastDraw;
        float v[16];
        if (ActiveCameraView(v)) memcpy(d.worldView, v, sizeof(v));
        g_lastDraw = d;
        g_drawSeen = true;
        VobFrameSetView(d.worldView);
        ModelFrameSetView(d.worldView);
        if (StartFrame(d)) g_frame = Frame::Composited;
        else { VobFrameUncover(); ModelFrameUncover(); }
    }
    static uint32_t s_switches = 0;
    if (g_lastComposited != (g_frame == Frame::Composited) && s_switches < 60) {
        ++s_switches;
        Log("world: from here on %s draws the level", g_lastComposited ? "the game" : "g2render");
    }
    g_lastComposited = g_frame == Frame::Composited;
    g_afterWorldBsp = true;
    g_frame = Frame::Idle;
    ProfileScope prof(kProfWorldEnd);
    if (LightDumpActive()) { EffectFrameDump(); DynLightsDump(); }
    LightFrameEnd();
}
bool WorldFrameInWorldBsp() { return g_inWorldBsp; }
bool WorldFrameAfterWorldBsp() { return g_afterWorldBsp; }
bool WorldFrameLevelShown() { return g_afterWorldBsp ? g_lastComposited : g_inWorldBsp && g_bspIsWorld && g_frame == Frame::Composited; }
bool WorldFrameLastComposited() { return g_lastComposited; }
void WorldFrameForceStreamOnce() { g_forceStream = true; }
void WorldFrameSetVanilla(bool on) {
    g_vanilla = on;
    TextureFeedPause(on);
    MeshFeedPause(on);
}
bool WorldFrameVanilla() { return g_vanilla; }

bool WorldFrameOnDraw(const WorldDrawInfo& d) {
    // blending on with ONE/ZERO blends nothing (the engine draws alpha-tested foliage so): g2render covers those too
    const bool blends = d.blend && !(d.srcBlend == 2 && d.dstBlend == 1);
    // late: water, with a second, shining texture, and solid polygons that shine (iron pipes). Those are in the level's picture already;
    // the game's own would fight with it wherever its depth is upscaled
    if (d.fvf == 0x252 && !d.inBsp && (g_afterWorldBsp || WorldFrameLevelShown())) {
        const bool on = WorldFrameEnabled() && WorldFrameLevelShown();
        if (!blends) { g_late = LATE_SOLID; return on; }
        if (g_late == LATE_SOLID && d.onTop) return on;
        // the first pass (source alpha over what is there) has the material's texture; detail and shine passes have others
        if (d.srcBlend == 5 && d.dstBlend == 6) g_late = d.waterTex ? LATE_WATER : LATE_GAME;
        return g_late == LATE_WATER && g_water && on;
    }
    // level polygons with a detail texture or shine (waterfalls): g2render has drawn them with the level, so all their passes
    // go. Water is blended and comes after the level.
    if (d.fvf == 0x252) return WorldFrameEnabled() && d.inBsp && g_bspIsWorld && g_frame == Frame::Composited;
    if (!WorldFrameEnabled() || !d.inBsp || !g_bspIsWorld || blends || !IsWorldFvf(d.fvf)) return false;
    if (d.alphaRef) g_alphaRef = d.alphaRef;
    if (d.fog.enabled && (d.fog.color & 0xFFFFFF)) g_openFog = d.fog.color;
    const int set = d.fvf == 0x242 ? 1 : 0;
    g_texOp[set][0] = d.colorOp[0];
    g_texOp[set][1] = d.colorOp[1];
    g_texSrc[set][0] = d.texCoordIndex[0] == 1 ? 2 : 1;
    g_texSrc[set][1] = d.texCoordIndex[1] == 1 ? 2 : 1;
    VobFrameSetView(d.worldView);   // vob draws of this frame are moved to world space with it
    ModelFrameSetView(d.worldView);
    if (g_frame == Frame::Composited) return true;
    if (!g_drawSeen) { g_lastDraw = d; g_haveDraw = g_drawSeen = true; }
    if (g_frame == Frame::Stream) return false;
    g_frame = StartFrame(d) ? Frame::Composited : Frame::Stream;
    if (g_frame == Frame::Stream) { VobFrameUncover(); ModelFrameUncover(); }   // g2render's are not on screen
    return g_frame == Frame::Composited;
}

// g2render sets up the graphics card, DLSS and FSR as soon as it knows which card: in the game's menu, not after loading.
void TellCard() {
    ControlBlock* c = WorldFrameEnabled() && g_ops->alive() ? g_ops->control() : nullptr;
    if (!c || c->adapterLuidLo || !rd::DeviceAlive()) return;
    const uint64_t luid = rd::AdapterLuid();
    c->adapterLuidHi = (int32_t)(luid >> 32);
    MemoryBarrier();
    c->adapterLuidLo = (uint32_t)luid;
}
void WorldFrameOnPresent() {
    g_afterWorldBsp = false;
    TellCard();
    // not while g2render may still signal: rd's release must come after (above) g2render's last signal
    if (!WorldFrameEnabled() || !rd::WorldColor() || g_outstanding || g_pendingSignal || g_released) return;
    g_released = rd::ReleaseWorldTargets();
}

void WorldFrameSetLook(bool filmic, float exposure) { g_look = filmic ? 1u : 0u; g_exposure = exposure > 0 ? exposure : 1.0f; }
bool WorldFrameEffect(const EffectInput& in, const float viewport[4]) {
    if (!EffectFrameEnabled() || !WorldFrameEnabled() || !g_afterWorldBsp || !g_drawSeen) return false;
    EffectCamera c;
    memcpy(c.view, g_lastDraw.worldView, sizeof(c.view));
    memcpy(c.proj, g_lastDraw.proj, sizeof(c.proj));
    memcpy(c.viewport, g_lastDraw.viewport, sizeof(c.viewport));
    for (int i = 0; i < 4; ++i) if (viewport[i] != c.viewport[i]) return false;   // an item's own little world
    return EffectFrameNote(in, c) && g_lastComposited;
}
bool WorldFrameIsFall(uint32_t fvf, bool waterTex) {
    return waterTex && fvf == 0x142 && g_water && WorldFrameEnabled() && (g_afterWorldBsp || WorldFrameLevelShown());
}
bool WorldFrameWaterSheet(const EffectInput& in, const float viewport[4]) {
    if (!g_sunken || !g_water || !WorldFrameEnabled() || !WorldFrameLevelShown() || in.texId || in.zEnable || !in.blend || in.fvf != 0x144 || !in.verts || in.count < 3) return false;
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (uint32_t i = 0; i < in.count; ++i) {
        float at[2];
        uint32_t c;
        memcpy(at, in.verts + i * 28, 8);
        memcpy(&c, in.verts + i * 28 + 16, 4);
        const uint32_t r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
        if (r >= g && r >= b) return false;          // a fade to black or a flash, not water
        for (int k = 0; k < 2; ++k) { lo[k] = (std::min)(lo[k], at[k]); hi[k] = (std::max)(hi[k], at[k]); }
    }
    for (int k = 0; k < 2; ++k) if (lo[k] > viewport[k] + 2 || hi[k] < viewport[k] + viewport[k + 2] - 2) return false;
    return true;
}
void WorldFrameZoom(float times, const float at[3]) { g_zoom = times; memcpy(g_zoomAt, at, sizeof(g_zoomAt)); }
void WorldFrameSetHero(const void* (*hero)()) { g_hero = hero; }
void WorldFrameSetRays(uint32_t quality) { g_rays = quality; }
uint32_t WorldFrameRayQuality() { return g_rays; }
void WorldFrameSetWater(bool on) { g_water = on; }
void WorldFrameSetUpscale(uint32_t upscale) { g_upscale = upscale; }
bool WorldFrameSeeFar(FramePacket* p, float reach, float hazeEnds, float toGame[2]) {
    toGame[0] = 0; toGame[1] = 1;
    const float k = hazeEnds > 0 ? reach / hazeEnds : 0, a = p->proj[10], b = p->proj[14];
    if (!(k > 1) || !p->sky.on || !(a > 1) || !(b < 0)) return false;
    const float nearZ = -b / a;
    float farZ = -b / (a - 1) * k;
    if (!(farZ < 100000)) farZ = 100000;
    if (!(farZ > nearZ * 2)) return false;
    p->proj[10] = farZ / (farZ - nearZ);
    p->proj[14] = -nearZ * p->proj[10];
    toGame[1] = b / p->proj[14];                     // both are a + b / z
    toGame[0] = a - toGame[1] * p->proj[10];
    if (p->fog.enabled && p->fog.end > p->fog.start) {
        p->fog.end *= k; p->fog.start *= sqrtf(k);
        if (p->fog.end > farZ * 0.97f) p->fog.end = farZ * 0.97f;   // complete before the land ends
        if (p->fog.start > p->fog.end * 0.9f) p->fog.start = p->fog.end * 0.9f;
    }
    return true;
}
void WorldFrameGameFog(float* start, float* end, uint32_t* color) {
    if (!g_bspIsWorld || !(g_frame == Frame::Composited || (g_afterWorldBsp && g_lastComposited))) return;
    if (*start != g_gameFog.start || *end != g_gameFog.end) return;   // a haze of its own
    if (((*color ^ g_gameFog.color) & 0xFFFFFF) == 0) *color = (*color & 0xFF000000u) | (g_farFog.color & 0xFFFFFF);
    if (g_seesFar) { *start = g_farFog.start; *end = g_farFog.end; }
}
void WorldFrameSetTreeDistance(float cm) { g_treeReach = cm > 0 && cm <= 100000 ? cm : 0; }
float WorldFrameTreeDistance() { return g_treeReach; }
void WorldFrameSetFloor(float amount) { g_floorPlants = amount >= 0 && amount <= 4 ? amount : 1.0f; }
float WorldFrameAir() { return g_air; }
bool WorldFramePureRays() { return g_pureRays; }
float WorldFrameClarity() { return g_clarity; }
void WorldFrameSetPureRays(bool on) { g_pureRays = on; }
void WorldFrameSetClarity(float clear) { g_clarity = clear >= 0.2f && clear <= 10 ? clear : 1.0f; }
float WorldFrameClutter() { return g_clutterDensity; }
float WorldFrameGlow() { return g_glow; }
bool WorldFrameWater() { return g_water; }
float WorldFrameClutterRadius() { return g_clutterRadius / 100; }
float WorldFrameTreeWind() { return g_treeWind; }
bool WorldFrameFilmic() { return g_look & 1; }
void WorldFrameSetAir(float amount) { g_air = amount >= 0 && amount <= 4 ? amount : 1.0f; }
void WorldFrameSetTreeWind(float scale) { g_treeWind = scale >= 0 && scale <= 10 ? scale : 1.0f; }
uint32_t WorldFrameUpscalers(const char** note) {
    const ControlBlock* c = g_ops && g_ops->alive() ? g_ops->control() : nullptr;
    if (note) *note = c ? c->frameGenNote : "";
    return c ? c->upscalers : 0;
}
void WorldFrameSetFrameGen(uint32_t mode) {
    g_frameGen = mode <= 2 ? mode : 0;
    g_betweenMisses = g_betweenPause = 0;
}
uint32_t WorldFrameFrameGen() { return g_frameGen; }
uint32_t FrameGenFromName(const char* mode) { return !_stricmp(mode, "dlss") ? 1 : !_stricmp(mode, "fsr") ? 2 : 0; }
uint64_t WorldFrameBetween() {
    if (!WorldFrameEnabled() || !g_frameGenSent || !g_lastComposited || g_frame == Frame::Stream || g_outstanding || g_pendingSignal || g_released) return 0;
    g_frameGenSent = false;                       // once a frame
    if (g_betweenPause > 0) { --g_betweenPause; return 0; }
    ControlBlock* c = g_ops->alive() ? g_ops->control() : nullptr;
    const uint64_t wait = c ? rd::ReleaseFinal() : 0;
    if (!wait) return 0;
    c->betweenMode = g_frameGen;
    c->betweenWait = wait;
    c->betweenSignal = wait + 1;
    c->betweenMade = 0;
    g_ops->sendBetween();
    if (!g_ops->waitBetween((DWORD)Deadline())) {   // it may still read the picture: no packet until its signal
        g_pendingSignal = wait + 1;
        g_pendingSince = NowMs();
        g_pendingLogged = false;
        if (++g_betweenMisses >= 3) {
            Log("frame generation: g2render does not answer in time - paused for 600 frames");
            g_betweenMisses = 0;
            g_betweenPause = 600;
        }
        return 0;
    }
    g_betweenMisses = 0;
    g_released = wait + 1;                          // the next packet waits for that signal, not for one of ours
    return c->betweenMade ? wait + 1 : 0;
}
uint32_t UpscaleFromNames(const char* mode, const char* quality, uint32_t model) {
    static const char* const kModes[] = {"off", "dlss", "fsr"};
    static const char* const kQualities[] = {"native", "quality", "balanced", "performance", "ultra"};
    uint32_t m = 3, q = 0;
    for (uint32_t i = 0; i < 3; ++i) if (_stricmp(mode, kModes[i]) == 0) m = i;
    for (uint32_t i = 0; i < 5; ++i) if (_stricmp(quality, kQualities[i]) == 0) q = i;
    return m ? G2Upscale(m, q, model) : 0;
}
void WorldFrameSetRenderScale(float scale) { g_renderScale = scale > 0 && scale < 1 ? scale : 0; }
void WorldFrameSetHighDetail(bool on) { g_highDetail = on; }
void WorldFrameSetGlow(float strength) { g_glow = strength >= 0 && strength <= 4 ? strength : 1.0f; }
uint32_t WorldFrameComposites() { return g_composites; }
