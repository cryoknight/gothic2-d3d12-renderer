// Phase 2: the settings screen (F10), drawn over the finished picture with the game's own menu art. The game goes on behind it.
#pragma once
#include <windows.h>
#include <stdint.h>
struct InputGate;
InputGate& SettingsGate();                       // open while the screen is
void SettingsScreenKey(DWORD dik, DWORD data);   // GateSink of the keyboard
void SettingsScreenMouse(DWORD offset, DWORD data);
void SettingsScreenOpen(bool open);
void SettingsScreenKeepF10();                    // for the calling thread's windows: F10 is not Windows' menu key
void SettingsScreenFrame(const wchar_t* gameDir, double nowMs);   // each frame before it is shown
int SettingsScreenRows();                        // tests: how many there are on a page
int SettingsScreenRow();                         // tests: the selected one
float SettingsScreenRowY(int row);               // and the middle of one, from the screen's top
