// Camera trace (camera bob work): every zCWorld::Render records the camera vob's position and axes and the
// player's height; a snapshot writes the last ~20 s as <stem>-camera.csv. Read-only.
#pragma once
#include <string>

constexpr int kCameraTraceSamples = 2880;   // 20 s at 144 fps
void CameraTraceReset();
// camera = the zCCamera passed to zCWorld::Render, player = oCNpc* or null. False (nothing recorded) if unreadable.
bool CameraTraceSample(const void* camera, const void* player, double seconds);
std::string CameraTraceCsv();               // header + samples, oldest first
bool CameraTraceWrite(const wchar_t* path);
