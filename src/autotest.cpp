#include "autotest.h"
#include "model_frame.h"
#include "common.h"
#include "hook.h"
#include "experience.h"
#include "g2_addresses.h"
#include "settings.h"
#include "settings_screen.h"
#include "world_frame.h"
#include "render_link.h"
#include "world_dump.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int SettingNamed(const char* name) {   // Section.Key
    const char* dot = strchr(name, '.');
    return dot ? SettingFind(std::string(name, dot).c_str(), dot + 1) : -1;
}
bool ParseAutoScript(const char* text, AutoScript* out, std::string* error) {
    *out = AutoScript();
    int line = 0;
    for (const char* p = text; p && *p;) {
        ++line;
        const char* e = strchr(p, '\n');
        std::string s(p, e ? (size_t)(e - p) : strlen(p));
        p = e ? e + 1 : nullptr;
        const size_t c = s.find('#');
        if (c != std::string::npos) s.resize(c);
        char w[16] = {};
        float a[3] = {};
        const int n = sscanf_s(s.c_str(), " %15s %f %f %f", w, (unsigned)sizeof(w), &a[0], &a[1], &a[2]);
        if (n < 1) continue;
        static const struct { const char* word; AutoStep::Kind kind; int args; } kWords[] = {
            {"wait", AutoStep::Wait, 1}, {"time", AutoStep::Time, 2}, {"pos", AutoStep::Pos, 3}, {"look", AutoStep::Look, 2},
            {"shot", AutoStep::Shot, 0}, {"reward", AutoStep::Reward, 1}, {"defeat", AutoStep::Defeat, 1}, {"loot", AutoStep::Loot, 1}, {"take", AutoStep::Take, 0}, {"where", AutoStep::Where, 0}, {"load", AutoStep::Load, 1}, {"level", AutoStep::Level, 1}, {"mist", AutoStep::Mist, 1}, {"floor", AutoStep::Floor, 1}, {"trees", AutoStep::Trees, 1}, {"creatures", AutoStep::Creatures, 1}, {"panel", AutoStep::Panel, 1}, {"rain", AutoStep::Rain, 0}, {"snow", AutoStep::Snow, 0}, {"scale", AutoStep::Scale, 1}, {"upscale", AutoStep::Upscale, 3}, {"framegen", AutoStep::FrameGen, 1}, {"rays", AutoStep::Rays, 1}, {"mode", AutoStep::Mode, 1}, {"detail", AutoStep::Detail, 1}, {"end", AutoStep::EndRenderer, 0}, {"key", AutoStep::Key, 1}, {"who", AutoStep::Who, 0}, {"meet", AutoStep::Meet, 1}, {"zoom", AutoStep::Zoom, 1}, {"quit", AutoStep::Quit, 0}};
        bool ok = false;
        if (!strcmp(w, "slot") && n == 2 && a[0] >= 0) { out->slot = (int)a[0]; ok = true; }
        for (const auto& k : kWords)
            if (!strcmp(w, k.word) && n - 1 == k.args && (k.kind != AutoStep::Level || a[0] == 0 || a[0] == 1 || a[0] == 2) && (k.kind != AutoStep::Mode && k.kind != AutoStep::Detail || a[0] == 0 || a[0] == 1 || a[0] == 2 && k.kind == AutoStep::Mode)) { out->steps.push_back({k.kind, {a[0], a[1], a[2]}}); ok = true; }
        char who[32] = {};
        if (sscanf_s(s.c_str(), " meet %31[A-Za-z_] %f", who, (unsigned)sizeof(who), &a[0]) == 2 && a[0] >= 0) {
            for (char& c : who) if (c == '_') c = ' ';
            AutoStep m = {AutoStep::Meet, {a[0]}};
            strcpy_s(m.name, who);
            out->steps.push_back(m);
            ok = true;
        }
        AutoStep set = {AutoStep::Set};
        if (sscanf_s(s.c_str(), " set %31s %15s", set.name, (unsigned)sizeof(set.name), set.value, (unsigned)sizeof(set.value)) == 2 && SettingNamed(set.name) >= 0) {
            out->steps.push_back(set);
            ok = true;
        }
        if (!ok) { *error = "line " + std::to_string(line) + ": " + s; return false; }
    }
    if (out->slot < 0) { *error = "no slot"; return false; }
    return true;
}

namespace {
AutoScript g_script;
int g_active = -1;
size_t g_step = 0;
double g_until = 0;
float g_met[3] = {};
uint8_t* g_metNpc = nullptr;
bool g_loaded = false, g_shot = false;
int g_key = 0, g_keySent = 0;   // held by the script; what the game has been told

using Menu_t = void(__fastcall*)(void* self, void* edx, int slot);
Menu_t g_menu = nullptr;
void __fastcall D_Menu(void* self, void* edx, int arg) {
    if (g_loaded) { g_menu(self, edx, arg); return; }
    g_loaded = true;
    Log("autotest: loading savegame %d instead of the menu", g_script.slot);
    ((void(__fastcall*)(void*, void*, int))g2::CGameManager_Read_Savegame)(self, nullptr, g_script.slot);
}
// The game's string; a counter of 255 before the text means: copy it, do not share it.
struct GameString {
    void* vtable = nullptr; uint32_t allocator = 0; char* text; uint32_t length, capacity;
    char room[64];
    explicit GameString(const char* s) { room[0] = (char)0xFF; strcpy_s(room + 1, sizeof(room) - 1, s); text = room + 1; length = capacity = (uint32_t)strlen(s); }
};
void ChangeLevel(int which) {
    static const char* const kLevels[] = {"NEWWORLD\\NEWWORLD.ZEN", "OLDWORLD\\OLDWORLD.ZEN", "ADDON\\ADDONWORLD.ZEN"};
    void* const game = *(void**)g2::Var_Game;
    if (!game || memcmp((const void*)g2::oCGame_TriggerChangeLevel, g2::oCGame_TriggerChangeLevel_prologue, sizeof(g2::oCGame_TriggerChangeLevel_prologue))) { Log("autotest: no change of level in this game"); return; }
    const GameString level(kLevels[which]), at("START");
    Log("autotest: going to %s", kLevels[which]);
    ((void(__fastcall*)(void*, void*, const GameString*, const GameString*))g2::oCGame_TriggerChangeLevel)(game, nullptr, &level, &at);
}
int g_load = -1;   // the savegame the main loop loads next; the script waits for it
void __cdecl D_RunFrame() {
    ((void(__cdecl*)())g2::CGameManager_RunFrameTarget)();
    if (g_load < 0) return;
    Log("autotest: loading savegame %d", g_load);
    ((void(__fastcall*)(void*, void*, int))g2::CGameManager_Read_Savegame)(*(void**)g2::Var_GameManager, nullptr, g_load);
    Log("autotest: savegame %d loaded", g_load);
    g_load = -1;
}
bool PatchRunFrame() {
    uint8_t* at = (uint8_t*)g2::CGameManager_RunFrameCall;
    int32_t rel;
    memcpy(&rel, at + 1, 4);
    if (at[0] != 0xE8 || (uintptr_t)(at + 5) + rel != g2::CGameManager_RunFrameTarget) return false;
    DWORD old;
    if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    rel = (int32_t)((uintptr_t)&D_RunFrame - (uintptr_t)(at + 5));
    memcpy(at + 1, &rel, 4);
    VirtualProtect(at, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 5);
    return true;
}
uint8_t* Hero() { return *(uint8_t**)g2::Var_Player; }
std::vector<uint8_t*> g_who;
// A sorted list of the engine's {compare, data, next}: its characters, if the hero is one of them. Only for tests.
int Characters(uint8_t** head, uint8_t** out, int most) {
    int n = 0;
    bool hero = false;
    __try {
        uint8_t* node = *head;
        for (int i = 0; node && !((uintptr_t)node & 3) && i < most; ++i, node = *(uint8_t**)(node + 8)) {
            uint8_t* const vob = *(uint8_t**)(node + 4);
            if (!vob || *(uintptr_t*)vob != *(uintptr_t*)Hero()) continue;
            hero = hero || vob == Hero();
            out[n++] = vob;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return hero ? n : 0;
}
void ListNpcs() {
    uint8_t* const world = *(uint8_t**)(Hero() + g2::Vob_HomeWorld);
    g_who.assign(8192, nullptr);
    int n = 0;
    for (size_t at = 0x6200; world && at < 0x6300 && n < 2; at += 4) n = Characters((uint8_t**)(world + at), g_who.data(), 8192);
    g_who.resize(n);
    Log("autotest: %d characters", n);
    WorldFrameCreatureReport();
}
const float* Where(const uint8_t* vob) { return (const float*)(vob + g2::Vob_TrafoObjToWorld); }
void Run(const AutoStep& s) {
    uint8_t* hero = Hero();
    switch (s.kind) {
        case AutoStep::Time:
            ((void(__fastcall*)(void*, void*, int, int, int))g2::oCGame_SetTime)(*(void**)g2::Var_Game, nullptr, 1, (int)s.a[0], (int)s.a[1]);
            break;
        case AutoStep::Pos:
            ((void(__fastcall*)(void*, void*, const float*))g2::oCNpc_ResetPos)(hero, nullptr, s.a);
            break;
        case AutoStep::Look: {
            alignas(4) uint8_t at[0x80] = {};   // stands in for the zCVob to face: only its position is read
            *(float*)(at + g2::Vob_WorldPosX) = s.a[0];
            *(float*)(at + g2::Vob_WorldPosY) = *(float*)(hero + g2::Vob_WorldPosY);
            *(float*)(at + g2::Vob_WorldPosZ) = s.a[1];
            ((void(__fastcall*)(void*, void*, void*))g2::zCVob_SetHeadingYWorld)(hero, nullptr, at);
            break;
        }
        case AutoStep::Shot: g_shot = true; break;
        case AutoStep::Where: {
            const float* m = (const float*)(hero + g2::Vob_TrafoObjToWorld);
            Log("autotest: hero at %.0f %.0f %.0f facing %.2f %.2f", m[3], m[7], m[11], m[2], m[10]);
            break;
        }
        case AutoStep::Load: g_load = (int)s.a[0]; break;
        case AutoStep::Level: ChangeLevel((int)s.a[0]); break;
        case AutoStep::Scale: WorldFrameSetRenderScale(s.a[0]); break;
        case AutoStep::Mode: SettingSet(SettingFind("Graphics", "Mode"), s.a[0] == 0 ? "vanilla" : s.a[0] == 1 ? "enhanced" : "rtx"); break;   // not into the ini
        case AutoStep::Floor: { char v[16]; sprintf_s(v, "%.1f", s.a[0]); SettingSet(SettingFind("Floor", "Plants"), v); break; }
        case AutoStep::Trees: { char v[16]; sprintf_s(v, "%.0f", s.a[0]); SettingSet(SettingFind("Vegetation", "Distance"), v); break; }
        case AutoStep::Creatures: { char v[16]; sprintf_s(v, "%.0f", s.a[0]); SettingSet(SettingFind("Creatures", "Distance"), v); break; }
        case AutoStep::Panel: SettingsScreenOpen(true); for (int k = 0; k < (int)s.a[0]; ++k) { SettingsScreenKey(0xD0, 0x80); SettingsScreenKey(0xD0, 0); } break;   // so many rows down
        case AutoStep::Set: SettingSet(SettingNamed(s.name), s.value); break;
        case AutoStep::Mist: { char v[16]; sprintf_s(v, "%.1f", s.a[0]); SettingSet(SettingFind("Air", "Mist"), v); break; }
        case AutoStep::Detail: SettingSet(SettingFind("HighDetail", "Models"), s.a[0] ? "1" : "0"); break;
        case AutoStep::EndRenderer: if (LinkProcess()) TerminateProcess(LinkProcess(), 1); break;   // as if it had crashed
        case AutoStep::Rays: WorldFrameSetRays((uint32_t)s.a[0]); break;
        case AutoStep::FrameGen: WorldFrameSetFrameGen((uint32_t)s.a[0]); break;
        case AutoStep::Upscale: WorldFrameSetUpscale(G2Upscale((uint32_t)s.a[0], (uint32_t)s.a[1], (uint32_t)s.a[2])); break;
        case AutoStep::Who:
            ListNpcs();
            for (size_t i = 0; i < g_who.size(); ++i) {
                char name[64] = {};
                ReadZString(g_who[i] + g2::Npc_Name, name, sizeof(name));
                const float* m = Where(g_who[i]);
                const uint8_t* const model = *(const uint8_t**)(g_who[i] + 0xC8);
                WorldPoly ground;
                uint32_t sum[3] = {};
                const uint8_t* const poly = *(const uint8_t**)(g_who[i] + g2::Vob_GroundPoly);
                const bool on = poly && ReadWorldPoly(poly, &ground);
                for (int v = 0; on && v < ground.n; ++v) for (int k = 0; k < 3; ++k) sum[k] += (ground.lightStat[v] >> (16 - 8 * k) & 255);
                for (uint32_t& k : sum) k = on ? k / ground.n : 0;
                if (*(void**)(g_who[i] + g2::Vob_HomeWorld) && model) Log("autotest: light %zu %08X ground %02X%02X%02X%s dir %.2f %.2f %.2f", i, *(const uint32_t*)(g_who[i] + 0xE4), sum[0], sum[1], sum[2],
                    !on ? " none" : ground.lightmap ? " mapped" : "", *(const float*)(g_who[i] + 0xEC), *(const float*)(g_who[i] + 0xF0), *(const float*)(g_who[i] + 0xF4));
                Log("autotest: who %zu at %.0f %.0f %.0f %s, share %.2f, to %.0f from %.0f%s%s", i, m[3], m[7], m[11], name, *(const float*)(g_who[i] + 0xD0), model ? *(const float*)(model + 0x2C) : 0.0f, model ? *(const float*)(model + 0x30) : 0.0f, *(void**)(g_who[i] + g2::Vob_HomeWorld) ? ", in the world" : "", model && ModelFrameDrawn(model) ? ", drawn" : "");
            }
            break;
        case AutoStep::Meet:
        {
            size_t at = (size_t)s.a[0];
            if (s.name[0]) {
                ListNpcs();
                size_t left = at;
                for (at = 0; at < g_who.size(); ++at) {
                    char name[64] = {};
                    ReadZString(g_who[at] + g2::Npc_Name, name, sizeof(name));
                    const float* m = Where(g_who[at]);
                    if (!strcmp(name, s.name) && (m[3] || m[7] || m[11]) && !left--) break;
                }
            }
            if (at < g_who.size()) {
                const float* m = Where(g_who[at]);
                const float x = m[3], y = m[7], z = m[11];
                g_metNpc = g_who[at]; g_met[0] = x; g_met[1] = y + 72; g_met[2] = z;
                Run({AutoStep::Pos, {x + 120, y + 60, z - 60}});
                Run({AutoStep::Look, {x + 40, z + 1000}});
            }
            break;
        }
        case AutoStep::Reward: {                             // through the scripts, as for a fight or a quest
            if (ExperienceFunction() < 0) { Log("autotest: no script for rewards"); break; }
            const int before = *(int*)((uint8_t*)hero + g2::Npc_Experience);
            ((void*(__cdecl*)(uintptr_t, int, int))g2::zCParser_CallFunc)(g2::Var_Parser, ExperienceFunction(), (int)s.a[0]);
            Log("autotest: a reward of %d, experience %d -> %d", (int)s.a[0], before, *(int*)((uint8_t*)hero + g2::Npc_Experience));
            break;
        }
        case AutoStep::Defeat:
            if (!g_metNpc) break;
            if (s.a[0]) ((void(__fastcall*)(void*, void*, void*))g2::oCNpc_DoDie)(g_metNpc, nullptr, hero);
            else ((void(__fastcall*)(void*, void*, float, void*))g2::oCNpc_DropUnconscious)(g_metNpc, nullptr, 0, hero);
            Log("autotest: defeated, %d hit points", *(int*)(g_metNpc + g2::Npc_HitPoints));
            break;
        case AutoStep::Loot:
            if (!g_metNpc) break;
            if (!s.a[0]) { ((void(__fastcall*)(void*, void*))g2::oCNpc_CloseDeadNpc)(hero, nullptr); break; }
            if (*(void**)g2::Var_DeadNpcContainer) { Log("autotest: belongings still open"); break; }
            ((void(__fastcall*)(void*, void*, void*))g2::oCNpc_SetFocusVob)(hero, nullptr, g_metNpc);
            ((void(__fastcall*)(void*, void*))g2::oCNpc_OpenDeadNpc)(hero, nullptr);
            [[fallthrough]];
        case AutoStep::Take: {
            const auto worn = (void*(__fastcall*)(void*, void*))g2::oCNpc_GetEquippedArmor;
            uint8_t* const list = *(uint8_t**)g2::Var_DeadNpcContainer;
            if (!list || !g_metNpc) { Log("autotest: no belongings open"); break; }
            int n = 0, armor = -1;
            for (uint8_t* node = *(uint8_t**)(*(uint8_t**)(list + 4) + 8); node; node = *(uint8_t**)(node + 8), ++n)
                if (*(uint32_t*)(*(uint8_t**)(node + 4) + 0x158) & 0x10) armor = n;
            Log("autotest: %d kinds of belongings, armour is number %d; worn %p, the hero's %p", n, armor, worn(g_metNpc, nullptr), worn(hero, nullptr));
            if (armor < 0) break;
            void* const item = worn(g_metNpc, nullptr);
            *(int*)(list + 0x24) = armor;                // the selected one
            if (s.kind == AutoStep::Loot) break;
            (*(int(__fastcall***)(void*, void*, int))list)[0](list, nullptr, 0x20C);   // the left mouse button
            int mine = 0;
            for (uint8_t* node = *(uint8_t**)(hero + 0x668 + 0xB0); node; node = *(uint8_t**)(node + 8)) mine += *(void**)(node + 4) == item;
            Log("autotest: took it; worn %p, list %s, the hero has it %d times", worn(g_metNpc, nullptr), *(void**)g2::Var_DeadNpcContainer ? "still open" : "closed", mine);
            break;
        }
        case AutoStep::Zoom: WorldFrameZoom(s.a[0], g_met); break;
        case AutoStep::Key: g_key = (int)s.a[0] & 0xFFFF; break;   // two at once: first + 256 * second; from 240 on the mouse's buttons
        case AutoStep::Rain:
        case AutoStep::Snow: {   // moves today's shower to now
            uint8_t* sky = *(uint8_t**)g2::OBJ_ActiveSkyController;
            if (!sky) break;
            *(int*)(sky + g2::Sky_WeatherType) = s.kind == AutoStep::Rain;
            const float t = *(float*)(sky + g2::Sky_MasterTime);
            *(float*)(sky + g2::Sky_RainStart) = t - 0.05f;
            *(float*)(sky + g2::Sky_RainStop) = t + 0.10f;
            break;
        }
        case AutoStep::Quit:
            Log("autotest: done");
            TerminateProcess(GetCurrentProcess(), 0);   // no engine shutdown, nothing is saved
            break;
        default: break;
    }
}
}  // namespace

bool AutoTestActive() {
    if (g_active < 0) {
        g_active = 0;
        char path[MAX_PATH];
        const DWORD n = GetEnvironmentVariableA("G2_AUTOTEST", path, sizeof(path));
        FILE* f = nullptr;
        if (n && n < sizeof(path) && !fopen_s(&f, path, "rb")) {
            std::string text(65536, '\0'), error;
            text.resize(fread(&text[0], 1, text.size(), f));
            fclose(f);
            if (ParseAutoScript(text.c_str(), &g_script, &error)) g_active = 1;
            else Log("autotest: bad script, %s", error.c_str());
        }
    }
    return g_active == 1;
}
void AutoTestInstall() {
    if (!AutoTestActive()) return;
    const bool ok = InstallJmpHook(g2::CGameManager_Menu, (void*)&D_Menu, g2::CGameManager_Menu_prologue, sizeof(g2::CGameManager_Menu_prologue), (void**)&g_menu);
    if (!PatchRunFrame()) Log("autotest: main loop call not found, \"load\" does nothing");
    Log("autotest: %s, %zu steps", ok ? "on" : "menu hook NOT installed", g_script.steps.size());
}
void AutoTestOnFrame() {
    if (!AutoTestActive() || !g_loaded || g_load >= 0 || !Hero()) return;
    const double now = GetTickCount64() / 1000.0;
    while (now >= g_until && !g_shot && g_load < 0 && g_step < g_script.steps.size()) {
        const AutoStep& s = g_script.steps[g_step++];
        if (s.kind == AutoStep::Wait) { g_until = now + s.a[0]; break; }
        __try { Run(s); }
        __except (EXCEPTION_EXECUTE_HANDLER) { Log("autotest: step %zu failed", g_step); }
    }
}
int AutoTestHeldKey(int n) { return g_key >> 8 * n & 255; }
bool AutoTestKeyEvent(bool mouse, int* key, bool* down) {
    const auto in = [](int k, int keys) { return k == (keys & 255) || k == keys >> 8; };
    for (int n = 0; n < 2; ++n) {       // what is no longer held is let go first
        const int k = g_keySent >> 8 * n & 255;
        if (k && k >= 240 == mouse && !in(k, g_key)) { *key = k; *down = false; g_keySent &= ~(255 << 8 * n); return true; }
    }
    for (int n = 0; n < 2; ++n) {
        const int k = AutoTestHeldKey(n);
        if (k && k >= 240 == mouse && !in(k, g_keySent) && (!(g_keySent & 255) || !(g_keySent >> 8))) { *key = k; *down = true; g_keySent |= k << (g_keySent & 255 ? 8 : 0); return true; }
    }
    return false;
}
bool AutoTestTakeShot() { const bool s = g_shot; g_shot = false; return s; }
