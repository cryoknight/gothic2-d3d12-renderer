// Phase 2: the player's graphics settings: one table for the ini, the settings screen and the README.
#pragma once
#include <stdint.h>
enum class SettingKind { Choice, Slider };
struct Setting {
    const char *section, *key;     // in gothic_d3d12.ini
    const char *label, *help;
    SettingKind kind;
    const char *values, *names;    // Choice: "a|b|c" in the ini and on the screen
    float min, max, step;          // Slider
    const char* unit;              // %.0f-like format for the screen
    const char* def;
};
struct SettingsHost { bool world, sky; };   // g2render draws the world; and the sky, which effects, clouds and water need
enum class GraphicsMode { Vanilla, Enhanced, Rtx };
void SettingsLoad(const SettingsHost& host);   // reads the ini and applies everything
GraphicsMode SettingsMode();                   // the one in effect: RTX without ray tracing is Enhanced
void SettingsFrame();                          // each frame: g2render may have found out what the card can do
int SettingCount();
const Setting& SettingAt(int i);
int SettingFind(const char* section, const char* key);   // -1: none
const char* SettingValue(int i);               // as in the ini
const char* SettingInUse(int i);               // what is applied: RTX has its own values for the Enhanced settings
const char* SettingText(int i);                // as on the screen
float SettingPosition(int i);                  // Slider: 0..1
void SettingSet(int i, const char* value);     // applied at once; into the ini with SettingsSave
void SettingStep(int i, int steps);            // a choice goes round, a slider stops at its ends
void SettingSetPosition(int i, float at);      // Slider, 0..1, to the nearest step
const char* SettingBlocked(int i);             // why it has no effect now, or null
const char* SettingNote(int i);                // what is wrong with the chosen value on this PC, or null
bool SettingsSave();                           // writes the changed ones; true if there were any
