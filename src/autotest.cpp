#include "autotest.h"
#include "common.h"
#include "hook.h"
#include "g2_addresses.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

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
            {"shot", AutoStep::Shot, 0}, {"where", AutoStep::Where, 0}, {"quit", AutoStep::Quit, 0}};
        bool ok = false;
        if (!strcmp(w, "slot") && n == 2 && a[0] >= 0) { out->slot = (int)a[0]; ok = true; }
        for (const auto& k : kWords)
            if (!strcmp(w, k.word) && n - 1 == k.args) { out->steps.push_back({k.kind, {a[0], a[1], a[2]}}); ok = true; }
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
bool g_loaded = false, g_shot = false;

using Menu_t = void(__fastcall*)(void* self, void* edx, int slot);
Menu_t g_menu = nullptr;
void __fastcall D_Menu(void* self, void* edx, int arg) {
    if (g_loaded) { g_menu(self, edx, arg); return; }
    g_loaded = true;
    Log("autotest: loading savegame %d instead of the menu", g_script.slot);
    ((void(__fastcall*)(void*, void*, int))g2::CGameManager_Read_Savegame)(self, nullptr, g_script.slot);
}
uint8_t* Hero() { return *(uint8_t**)g2::Var_Player; }
void Run(const AutoStep& s) {
    uint8_t* hero = Hero();
    switch (s.kind) {
        case AutoStep::Time:
            ((void(__fastcall*)(void*, void*, int, int, int))g2::oCGame_SetTime)(*(void**)g2::Var_Game, nullptr, 1, (int)s.a[0], (int)s.a[1]);
            break;
        case AutoStep::Pos:
            ((void(__fastcall*)(void*, void*, const float*))g2::zCVob_SetPositionWorld)(hero, nullptr, s.a);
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
    Log("autotest: %s, %zu steps", ok ? "on" : "menu hook NOT installed", g_script.steps.size());
}
void AutoTestOnFrame() {
    if (!AutoTestActive() || !g_loaded || !Hero()) return;
    const double now = GetTickCount64() / 1000.0;
    while (now >= g_until && !g_shot && g_step < g_script.steps.size()) {
        const AutoStep& s = g_script.steps[g_step++];
        if (s.kind == AutoStep::Wait) { g_until = now + s.a[0]; break; }
        __try { Run(s); }
        __except (EXCEPTION_EXECUTE_HANDLER) { Log("autotest: step %zu failed", g_step); }
    }
}
bool AutoTestTakeShot() { const bool s = g_shot; g_shot = false; return s; }
