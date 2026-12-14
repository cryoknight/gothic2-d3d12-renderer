// Camera trace (camera bob work): every zCWorld::Render records the camera vob's position and axes and the
// player's height; a snapshot writes the last ~20 s as <stem>-camera.csv. Read-only.
#pragma once
#include <string>
struct InputFrame;

constexpr int kCameraTraceSamples = 2880;   // 20 s at 144 fps
void CameraTraceReset();
// camera = the zCCamera passed to zCWorld::Render, player = oCNpc* or null. False (nothing recorded) if unreadable.
// input = what the game read from DirectInput this frame (null: none recorded).
bool CameraTraceSample(const void* camera, const void* player, double seconds, const InputFrame* input);
std::string CameraTraceCsv();               // header + samples, oldest first
bool CameraTraceWrite(const wchar_t* path);
// Diagonal movement probe: the hero's first kHeroDumpBytes bytes (unreadable parts zero), for finding fields by diffing
// snapshots taken in different states (weapon drawn or not).
constexpr unsigned kHeroDumpBytes = 0x1000;
bool HeroDumpWrite(const void* hero, const wchar_t* path);
bool HeroDumpWriteCurrent(const wchar_t* path);   // the game's hero (oCGame player global), if any
