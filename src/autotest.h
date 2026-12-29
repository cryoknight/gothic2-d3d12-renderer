// Unattended visual tests: when the environment variable G2_AUTOTEST names a script file, the game skips its menu, loads
// a savegame, moves the hero, sets the time and takes snapshots by itself, in a window off the screen that never takes
// the focus. Never active in a normal start. Nothing is saved. Script lines ("#" comments):
//   slot <n>                 the savegame to load (before the first other line)
//   wait <seconds>           let the game run
//   time <hour> <minute>
//   pos <x> <y> <z>          the hero, world cm
//   look <x> <z>             turn the hero towards a point
//   shot                     snapshot
//   where                    log the hero's position and heading
//   load <n>                 load another savegame, as the quick-load key does; the script goes on once it is loaded
//   level <0|1|2>            go to Khorinis, the Valley of Mines or Jharkendar, as a level's exit does; wait 40 after it
//   scale <s>                g2render draws at this part of the output size
//   upscale <mode> <quality> <model>   G2Upscale's numbers
//   framegen <mode>                    0 off, 1 DLSS, 2 FSR
//   detail <0|1>                      high-detail models
//   floor <0..2>                      [Floor] Plants
//   mist <0..2>                       [Air] Mist
//   rays <0..5>                       ray-traced light: off, low, medium, high, very high, ultra
//   who                                log everybody in the level: number, place, name
//   meet <number>                      beside that one, as numbered by the last "who"
//   meet <Name_of_it> <number>         beside one of that name (0: the first) that stands somewhere; spaces as _
//   zoom <times>                       at the head of the last one met; 1: as the game shows it
//   defeat <0|1>                       the last one met: 0 knocked out, 1 killed
//   loot <0|1>                         1: open their belongings, as the action key does beside them; 0: close them
//   take                               take the armour out of that list
//   key <DirectInput code>   hold this key down (inside the game only), 0: let go
//   set <Section.Key> <value>          any row of the settings screen, as in the ini (written there only if the screen is closed by hand)
//   quit
#pragma once
#include <string>
#include <vector>

struct AutoStep { enum Kind { Wait, Time, Pos, Look, Shot, Where, Load, Level, Rain, Snow, Scale, Upscale, FrameGen, Rays, Mode, Detail, Mist, Floor, Trees, Creatures, Panel, EndRenderer, Key, Who, Meet, Zoom, Reward, Defeat, Loot, Take, Set, Quit } kind; float a[3]; char name[32]; char value[16]; };
struct AutoScript { int slot = -1; std::vector<AutoStep> steps; };
bool ParseAutoScript(const char* text, AutoScript* out, std::string* error);

bool AutoTestActive();          // G2_AUTOTEST is set and its script was read
void AutoTestInstall();         // the hook that loads the save instead of showing the menu
void AutoTestOnFrame();         // Present: runs the script
int AutoTestHeldKey(int n);          // 0: none
bool AutoTestKeyEvent(bool mouse, int* key, bool* down);   // true once per press and release
bool AutoTestTakeShot();        // true once per "shot"
