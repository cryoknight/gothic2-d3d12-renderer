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
//   quit
#pragma once
#include <string>
#include <vector>

struct AutoStep { enum Kind { Wait, Time, Pos, Look, Shot, Where, Load, Rain, Snow, Scale, Quit } kind; float a[3]; };
struct AutoScript { int slot = -1; std::vector<AutoStep> steps; };
bool ParseAutoScript(const char* text, AutoScript* out, std::string* error);

bool AutoTestActive();          // G2_AUTOTEST is set and its script was read
void AutoTestInstall();         // the hook that loads the save instead of showing the menu
void AutoTestOnFrame();         // Present: runs the script
bool AutoTestTakeShot();        // true once per "shot"
