#include "cauldron.h"
#include <algorithm>
#include <math.h>
#include <string.h>
#include <unordered_map>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "common.h"
#include "g2_addresses.h"
#include "model_probe.h"
#include "ray_vobs.h"
#include "vob_probe.h"
#include "world_dump.h"

namespace {
struct Shape { float broth[3]; float radius; uint32_t color; };                 // in the model's space, cm
constexpr Shape kHanging = {{0, -46, -5}, 33, 0x4A7C5E}, kStanding = {{0, 71, 71}, 36, 0x5C7A80};   // OC_FIREPLACE_V5, CAULDRON_OC
constexpr float kReach = 230;                                                   // cm from the player to its middle, as for windows

float Across(const float* a, const float* b) { const float x = a[0] - b[0], z = a[2] - b[2]; return sqrtf(x * x + z * z); }
// What belongs to a pot's fire: under it and around the logs
bool Belongs(const Pot& p, const PotThing& t) {
    const float *at = t.world + 12, away = Across(at, p.hearth), over = at[1] - p.broth[1], up = at[1] - p.hearth[1];
    if (up < -60) return false;
    switch (t.role) {
    case PotRole::Flame: return away < 110 && over < -10;
    case PotRole::Effect: return away < 110 && over < 30;     // smoke, and the bubbles on the broth
    case PotRole::Light: return away < 130 && over < 60;
    case PotRole::Glow: return away < 260 && over < 60;
    case PotRole::Sound: return away < 130 && over < 80;
    case PotRole::MobFire: return away < 60 && over < -10;
    default: return false;
    }
}
// A glow is of the flame or lamp nearest to it, which may be a candle beside the pot
bool AnothersGlow(const Pot& p, const PotThing& glow, const std::vector<PotThing>& things) {
    auto away = [&](const float* at) { const float d = Across(at, glow.world + 12), y = at[1] - glow.world[13]; return d * d + y * y; };
    for (const PotThing& t : things)
        if ((t.role == PotRole::Flame || t.role == PotRole::Light) && !Belongs(p, t) && away(t.world + 12) < away(p.hearth)) return true;
    return false;
}
}  // namespace

void PotsFind(const std::vector<PotThing>& things, std::vector<Pot>* out) {
    out->clear();
    for (const PotThing& t : things) {
        if (t.role != PotRole::HangingPot && t.role != PotRole::StandingPot) continue;
        const Shape& s = t.role == PotRole::HangingPot ? kHanging : kStanding;
        Pot p = {t.vob};
        for (int k = 0; k < 3; ++k) p.broth[k] = t.world[12 + k] + s.broth[0] * t.world[k] + s.broth[1] * t.world[4 + k] + s.broth[2] * t.world[8 + k];
        p.radius = s.radius; p.color = s.color;
        memcpy(p.hearth, p.broth, sizeof(p.hearth));
        p.hearth[1] -= 100;
        float best = 95;
        for (const PotThing& h : things) {
            const float d = Across(h.world + 12, p.broth), under = p.broth[1] - h.world[13];
            if ((h.role != PotRole::Hearth && h.role != PotRole::MobFire) || d >= best || under < 40 || under > 200) continue;
            best = d; p.logs = true;
            memcpy(p.hearth, h.world + 12, sizeof(p.hearth));
        }
        for (const PotThing& f : things)
            if ((f.role == PotRole::Flame || f.role == PotRole::MobFire) && Belongs(p, f)) { p.logs = true; p.burns = p.burns || f.on; }
        out->push_back(p);
    }
}
const Pot* PotAtHand(const std::vector<Pot>& pots, const WindowHand& h) {
    const Pot* found = nullptr;
    float best = kReach;
    const float len = sqrtf(h.ahead[0] * h.ahead[0] + h.ahead[2] * h.ahead[2]);
    for (const Pot& p : pots) {
        const float d = Across(p.broth, h.at), dot = (p.broth[0] - h.at[0]) * h.ahead[0] + (p.broth[2] - h.at[2]) * h.ahead[2];
        if (!p.logs || d >= best || fabsf(p.broth[1] - h.at[1]) > 200 || dot < 0.5f * d * len) continue;
        best = d; found = &p;
    }
    return found;
}
void PotSwitch(const Pot& p, const std::vector<PotThing>& things, const PotEngine& engine) {
    if (!p.logs) return;
    const bool on = !p.burns;
    bool fire = false;
    const PotThing* mob = nullptr;
    for (const PotThing& t : things) {
        if (!Belongs(p, t) || (t.role == PotRole::Glow && AnothersGlow(p, t, things))) continue;
        if (t.role == PotRole::MobFire) { mob = &t; continue; }
        fire = fire || t.role == PotRole::Flame;
        if (t.on != on) engine.set(t, on);
    }
    if (mob && mob->on != on) engine.set(*mob, on);           // last: it takes its flames out of the world with it
    if (on && !mob && !fire) { const float at[3] = {p.hearth[0], p.hearth[1] - 19, p.hearth[2]}; engine.kindle(p.vob, at); }   // as deep as the levels' own fires lie
}

void PotsKeepDark(const std::vector<Pot>& pots, const std::vector<PotThing>& things, const PotEngine& engine) {
    for (const Pot& p : pots) {
        if (p.burns || !std::any_of(things.begin(), things.end(), [&](const PotThing& t) { return t.role == PotRole::Flame && Belongs(p, t); })) continue;
        for (const PotThing& t : things)
            if (t.on && Belongs(p, t) && (t.role == PotRole::Light || (t.role == PotRole::Glow && !AnothersGlow(p, t, things)))) engine.set(t, false);
    }
}

// ---- steam
namespace {
struct Steam { Pot pot; float amount; };
std::unordered_map<void*, Steam> g_steam;
constexpr int kPuffs = 16;
constexpr float kLife = 3.6f;                                 // s
float Rnd(uint32_t n) { n = (n ^ 61) ^ (n >> 16); n *= 9; n ^= n >> 4; n *= 0x27d4eb2d; n ^= n >> 15; return (n & 0xFFFF) / 65536.0f; }
}  // namespace
void SteamStep(const std::vector<Pot>& pots, float seconds) {
    for (auto i = g_steam.begin(); i != g_steam.end();) {     // gone, or too far away to matter
        const bool there = std::any_of(pots.begin(), pots.end(), [&](const Pot& p) { return p.vob == i->first; });
        i = there ? std::next(i) : g_steam.erase(i);
    }
    for (const Pot& p : pots) {
        if (!p.burns && !g_steam.count(p.vob)) continue;
        Steam& s = g_steam.try_emplace(p.vob, Steam{p, 0}).first->second;
        s.pot = p;
        s.amount = std::max(0.0f, std::min(1.0f, s.amount + (p.burns ? seconds / 4 : -seconds / 3)));   // the water has to get hot
        if (!p.burns && s.amount <= 0) g_steam.erase(p.vob);
    }
}
uint32_t SteamPut(uint8_t* slot, uint32_t draws, uint32_t* verts, const float view[16], double time) {
    const float right[3] = {view[0], view[4], view[8]}, up[3] = {view[1], view[5], view[9]};
    std::vector<std::pair<float, const Steam*>> order;
    for (const auto& s : g_steam) {
        const float* b = s.second.pot.broth;
        const float z = b[0] * view[2] + b[1] * view[6] + b[2] * view[10] + view[14];
        if (s.second.amount > 0 && z > -200 && z < 6000) order.push_back({z, &s.second});
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    EffectVertex* const v = (EffectVertex*)(slot + kG2MaxEffectDraws * sizeof(EffectDraw));
    uint32_t added = 0;
    for (const auto& o : order) {
        const Pot& p = o.second->pot;
        if (draws + added >= kG2MaxEffectDraws || *verts + kPuffs * 6 > kG2MaxEffectVerts) break;
        const float far_ = std::max(0.0f, std::min(1.0f, (6000 - o.first) / 1500));
        const uint32_t first = *verts, own = (uint32_t)(int)(p.broth[0] * 3 + p.broth[2] * 7);
        uint32_t color = 0;                                   // the broth's, as bright as steam is
        const float top = (float)std::max(p.color >> 16 & 255, std::max(p.color >> 8 & 255, p.color & 255));
        for (int k = 16; k >= 0; k -= 8) color = color << 8 | (uint32_t)((0.72f * (p.color >> k & 255) / top + 0.28f) * 255);
        for (int i = 0; i < kPuffs; ++i) {
            const double turn = time / kLife + i / (double)kPuffs + Rnd(own + i) * 0.05;
            const uint32_t seed = own * 31 + i * 101 + (uint32_t)(long long)floor(turn) * 7919;
            const float t = (float)(turn - floor(turn)), a = Rnd(seed) * 6.2832f, r = sqrtf(Rnd(seed + 1)) * p.radius * 0.75f;
            const float rise = 105 * (1.5f * t - 0.5f * t * t) * (0.75f + 0.5f * Rnd(seed + 2)), size = (9 + 27 * t) * (0.8f + 0.4f * Rnd(seed + 3));
            const float sway = 9 * t, lean = a + 1.6f * t;
            const float at[3] = {p.broth[0] + cosf(a) * r * (1 - 0.35f * t) + cosf(lean) * sway, p.broth[1] + 3 + rise, p.broth[2] + sinf(a) * r * (1 - 0.35f * t) + sinf(lean) * sway};
            const float thick = std::min(1.0f, t * 5) * (1 - t) * (1 - 0.5f * t) * o.second->amount * far_;
            const uint32_t c = (uint32_t)(thick * 255) << 24 | color;
            const float turned = a * 3 + (Rnd(seed + 4) - 0.5f) * 1.5f * t, co = cosf(turned), si = sinf(turned);
            static const float q[6][2] = {{-1, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, 1}, {1, -1}};
            for (const auto& e : q) {
                EffectVertex& w = v[(*verts)++];
                const float x = (e[0] * co - e[1] * si) * size, y = (e[0] * si + e[1] * co) * size;
                for (int k = 0; k < 3; ++k) w.pos[k] = at[k] + right[k] * x + up[k] * y;
                w.color = c; w.soft = 14;
                w.uv[0] = e[0] + 8 * (float)(seed % 13); w.uv[1] = e[1];
            }
        }
        ((EffectDraw*)slot)[draws + added++] = {0, first, *verts - first, 5, 6, EFFECT_PUFF | EFFECT_FOG, {}};
    }
    return added;
}

// ---- the game
namespace {
bool g_known = false;
void* g_asked = nullptr;                                      // the pot to switch, by the next CauldronsOnFrame
std::unordered_map<const void*, PotRole> g_roles;             // of the visuals seen lately
double g_rolesAt = 0;
std::vector<Pot> g_pots;                                      // those near the camera, twice a second

template <class T> bool Get(const void* p, size_t off, T* v) {
    __try { memcpy(v, (const uint8_t*)p + off, sizeof(T)); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool Begins(const char* name, const char* with) { return !_strnicmp(name, with, strlen(with)); }
PotRole RoleOfVisual(const void* visual) {
    char kind[64] = {}, name[96] = {};
    const void* vtable = nullptr;
    if (!Get(visual, 0, &vtable) || !VtableRttiName(vtable, kind, sizeof(kind))) return PotRole::None;
    if (!strcmp(kind, ".?AVzCParticleFX@@")) return RayIsFlame(visual) ? PotRole::Flame : PotRole::Effect;
    if (!strcmp(kind, ".?AVzCProgMeshProto@@")) {
        if (!ReadZString((const uint8_t*)visual + 0x10, name, sizeof(name))) return PotRole::None;
        return Begins(name, "OC_FIREPLACE_V5") ? PotRole::HangingPot : Begins(name, "NW_MISC_FIREPLACE_") ? PotRole::Hearth : PotRole::None;
    }
    if (strcmp(kind, ".?AVzCModel@@")) return PotRole::None;
    ModelProtoName(visual, name, sizeof(name));
    return Begins(name, "CAULDRON_OC") ? PotRole::StandingPot : Begins(name, "FIREPLACE_GROUND") ? PotRole::Hearth : PotRole::None;
}
bool IsFireSound(const void* vob) {
    char name[64] = {};
    if (!ReadZString((const uint8_t*)vob + g2::Sound_Name, name, sizeof(name))) return false;
    _strupr_s(name);
    return strstr(name, "FIRE") || strstr(name, "COULDRON") || strstr(name, "CAULDRON");
}
// In someone's hand, on an item, or a spell's: not a fire of the place. The object's node in the world's tree: parent, first child, next, previous, object
bool Carried(void* vob) {
    char kind[64];
    const void* node = nullptr;
    if (!Get(vob, g2::Vob_TreeNode, &node)) return false;
    for (int k = 0; k < 8 && vob; ++k) {
        const void* vtable = nullptr;
        if (Get(vob, 0, &vtable) && VtableRttiName(vtable, kind, sizeof(kind)) && (!strcmp(kind, ".?AVoCNpc@@") || !strcmp(kind, ".?AVoCItem@@") || !strcmp(kind, ".?AVoCVisualFX@@"))) return true;
        if (!node || !Get(node, 0, &node) || !node || !Get(node, 16, &vob)) return false;
    }
    return false;
}
void Look(void* ctx, void* vob, const void* visual) {
    PotThing t = {vob, PotRole::None, {}, false};
    uintptr_t vtable = 0;
    if (!Get(vob, 0, &vtable)) return;
    if (vtable == g2::zCVobLight_vtable) {
        uint32_t info = 0, c = 0;
        float range = 0;
        if (!Get(vob, g2::Light_Info, &info) || !Get(vob, g2::Light_Color, &c) || !Get(vob, g2::Light_Range, &range)) return;
        if ((c >> 16 & 255) * 10 < (c & 255) * 12) return;    // cold ones are not a fire's
        t.role = info & 1 ? PotRole::Glow : PotRole::Light;
        t.on = range > 1;
    } else if (vtable == g2::zCVobSound_vtable || vtable == g2::zCVobSoundDaytime_vtable) {
        uint8_t flags = 0;
        if (!IsFireSound(vob) || !Get(vob, g2::Sound_Flags, &flags)) return;
        t.role = PotRole::Sound;
        t.on = (flags & g2::Sound_Wanted) != 0;
    } else if (vtable == g2::oCMobFire_vtable) {
        int state = 0;
        if (!Get(vob, g2::Mob_State, &state)) return;
        t.role = PotRole::MobFire;
        t.on = state != 0;
    } else {
        if (!visual) return;
        auto i = g_roles.find(visual);
        if (i == g_roles.end()) i = g_roles.emplace(visual, RoleOfVisual(visual)).first;
        uint32_t flags = 0;
        if (i->second == PotRole::None || !Get(vob, g2::Vob_Flags, &flags)) return;
        t.role = i->second;
        t.on = (flags & 1) != 0;                              // showVisual
    }
    if ((t.role == PotRole::Flame || t.role == PotRole::Effect || t.role == PotRole::Light) && Carried(vob)) return;
    float m[16];
    if (!Get(vob, g2::Vob_TrafoObjToWorld, &m)) return;
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) t.world[4 * r + c] = m[4 * c + r];
    ((std::vector<PotThing>*)ctx)->push_back(t);
}
const std::vector<PotThing>& Things(bool nearOnly, bool fresh = false) {   // fresh: something is about to be switched
    static std::vector<PotThing> found;
    found.clear();
    const double now = NowMs();
    if (fresh || now - g_rolesAt > 10000) { g_roles.clear(); g_rolesAt = now; }   // a visual's place in memory may be another's by now
    RayVobEach(&Look, &found, nearOnly);
    return found;
}
void Trigger(void* vob, bool on) {                            // zCEventMan's messages, straight: OnTrigger, OnUntrigger (other, instigator)
    void** const vt = *(void***)vob;
    ((void(__fastcall*)(void*, void*, void*, void*))vt[on ? 4 : 5])(vob, nullptr, nullptr, nullptr);
}
void SetThing(const PotThing& t, bool on) {
    uint8_t* const p = (uint8_t*)t.vob;
    switch (t.role) {
    case PotRole::Light: {                                    // OnUntrigger does nothing to one that it holds for off, as after loading a save
        const bool wanted = (*(uint32_t*)(p + g2::Light_Info) & 0x20) != 0;
        if (wanted != on) Trigger(p, on);
        else *(float*)(p + g2::Light_Range) = on ? *(float*)(p + g2::Light_RangeFull) : 0;
        break;
    }
    case PotRole::Glow:                                       // the game does not switch these: what its own function does to the others
        *(float*)(p + g2::Light_Range) = on ? *(float*)(p + g2::Light_RangeFull) : 0;
        *(uint32_t*)(p + g2::Light_Info) = on ? *(uint32_t*)(p + g2::Light_Info) | 0x20 : *(uint32_t*)(p + g2::Light_Info) & ~0x20u;
        break;
    case PotRole::Sound: case PotRole::MobFire: Trigger(p, on); break;
    case PotRole::Flame: case PotRole::Effect: *(uint32_t*)(p + g2::Vob_Flags) = (*(uint32_t*)(p + g2::Vob_Flags) & ~1u) | (on ? 1 : 0); break;
    default: break;
    }
}
// A fire where there was none: the one the game's own hearths light (oCMobFire::OnTrigger), as a child of the pot
void Kindle(void* pot, const float at[3]) {
    using Fn1 = void(__fastcall*)(void*, void*, void*);
    using Fn2 = void(__fastcall*)(void*, void*, void*, int);
    void* const world = *(void**)((uint8_t*)pot + g2::Vob_HomeWorld);
    if (!world) return;
    static char text[] = "\1FIRETREE_MEDIUM.ZEN";             // zSTRING: before its text stands how many share it. This one is never freed
    struct { uint32_t vtable, alloc; const char* ptr; uint32_t len, room; } name = {*(uint32_t*)((uint8_t*)pot + 0x10), 0, text + 1, sizeof(text) - 2, sizeof(text) - 2};
    text[0] = 1;
    void** const vt = *(void***)world;
    if ((uintptr_t)vt[6] != g2::oCWorld_MergeVobSubtree) { Log("cauldrons: another kind of world: no fire lit"); return; }
    uint8_t* const fire = (uint8_t*)((void*(__fastcall*)(void*, void*, void*, void*, int))vt[6])(world, nullptr, &name, nullptr, 0);
    if (!fire) { Log("cauldrons: the game has no FIRETREE_MEDIUM.ZEN"); return; }
    ((Fn2)g2::zCVob_AddRefSubtree)(fire, nullptr, nullptr, 1);
    if (void* const in = *(void**)(fire + g2::Vob_HomeWorld)) ((Fn1)(*(void***)in)[14])(in, nullptr, fire);   // RemoveVobSubtree
    float to[3] = {at[0], at[1], at[2]};
    ((Fn1)g2::zCVob_SetPositionWorld)(fire, nullptr, to);
    if (!*(void**)(fire + g2::Vob_HomeWorld)) ((void(__fastcall*)(void*, void*, void*, void*))g2::zCWorld_AddVobAsChild)(world, nullptr, fire, pot);
    ((Fn1)g2::zCVob_ReleaseSubtree)(fire, nullptr, nullptr);
    // its light lies as deep as its embers, in the ground: rays from there reach nothing. Up into the flames, over the logs
    for (const PotThing& t : Things(false, true))
        if (t.role == PotRole::Light && Across(t.world + 12, to) < 5 && fabsf(t.world[13] - to[1]) < 5) {
            float up[3] = {t.world[12], t.world[13] + 45, t.world[14]};
            ((Fn1)g2::zCVob_SetPositionWorld)(t.vob, nullptr, up);
        }
    Log("cauldrons: a fire lit at %.0f %.0f %.0f", to[0], to[1], to[2]);
}
const PotEngine kGame = {&SetThing, &Kindle};
}  // namespace

void CauldronsInstall() {
    const struct { uintptr_t at; const uint8_t* head; size_t len; } known[] = {
        {g2::oCWorld_MergeVobSubtree, g2::oCWorld_MergeVobSubtree_head, sizeof(g2::oCWorld_MergeVobSubtree_head)},
        {g2::zCVob_AddRefSubtree, g2::zCVob_AddRefSubtree_head, sizeof(g2::zCVob_AddRefSubtree_head)},
        {g2::zCVob_ReleaseSubtree, g2::zCVob_ReleaseSubtree_head, sizeof(g2::zCVob_ReleaseSubtree_head)},
        {g2::zCVob_SetPositionWorld, g2::zCVob_SetPositionWorld_head, sizeof(g2::zCVob_SetPositionWorld_head)},
        {g2::zCWorld_AddVobAsChild, g2::zCWorld_AddVobAsChild_head, sizeof(g2::zCWorld_AddVobAsChild_head)},
        {g2::zCVobLight_OnTrigger, g2::zCVobLight_OnTrigger_head, sizeof(g2::zCVobLight_OnTrigger_head)},
        {g2::zCVobSound_OnTrigger, g2::zCVobSound_OnTrigger_head, sizeof(g2::zCVobSound_OnTrigger_head)}};
    for (const auto& k : known)
        if (memcmp((const void*)k.at, k.head, k.len)) { Log("cauldrons: fires OFF, the function at %08X is not the known one", (unsigned)k.at); return; }
    g_known = true;
    Log("cauldrons: their fires can be lit and put out");
}
bool CauldronTake(const WindowHand& hand, const void* focus) {
    if (!g_known) return false;
    const std::vector<PotThing>& things = Things(true, true);
    std::vector<Pot> pots;
    PotsFind(things, &pots);
    const Pot* p = PotAtHand(pots, hand);
    if (!p) return false;
    bool its = !focus || focus == p->vob;                     // or its hearth
    for (const PotThing& t : things) its = its || (t.vob == focus && (t.role == PotRole::Hearth || t.role == PotRole::MobFire));
    if (!its) return false;
    g_asked = p->vob;
    return true;
}
void CauldronsOnFrame() {
    if (!g_known) return;
    static double looked = 0;
    const double now = NowMs();
    if (now - looked > 500) {
        looked = now;
        const std::vector<PotThing>& things = Things(true);
        PotsFind(things, &g_pots);
        PotsKeepDark(g_pots, things, kGame);
    }
    if (!g_asked) return;
    void* const asked = g_asked;
    g_asked = nullptr;
    const std::vector<PotThing>& things = Things(true, true);
    std::vector<Pot> pots;
    PotsFind(things, &pots);
    for (const Pot& p : pots) {
        if (p.vob != asked) continue;
        Log("cauldrons: the one at %.0f %.0f %.0f is %s", p.broth[0], p.broth[1], p.broth[2], p.burns ? "put out" : "lit");
        PotSwitch(p, things, kGame);
    }
}
uint32_t CauldronsSteam(uint8_t* slot, uint32_t draws, uint32_t* verts, const float view[16], double time) {
    static double was = 0;
    const double now = NowMs();
    SteamStep(g_pots, (float)std::min(0.25, std::max(0.0, (now - was) / 1000)));
    was = now;
    return SteamPut(slot, draws, verts, view, time);
}
