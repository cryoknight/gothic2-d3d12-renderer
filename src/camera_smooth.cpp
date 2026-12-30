#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <float.h>
#include <string.h>
#include "camera_smooth.h"
#include "g2_addresses.h"
#include "diagonal.h"

float Smooth2Step(Smooth2* s, float raw, float dt, float rate, float scale, float snap) {
    if (!_finite(raw)) { s->init = false; return raw; }   // never store a NaN/inf: the next finite value snaps
    if (!s->init || dt > 0.25f || !(fabsf(raw - s->b) <= snap)) {
        s->init = true;
        s->a = s->b = raw;
        return raw;
    }
    if (dt <= 0) return s->b;   // no time passed (two renders in one clock step): hold, never a cut
    // Elastic (session CB-3): the further behind, the faster it follows, continuously - no clamp that switches the
    // follow speed within one frame (CB-2: choppy climbs), no slow tail after slopes or mouse look (CB-3).
    // In steps of 4 ms at most: in one step of 25 ms (40 fps) it overshoots on a slope and moves fast and slow by turns.
    const int n = (int)ceilf(dt / 0.004f);
    for (int i = 0; i < n; ++i) {
        const float e = fabsf(raw - s->b) / scale;
        const float k = 1 - expf(-dt / n * rate * (1 + e * e * e));
        s->a += (raw - s->a) * k;
        s->b += (s->a - s->b) * k;
    }
    return s->b;
}

static const float kDeg = 57.2957795f;

float CamPitchDeg(const float m[16]) {
    float y = m[6];
    y = y > 1 ? 1 : y < -1 ? -1 : y;
    return asinf(y) * kDeg;
}

// Rodrigues about the (unit) right axis; up and at are perpendicular to it, so v' = v cos d + (r x v) sin d.
static void RotateAboutRight(float m[16], float d) {
    const float r[3] = {m[0], m[4], m[8]};
    const float c = cosf(d), s = sinf(d);
    for (int col = 1; col <= 2; ++col) {
        const float v[3] = {m[col], m[4 + col], m[8 + col]};
        const float x[3] = {r[1] * v[2] - r[2] * v[1], r[2] * v[0] - r[0] * v[2], r[0] * v[1] - r[1] * v[0]};
        for (int k = 0; k < 3; ++k) m[k * 4 + col] = v[k] * c + x[k] * s;
    }
}

void CamSetPitch(float m[16], float pitchDeg) {
    const float d = (pitchDeg - CamPitchDeg(m)) / kDeg;
    if (fabsf(d) < 1e-7f) return;
    float t[16];
    memcpy(t, m, sizeof(t));
    RotateAboutRight(t, d);
    // the sign of the rotation depends on the matrix handedness: keep whichever direction reaches the target
    if (fabsf(CamPitchDeg(t) - pitchDeg) > fabsf(CamPitchDeg(m) - pitchDeg)) {
        memcpy(t, m, sizeof(t));
        RotateAboutRight(t, -d);
    }
    memcpy(m, t, sizeof(t));
}

namespace {
const float kRate = 4;                            // per second, for differences the size of the step bounce
const float kPitchScale = 0.5f, kPitchSnap = 10;  // degrees (step bounce ~0.15-0.3)
const float kHeightScale = 1.5f, kHeightSnap = 150; // cm (step bounce < 1)
struct Slot { uintptr_t vob; Smooth2 y, pitch; long long last; };
Slot g_slots[4];
bool g_on = false;
uint8_t* g_vob = nullptr;   // the vob changed by the current Before (null: nothing to restore)
float g_raw[16], g_set[16];

bool ReadVob(void* camera, uint8_t** vob, float m[16]) {
    __try {
        *vob = *(uint8_t* const*)((const uint8_t*)camera + g2::Cam_ConnectedVob);
        if (!*vob) return false;
        memcpy(m, *vob + g2::Vob_TrafoObjToWorld, 16 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool WriteVob(uint8_t* vob, const float m[16]) {
    __try { memcpy(vob + g2::Vob_TrafoObjToWorld, m, 16 * sizeof(float)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
Slot* SlotFor(uintptr_t vob) {
    Slot* oldest = &g_slots[0];
    for (Slot& s : g_slots) {
        if (s.vob == vob) return &s;
        if (s.last < oldest->last) oldest = &s;
    }
    *oldest = Slot{vob, {}, {}, 0};
    return oldest;
}
}  // namespace

void CameraSmoothEnable(bool on) {
    g_on = on;
    g_vob = nullptr;
    for (Slot& s : g_slots) s = Slot{};
}
bool CameraSmoothEnabled() { return g_on; }

namespace { float g_yawDeg = 0, g_yawPx = 0, g_yawPz = 0; }
void CameraSetYawCorrection(float deg, float pivotX, float pivotZ) {
    if (!_finite(deg) || !_finite(pivotX) || !_finite(pivotZ)) deg = 0;
    g_yawDeg = deg; g_yawPx = pivotX; g_yawPz = pivotZ;
}
namespace { float g_offX = 0, g_offY = 0, g_offZ = 0, g_offPitch = 0; bool g_swapped = false; float g_save[16]; int g_depth = 0; }
void CameraSetDiagonalOffset(float dx, float dy, float dz, float dPitch) {
    if (!_finite(dx) || !_finite(dy) || !_finite(dz) || !_finite(dPitch)) dx = dy = dz = dPitch = 0;
    g_offX = dx; g_offY = dy; g_offZ = dz; g_offPitch = dPitch;
}
namespace { float g_holdX = 0, g_holdZ = 0; bool g_hold = false; }
void CameraHoldAt(float x, float z) {
    g_hold = _finite(x) && _finite(z);
    g_holdX = x; g_holdZ = z;
}
bool CameraNearHead(const float c[16], const float h[16]) {
    const float x = c[3] - h[3], y = c[7] - h[7], z = c[11] - h[11];   // the game's own trails a runner by half a metre
    return x * x + z * z < 150 * 150 && fabsf(y) < 250;
}
bool CameraInHead(const void* ai) {
    static const char kName[] = "CAMMODFIRSTPERSON";
    if (!ai) return false;
    __try {
        const uint8_t* mode = (const uint8_t*)ai + g2::CamAI_Mode;
        const char* text = *(const char* const*)(mode + 8);
        return text && *(const uint32_t*)(mode + 12) == sizeof(kName) - 1 && !memcmp(text, kName, sizeof(kName) - 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void CameraSmoothBefore(void* camera, long long ticks, long long ticksPerSecond) {
    g_vob = nullptr;
    const bool hold = g_hold;
    g_hold = false;
    if (hold) g_offX = g_offY = g_offZ = g_offPitch = 0;    // those are for a camera behind the hero
    const float yaw = g_yawDeg, offX = g_offX, offY = g_offY, offZ = g_offZ, offPitch = g_offPitch;
    g_yawDeg = g_offX = g_offY = g_offZ = g_offPitch = 0;   // one render only
    const bool diag = yaw != 0 || offX != 0 || offY != 0 || offZ != 0 || offPitch != 0 || hold;
    if ((!g_on && !diag) || !camera) return;
    uint8_t* vob = nullptr;
    float m[16];
    if (!ReadVob(camera, &vob, m)) return;
    for (float v : m)
        if (!_finite(v)) return;   // a broken camera matrix: leave it to the engine this frame
    memcpy(g_raw, m, sizeof(m));
    // diagonal running (before smoothing, so the smoother sees a camera that never left the forward-run path)
    m[3] += offX;
    m[7] += offY;
    m[11] += offZ;
    if (offPitch != 0) CamSetPitch(m, CamPitchDeg(m) + offPitch);
    if (g_on) {
        Slot* s = SlotFor((uintptr_t)vob);
        // integer tick difference first: only the small result goes through the (24-bit under D3D7) FPU
        const float dt = s->last > 0 && ticksPerSecond > 0 ? (float)(ticks - s->last) / (float)ticksPerSecond : 1.0f;
        s->last = ticks;
        const float y = Smooth2Step(&s->y, m[7], dt, kRate, kHeightScale, kHeightSnap);
        const float p = Smooth2Step(&s->pitch, CamPitchDeg(m), dt, kRate, kPitchScale, kPitchSnap);
        if (!_finite(y) || !_finite(p)) return;
        m[7] = y;
        CamSetPitch(m, p);
    }
    if (yaw != 0) RotateAboutPivotYDeg(m, yaw, g_yawPx, g_yawPz);   // diagonal running: face the aim
    if (hold) { m[3] = g_holdX; m[11] = g_holdZ; }
    if (memcmp(m, g_raw, sizeof(m)) == 0) return;
    for (float v : m)
        if (!_finite(v)) return;
    memcpy(g_set, m, sizeof(m));
    g_vob = vob;   // swapped in only while zCCamera::Activate builds the view (CameraActivateBegin)
}

bool CameraActivateBegin(void* camera) {
    if (g_depth++ > 0) return g_swapped;   // nested (an Activate inside the draw phase): already our view
    g_swapped = false;
    if (!g_vob || !camera) return false;
    uint8_t* vob = nullptr;
    __try { vob = *(uint8_t* const*)((const uint8_t*)camera + g2::Cam_ConnectedVob); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (vob != g_vob) return false;   // another camera (an item preview)
    __try { memcpy(g_save, vob + g2::Vob_TrafoObjToWorld, sizeof(g_save)); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    g_swapped = WriteVob(vob, g_set);
    return g_swapped;
}
void CameraActivateEnd() {
    if (g_depth > 0 && --g_depth > 0) return;   // the outer swap restores
    if (!g_swapped) return;
    g_swapped = false;
    WriteVob(g_vob, g_save);   // exactly what the engine had: its camera logic never starts from ours
}

void CameraSmoothAfter() {
    // g_vob stays until the next Before: activations after the world render (focus names, effects) get this frame's
    // view too. Only the Activate window ever holds our camera in the vob.
    if (g_swapped) WriteVob(g_vob, g_save);   // never left in (an unbalanced swap)
    g_swapped = false;
    g_depth = 0;
}
float CameraTrueFovV(float h, float v, int width, int height) {
    if (!(h > 1 && h < 170) || width <= 0 || height <= 0) return v;   // no picture yet: SetViewport asks again
    const double rad = 3.14159265358979 / 360;
    return (float)(atan(tan(h * rad) * height / width) / rad);
}
