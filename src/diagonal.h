// Diagonal running ([Movement] Diagonal, default 1). Gothic ignores forward while strafe is held (probe DM-1), so
// with forward (or back) and strafe held together and no weapon readied: the strafe key is hidden from the game
// (it runs forward with the normal run animation), the hero is turned 45 deg toward the summed direction, and the
// rendered camera is turned back to where the player aims. Yaw = atan2(at.x, at.z) in degrees; strafe right
// moves along yaw + 90 (probe DM-1).
#pragma once
#include <stdint.h>

// Gothic.ini key binding: hex, two little-endian 16-bit codes ("1d022000" = 0x021D, 0x0020). Codes < 0x100 are
// DIK keyboard codes, 0x20C + n is mouse button n; other codes are ignored.
struct KeyBinding { uint8_t dik[4]; int nDik; uint8_t mouseMask; };
KeyBinding ParseKeyBinding(const char* hex);
bool KeyBindingHeld(const KeyBinding& b, const bool keyDown[256], uint8_t mouseButtons);

struct DiagKeys { bool fwd, back, left, right; };
// +45 forward-right / back-left, -45 forward-left / back-right, 0 otherwise.
float DiagonalTargetOffset(DiagKeys k);

struct DiagState { bool init; float offset, mid, camW, lastX, lastZ, ex, ez, pitchC, lastPitch; };
struct DiagIn { DiagKeys keys; bool allowed; float heroX, heroZ, heroYaw, camYaw, dt, camPitch; };
// camDX/camDZ: world offset to add to the rendered camera position, so it trails the hero as it would if he ran
// straight along the aim (the game camera trails along his real, turned velocity: off-centre, closer; DM-5).
// camPitchCorrection: degrees to add to the rendered pitch; the game camera dips ~4 deg while he turns into or out
// of a diagonal and recovers over ~1 s, so pitch changes during the turn are held and released slowly (DM-5).
struct DiagOut { bool hideStrafe; float heroTurn, camYawCorrection, camDX, camDZ, camPitchCorrection; };
// One frame. heroTurn: degrees to add to the hero's yaw now. camYawCorrection: degrees to add to the rendered
// camera's yaw (about the hero) so it faces the aim (hero yaw minus the diagonal offset).
DiagOut DiagonalUpdate(DiagState* s, const DiagIn& in);

// Keyboard event filter (GetDeviceData records, objSize >= 16: dwOfs, dwData, ...). Tracks the real key state;
// while hide, records for keys in `strafe` are dropped; whenever the game's view differs from (real && !hide) a
// record is synthesised, so the game sees each such key down only while it is really down and not hidden. Synthesised records are appended while count < capacity (the rest wait for the
// next call). Returns the new count.
struct StrafeFilter { bool real[256], game[256]; };
unsigned StrafeFilterEvents(StrafeFilter* f, void* recs, unsigned objSize, unsigned count, unsigned capacity,
                            const bool strafe[256], bool hide);

float VobYawDeg(const float m[16]);
// Rotates right/up/at about world Y by d degrees (yaw += d); position unchanged.
void RotateYawDeg(float m[16], float d);
// Rotates the whole transform (orientation and position) about the vertical line through (px, pz).
void RotateAboutPivotYDeg(float m[16], float d, float px, float pz);
