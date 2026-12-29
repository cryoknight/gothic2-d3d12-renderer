// The level's windows (docs/2026-12-24-windows-design.md): how far each one's shutters or curtains are closed. By the clock they are
// open from about six to about eight in the evening, each a few minutes earlier or later; by hand the player opens and closes the one
// they stand before. That holds until the clock's next change.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"

struct WindowHand { float at[3], ahead[3]; bool pressed, busy; };   // the player: place, direction looked in; busy: with something of the game's, as a chest; pressed: the action key went down, and the game has nothing to act on
void WindowsSet(const WorldWindow* w, uint32_t n);             // a new level
void WindowsStep(float dayTime, double seconds, const WindowHand* hand);   // once a frame; dayTime: SkyState::time
float WindowClosed(uint32_t id);                               // 0 open .. 1 closed; 0 for what is no window
void WindowsDress(VobInstance* in, uint32_t n);                // writes it into the flags (G2VobPose) of the instances that stand where a window is
// The painted ones as instances of g2render's own models; those behind the camera only for the rays, those far away not at all. lut: lightStat -> colour
uint32_t WindowsPainted(VobInstance* out, uint32_t max, const float cam[3], const float ahead[3], const uint32_t* lut);
void WindowsPoses(uint8_t* out, uint32_t n);                   // FramePacket::windowClosed: as they were given to WindowsSet
void WindowsBoth(const uint8_t* bits);                         // ControlBlock::windowBoth: these can be reached from the wall's other side too
float WindowsAim(const WindowHand& hand, const float eye[3], const float look[3]);   // the window a press would move: the cosine of how far it is from the middle of the picture; -2: none
bool WindowsScheduledShut(uint32_t id, float hour);
void WindowsHandFrom(bool (*source)(WindowHand*, bool busy));           // who tells about the player (draw_origin.cpp); none in tests
void WindowsFrame(float dayTime, double seconds, bool busy);   // WindowsStep with that; busy: the player looks at their things, a chest or a trader's: no hand
