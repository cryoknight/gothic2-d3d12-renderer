// Camera bob removal ([Camera] SmoothVertical, default 1). The game's camera aims at the player's head, which
// bounces ~3 cm per step, so the view tilts ~0.2 deg per step (camera trace, 2026-12-13). For the duration of
// zCWorld::Render (which builds the view from the camera vob) the vob's height and pitch are replaced by smoothed
// values and restored afterwards, so game logic, AI and sound never see them.
#pragma once
// The vertical angle of view (degrees) that shows things in their true proportions. The game takes 3/4 of the horizontal angle when it
// starts and height / width of it from the first conversation on: people were too wide, then too narrow. v: what the game asks for.
float CameraTrueFovV(float h, float v, int width, int height);
#include <stdint.h>

// Elastic two-stage low-pass: follows at rate * (1 + (distance / scale)^3) per second, so differences the size of
// the step bounce (~scale) are smoothed and anything larger is pulled back fast (mouse look, slopes, stopping).
// Snaps (restarts) on a jump > snap or a pause (dt > 0.25 s); holds when dt == 0.
struct Smooth2 { bool init; float a, b; };
float Smooth2Step(Smooth2* s, float raw, float dt, float rate, float scale, float snap);

// zMAT4 (row-major, column vectors: col 0 right, col 1 up, col 2 at, col 3 position). Pitch = asin(at.y), degrees.
float CamPitchDeg(const float m[16]);
// Rotates up and at about the right axis so the pitch becomes pitchDeg; right and position unchanged.
void CamSetPitch(float m[16], float pitchDeg);

void CameraSmoothEnable(bool on);
bool CameraSmoothEnabled();
// Around the original zCWorld::Render: Before smooths the camera vob, After restores it (only if the engine did not
// write it in between). ticks = QueryPerformanceCounter: frame times are taken as integer tick differences, because
// D3D7 runs the x87 FPU at 24-bit precision, where seconds-since-boot only move in 7.8 ms steps (session CB-2).
void CameraSmoothBefore(void* camera, long long ticks, long long ticksPerSecond);
void CameraSmoothAfter();
// Around zCCamera::Activate (the view is built from the camera vob there): Begin swaps the camera prepared by
// CameraSmoothBefore into the vob, End puts back exactly what the engine had. Inside zCWorld::Render the engine
// draws with the first Activate's view, then runs its camera logic from the vob and activates again (DM-7), so the
// engine's camera never starts from ours. No-op outside a prepared world render or for another camera.
bool CameraActivateBegin(void* camera);   // true: our view swapped in
void CameraActivateEnd();
// Diagonal running: the next CameraSmoothBefore also turns the camera by deg about the vertical line through
// (pivotX, pivotZ) - the hero - so it faces the aim; restored by CameraSmoothAfter. Lasts one render.
void CameraSetYawCorrection(float deg, float pivotX, float pivotZ);
// Diagonal running: the next CameraSmoothBefore also moves the camera by (dx, dy, dz) and adds dPitch degrees to its
// pitch (before smoothing; DiagOut camDX/DY/DZ/camPitchCorrection). A non-finite value cancels it. Lasts one render.
void CameraSetDiagonalOffset(float dx, float dy, float dz, float dPitch);
// First person: the next render's camera stands at (x, z), whatever else moves it sideways: the game's own falls half a metre behind a
// running hero. A non-finite place changes nothing. Lasts one render.
void CameraHoldAt(float x, float z);
bool CameraNearHead(const float camera[16], const float hero[16]);   // no flight of a scene's camera, which keeps that mode
bool CameraInHead(const void* cameraAi);   // the game's camera is in its first-person mode
