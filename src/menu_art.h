// Phase 2: the game's own menu pictures and fonts for the settings screen, read from the user's game files (Data\*.vdf, or
// loose compiled files in _work): nothing of them is part of this project.
#pragma once
#include <stdint.h>
#include <vector>
struct MenuPicture { uint32_t w = 0, h = 0; std::vector<uint32_t> argb; };   // D3DCOLOR, top first
struct MenuFont {
    MenuPicture pic;
    int height = 0;            // pixels of the picture
    uint8_t width[256] = {};
    float uv0[256][2] = {}, uv1[256][2] = {};
};
// gameDir: with a trailing backslash. name: without extension, e.g. "MENU_INGAME". The newest archive wins, as in the game.
bool LoadMenuPicture(const wchar_t* gameDir, const char* name, MenuPicture* out);
bool LoadMenuFont(const wchar_t* gameDir, const char* name, MenuFont* out);
