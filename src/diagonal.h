// Diagonal running ([Movement] Diagonal, default 1). Gothic ignores forward while strafe is held (probe DM-1), so
// with forward (or back) and strafe held together and no weapon readied: the strafe key is hidden from the game
// (it runs forward with the normal run animation), the hero is turned 45 deg toward the summed direction, and the
// rendered camera is turned back to where the player aims. Yaw = atan2(at.x, at.z) in degrees; strafe right
// moves along yaw + 90 (probe DM-1).
#pragma once
#include <stdint.h>
#include "camera_smooth.h"

// Gothic.ini key binding: hex, two little-endian 16-bit codes ("1d022000" = 0x021D, 0x0020). Codes < 0x100 are
// DIK keyboard codes, 0x20C + n is mouse button n; other codes are ignored.
struct KeyBinding { uint8_t dik[4]; int nDik; uint8_t mouseMask; };
KeyBinding ParseKeyBinding(const char* hex);
bool KeyBindingHeld(const KeyBinding& b, const bool keyDown[256], uint8_t mouseButtons);

// The hero's height without his step bounce: the mean over exactly one step (he runs 2.5 steps a second at any frame rate, recorded
// sessions), then followed softly by h, which knows the climbing speed v and so does not fall behind on a hill. An elastic filter
// did, and let the whole bounce through there (user: "the camera is bobbing up and down too much").
struct StepMean { enum { kMax = 512 }; int n; float dt[kMax], y[kMax], h, v, m; };   // the last step, newest last; dt: since the one before; m: the last mean
float StepMeanAdd(StepMean* s, float y, float dt);
// How much longer (cm) the way from the hero out to the camera should be, dist being the game's. The hero runs in surges, one at each step, and
// the game's camera follows late: 17 cm to and fro (user: "the camera seems to pull back a bit then suddenly pull forward over
// and over"). Kept at its mean over two steps (one leg pushes harder), at most 12 cm off the game's. A sudden pull-in or a cut is the game's at once.
float SteadyDistance(StepMean* s, float dist, float dt);
struct DiagKeys { bool fwd, back, left, right; };
// +45 forward-right / back-left, -45 forward-left / back-right, 0 otherwise.
float DiagonalTargetOffset(DiagKeys k);
// Decided at each keyboard read, with the keys as of that read: a strafe press that starts a diagonal never reaches the
// game (it would start the strafe animation for a frame, and the hero shuffles before running on).
bool StrafeHideNow(bool drawHide, DiagKeys keysNow);

// camMode: 0 the rendered camera is the game's; 1 held; 2 handing back. r*: the held camera relative to the hero
// (along / lateral in the aim frame, cm; up above the hero's average height, cm; pitch, deg). g*: last game camera.
struct DiagState {
    bool init; float offset, mid, camW, lastX, lastZ;
    int camMode; float rA, rL, rU, rP, gA, gL, gU, gP, mouseP; StepMean avgY;   // mouseP: tilt the mouse asked for lately and has not got yet (deg)
    float holdT, settleT, lastYd;   // after the diagonal: held until the game camera settles
    const void* hero; const void* world;   // whose state this is (DiagonalNoteOwner)
    float lim;   // shown distance behind the hero (cm): comes in where the game pulls its camera in at a wall; 0 unset
    float wallB;   // blocked part of the way out to the held camera (our own wall test), 0 clear .. 1
};
// camX/Y/Z: the game camera's position; mouseDy: vertical mouse counts the game read this frame.
struct DiagIn {
    DiagKeys keys; bool allowed; float heroX, heroZ, heroYaw, camYaw, dt, camPitch;
    float heroY, camX, camY, camZ; int mouseDy;
    // wall test from start to end (world cm): the clear fraction of the way, 1 when nothing is hit. Null: none.
    float (*trace)(void* ctx, const float start[3], const float end[3]);
    void* traceCtx;
};
// Held camera (DM-7; user: "it needs to not move at all, or tilt"): while the hero runs diagonally, the rendered
// camera keeps the distance, side offset, height and pitch it had when the diagonal began, relative to the hero
// and the aim; its height follows the hero's average height (the run bob removed). Mouse look up/down still
// applies (as much tilt as the mouse asked for, the camera circling the hero); a camera cut (dialog) drops the hold; afterwards it eases back to the game camera (~0.4 s).
// camDX/DY/DZ: world offset to add to the game camera's position, and camPitchCorrection degrees to its pitch,
// before the yaw correction (which turns the camera about the hero).
struct DiagOut { bool hideStrafe; float heroTurn, camYawCorrection, camDX, camDY, camDZ, camPitchCorrection; };
// One frame. heroTurn: degrees to add to the hero's yaw now. camYawCorrection: degrees to add to the rendered
// camera's yaw (about the hero) so it faces the aim (hero yaw minus the diagonal offset).
DiagOut DiagonalUpdate(DiagState* s, const DiagIn& in);

// Keyboard event filter (GetDeviceData records, objSize >= 16: dwOfs, dwData, ...). Tracks the real key state;
// while hide, records for keys in `strafe` are dropped; whenever the game's view differs from (real && !hide) a
// record is synthesised, so the game sees each such key down only while it is really down and not hidden. Synthesised records are appended while count < capacity (the rest wait for the
// next call). Returns the new count.
struct StrafeFilter { bool real[256], game[256]; };
// Focus or device lost: the real keys are unknown, taken as up (what the game still holds is released on the next read).
void StrafeFilterForgetReal(StrafeFilter* f);
// Note the hero and world this frame is for; a new hero or world (load, level change) starts from scratch, without
// turning the loaded hero. True when it reset.
bool DiagonalNoteOwner(DiagState* s, const void* hero, const void* world);
unsigned StrafeFilterEvents(StrafeFilter* f, void* recs, unsigned objSize, unsigned count, unsigned capacity,
                            const bool strafe[256], bool hide);

float VobYawDeg(const float m[16]);
// Rotates right/up/at about world Y by d degrees (yaw += d); position unchanged.
void RotateYawDeg(float m[16], float d);
// Rotates the whole transform (orientation and position) about the vertical line through (px, pz).
void RotateAboutPivotYDeg(float m[16], float d, float px, float pz);
