#include "settings_screen.h"
#include "common.h"
#include "input_gate.h"
#include "menu_art.h"
#include "rd/renderer.h"
#include "settings.h"
#include <math.h>
#include <string>

// Positions are on a page 1080 high; the panel stands at the left so that the scene beside it shows what a setting does.
namespace {
constexpr float kLeft = 60, kTop = 60, kWidth = 1080, kHeight = 960;
constexpr float kLabelX = 120, kValueX = 610, kValueW = 470, kRowY = 172, kRowH = 41, kNumberW = 120;
constexpr DWORD kUp = 0xC8, kDown = 0xD0, kLeftKey = 0xCB, kRight = 0xCD, kEsc = 0x01, kEnter = 0x1C, kW = 0x11, kA = 0x1E, kS = 0x1F, kD = 0x20;
constexpr uint32_t kBright = 0xFFFFFFFF, kPlain = 0xFFC8C0B4, kGrey = 0xFF6E6A64, kWarn = 0xFFFF9070;

InputGate g_gate;
int g_row = 0;
int g_dir = 0;                 // left or right held
double g_repeat = 0, g_now = 0;
float g_mx = 700, g_my = 400;  // the pointer, on the page
bool g_drag = false, g_pointer = false;
double g_changed = 0;

struct Art {
    bool tried = false, ok = false;
    rd::Tex *panel = nullptr, *slider = nullptr, *knob = nullptr, *choice = nullptr, *font[2] = {};
    MenuFont f[2];             // large, small
} g_art;

rd::Tex* Upload(const MenuPicture& p) {
    rd::Tex* t = rd::CreateTex(p.w, p.h, 1, rd::TexFmt::RGBA8);
    if (t) rd::UploadTex(t, 0, p.argb.data(), p.w * 4);
    return t;
}
bool LoadArt(const wchar_t* dir) {
    if (g_art.tried) return g_art.ok;
    g_art.tried = true;
    struct { const char* name; rd::Tex** t; } pics[] = {{"MENU_INGAME", &g_art.panel}, {"MENU_SLIDER_BACK", &g_art.slider}, {"MENU_SLIDER_POS", &g_art.knob}, {"MENU_CHOICE_BACK", &g_art.choice}};
    bool ok = true;
    for (auto& p : pics) {
        MenuPicture pic;
        ok = ok && LoadMenuPicture(dir, p.name, &pic) && (*p.t = Upload(pic));
    }
    const char* fonts[2] = {"FONT_OLD_20_WHITE", "FONT_OLD_10_WHITE"};
    for (int i = 0; i < 2; ++i) ok = ok && LoadMenuFont(dir, fonts[i], &g_art.f[i]) && (g_art.font[i] = Upload(g_art.f[i].pic));
    if (!ok) Log("settings: the game's menu pictures or fonts were not found - no settings screen, use gothic_d3d12.ini");
    return g_art.ok = ok;
}

float g_scale = 1;
void Quads(rd::Tex* t, const rd::Vtx* v, UINT quads) {
    static uint16_t idx[6 * 256];
    if (!idx[1])
        for (UINT q = 0; q < 256; ++q) {
            const uint16_t b = (uint16_t)(q * 4), i[6] = {b, (uint16_t)(b + 1), (uint16_t)(b + 2), (uint16_t)(b + 2), (uint16_t)(b + 1), (uint16_t)(b + 3)};
            memcpy(idx + q * 6, i, sizeof(i));
        }
    rd::DrawState s;
    s.zEnable = s.zWrite = 0;
    s.blend = 1; s.srcBlend = 5; s.dstBlend = 6;
    s.stage[0].colorOp = s.stage[0].alphaOp = t ? 4 : 2;            // texture * colour, or the colour alone
    s.stage[0].colorArg1 = s.stage[0].alphaArg1 = t ? 2 : 0;
    s.stage[0].colorArg2 = s.stage[0].alphaArg2 = 0;
    s.tex[0] = t;
    s.samp[0].addrU = s.samp[0].addrV = 3;
    if (quads) rd::Draw(s, v, quads * 4, idx, quads * 6);
}
void Put(rd::Vtx* v, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t c) {
    memset(v, 0, 4 * sizeof(*v));
    for (int i = 0; i < 4; ++i) {
        v[i].x = (x + (i & 1 ? w : 0)) * g_scale - 0.5f;
        v[i].y = (y + (i & 2 ? h : 0)) * g_scale - 0.5f;
        v[i].w = 1;
        v[i].dif = c;
        v[i].u0 = i & 1 ? u1 : u0;
        v[i].v0 = i & 2 ? v1 : v0;
    }
}
void Picture(rd::Tex* t, float x, float y, float w, float h, uint32_t c = kBright) {
    rd::Vtx v[4];
    Put(v, x, y, w, h, 0, 0, 1, 1, c);
    Quads(t, v, 1);
}
float TextWidth(int font, const char* s, float size) {
    float w = 0;
    for (; *s; ++s) w += g_art.f[font].width[(uint8_t)*s] + 1;
    return w * size;
}
void Text(int font, float x, float y, const char* s, float size, uint32_t c) {
    const MenuFont& f = g_art.f[font];
    rd::Vtx v[4 * 160];
    UINT n = 0;
    for (; *s && n < 160; ++s) {
        const uint8_t ch = (uint8_t)*s;
        if (ch != ' ') Put(v + 4 * n++, x, y, f.width[ch] * size, f.height * size, f.uv0[ch][0], f.uv0[ch][1], f.uv1[ch][0], f.uv1[ch][1], c);
        x += (f.width[ch] + 1) * size;
    }
    Quads(g_art.font[font], v, n);
}
void Centred(int font, float x, float w, float y, const char* s, float size, uint32_t c) { Text(font, x + (w - TextWidth(font, s, size)) / 2, y, s, size, c); }

float Wrapped(float y, std::string s, float size, uint32_t c) {   // centred on the panel, over as many lines as it needs
    while (!s.empty()) {
        size_t n = s.size();
        while (TextWidth(1, s.substr(0, n).c_str(), size) > kWidth - 140) {
            const size_t cut = s.rfind(' ', n - 1);
            if (cut == std::string::npos || !cut) break;
            n = cut;
        }
        Centred(1, kLeft, kWidth, y, s.substr(0, n).c_str(), size, c);
        s.erase(0, n + 1);
        y += 26;
    }
    return y;
}

int RowAt(float x, float y) {
    if (x < kLeft || x > kLeft + kWidth || y < kRowY) return -1;
    const int r = (int)((y - kRowY) / kRowH);
    return r < SettingCount() ? r : -1;
}
void Changed() { g_changed = g_now; }
void Step(int by) {
    if (SettingBlocked(g_row)) return;
    SettingStep(g_row, by);
    Changed();
}
constexpr float kSliderW = kValueW - kNumberW, kSliderEnd = 12;   // the bar's ends are not reachable for the knob
void DragTo(float x) {
    if (SettingBlocked(g_row)) return;
    SettingSetPosition(g_row, (x - kValueX - kSliderEnd) / (kSliderW - 2 * kSliderEnd));
    Changed();
}

void Draw() {
    Picture(nullptr, kLeft + 12, kTop + 12, kWidth - 24, kHeight - 24, 0x70000000);
    Picture(g_art.panel, kLeft, kTop, kWidth, kHeight);
    Centred(0, kLeft, kWidth, kTop + 38, "Enhanced Settings", 1.35f, kBright);
    for (int i = 0; i < SettingCount(); ++i) {
        const Setting& s = SettingAt(i);
        const float y = kRowY + i * kRowH;
        const bool blocked = SettingBlocked(i) != nullptr;
        const uint32_t c = blocked ? kGrey : i == g_row ? kBright : kPlain;
        if (i == g_row) Picture(nullptr, kLeft + 30, y + 2, kWidth - 60, kRowH - 4, 0x30FFB040);
        Text(0, kLabelX, y + 8, s.label, 1, c);
        if (s.kind == SettingKind::Slider) {
            Picture(g_art.slider, kValueX, y + 9, kSliderW, 32, c);
            Picture(g_art.knob, kValueX + kSliderEnd + SettingPosition(i) * (kSliderW - 2 * kSliderEnd) - 16, y + 9, 32, 32, c);
            Centred(0, kValueX + kSliderW, kNumberW, y + 8, SettingText(i), 1, c);
        } else {
            Picture(g_art.choice, kValueX, y + 4, kValueW, kRowH - 8, c);
            Centred(0, kValueX, kValueW, y + 8, SettingText(i), 1, c);
            if (i == g_row && !blocked) {
                Text(0, kValueX + 16, y + 8, "<", 1, c);
                Text(0, kValueX + kValueW - 16 - TextWidth(0, ">", 1), y + 8, ">", 1, c);
            }
        }
    }
    const char *blocked = SettingBlocked(g_row), *note = SettingNote(g_row);
    const std::string help = SettingAt(g_row).help, extra = blocked ? blocked : note ? note : "";
    const float below = Wrapped(kRowY + SettingCount() * kRowH + 8, help, 1.2f, kBright);
    if (!extra.empty()) Wrapped(below, extra, 1.2f, kWarn);
    Centred(1, kLeft, kWidth, kTop + kHeight - 48, "Arrows or mouse: choose and change     Esc or F10: close", 1.1f, kPlain);
    if (g_pointer) Picture(g_art.knob, g_mx - 14, g_my - 14, 28, 28);
}
}  // namespace

InputGate& SettingsGate() { return g_gate; }
int SettingsScreenRow() { return g_row; }
float SettingsScreenRowY(int row) { return kRowY + (row + 0.5f) * kRowH; }
void SettingsScreenKeepF10() {
    static HHOOK s_hook = SetWindowsHookExW(WH_GETMESSAGE, [](int code, WPARAM w, LPARAM l) -> LRESULT {
        MSG* m = (MSG*)l;
        if (code == HC_ACTION && (m->message == WM_SYSKEYDOWN || m->message == WM_SYSKEYUP) && m->wParam == VK_F10) m->message = WM_NULL;
        return CallNextHookEx(nullptr, code, w, l);
    }, nullptr, GetCurrentThreadId());
    if (!s_hook) LOG_ONCE("settings: no message hook - F10 may stop the game until the next key");
}
void SettingsScreenOpen(bool open) {
    if (g_gate.open == open) return;
    g_gate.open = open;
    g_dir = 0;
    g_drag = g_pointer = false;
    if (!open) SettingsSave();
}
void SettingsScreenKey(DWORD k, DWORD data) {
    const bool down = (data & 0x80) != 0;
    if (k == (DWORD)kSettingsKey) { if (down) SettingsScreenOpen(!g_gate.open); return; }
    if (!g_gate.open) return;
    const int dir = k == kLeftKey || k == kA ? -1 : k == kRight || k == kD ? 1 : 0;
    if (!down) { if (dir && dir == g_dir) g_dir = 0; return; }
    const int n = SettingCount();
    if (k == kEsc) SettingsScreenOpen(false);
    else if (k == kUp || k == kW) g_row = (g_row + n - 1) % n;
    else if (k == kDown || k == kS) g_row = (g_row + 1) % n;
    else if (k == kEnter) Step(1);
    else if (dir) { Step(dir); g_dir = dir; g_repeat = g_now + 400; }
    if (k == kUp || k == kDown || k == kW || k == kS) { g_dir = 0; g_pointer = false; }
}
void SettingsScreenMouse(DWORD offset, DWORD data) {
    if (!g_gate.open) return;
    const float move = (float)(int)data / g_scale;
    if (offset == 0 || offset == 4) {
        (offset ? g_my : g_mx) += move;
        g_mx = fminf(fmaxf(g_mx, kLeft), kLeft + kWidth);
        g_my = fminf(fmaxf(g_my, kTop), kTop + kHeight);
        g_pointer = true;
        if (g_drag) DragTo(g_mx);
        else if (RowAt(g_mx, g_my) >= 0) g_row = RowAt(g_mx, g_my);
    } else if (offset == 8) {
        if (data) Step((int)data > 0 ? 1 : -1);
    } else if (offset == kFirstButton) {
        g_drag = false;
        if (!(data & 0x80) || RowAt(g_mx, g_my) < 0 || g_mx < kValueX || g_mx > kValueX + kValueW) return;
        g_row = RowAt(g_mx, g_my);
        if (SettingAt(g_row).kind == SettingKind::Slider) { g_drag = g_mx < kValueX + kSliderW; if (g_drag) DragTo(g_mx); }
        else Step(g_mx < kValueX + kValueW / 2 ? -1 : 1);
    }
}
void SettingsScreenFrame(const wchar_t* gameDir, double nowMs) {
    g_now = nowMs;
    SettingsFrame();
    SettingsScreenKeepF10();
    if (!g_gate.open) return;
    if (!rd::Ready() || !LoadArt(gameDir)) { SettingsScreenOpen(false); return; }
    if (g_dir && nowMs >= g_repeat && SettingAt(g_row).kind == SettingKind::Slider) { Step(g_dir); g_repeat = nowMs + 60; }
    if (g_changed && nowMs - g_changed > 1000) { SettingsSave(); g_changed = 0; }
    UINT w = 0, h = 0;
    rd::GetRTSize(w, h);
    g_scale = fminf(h / 1080.0f, w / (kLeft + kWidth + 20));
    Draw();
}
