#include <math.h>
#include <float.h>
#include <string.h>
#include "diagonal.h"

static const float kDeg = 57.2957795f;

void DiagonalDolly(float m[16], float heroX, float heroZ, float rest, float w) {
    if (!(w > 0)) return;
    if (w > 1) w = 1;
    const float ax = m[2], ay = m[6], az = m[10];
    const float ah = sqrtf(ax * ax + az * az);
    if (!(ah > 0.2f) || !_finite(rest)) return;   // looking (almost) straight up or down: leave it
    const float ux = ax / ah, uz = az / ah;        // horizontal view direction; n = (uz, -ux) points right
    const float vx = heroX - m[3], vz = heroZ - m[11];
    const float along = vx * ux + vz * uz, lat = vx * uz - vz * ux;
    const float lag = along - rest;
    const float want = rest + sqrtf(lag * lag + lat * lat);
    const float s = (want - along) / ah * w;       // back along the 3D view direction: aim and tilt kept
    m[3] -= ax * s; m[7] -= ay * s; m[11] -= az * s;
    m[3] += uz * lat * w; m[11] -= ux * lat * w;   // sideways: the hero straight ahead
}

static int Hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
KeyBinding ParseKeyBinding(const char* hex) {
    KeyBinding b = {};
    if (!hex) return b;
    for (int i = 0; b.nDik < 4; i += 4) {
        int v[4];
        for (int k = 0; k < 4; ++k) {
            v[k] = hex[i + k] ? Hex(hex[i + k]) : -1;
            if (v[k] < 0) return b;
        }
        const int code = (v[0] << 4 | v[1]) | (v[2] << 4 | v[3]) << 8;   // little-endian 16-bit
        if (code > 0 && code < 0x100) b.dik[b.nDik++] = (uint8_t)code;
        else if (code >= 0x20C && code < 0x20C + 8) b.mouseMask |= (uint8_t)(1 << (code - 0x20C));
    }
    return b;
}
bool KeyBindingHeld(const KeyBinding& b, const bool keyDown[256], uint8_t mouseButtons) {
    for (int i = 0; i < b.nDik; ++i)
        if (keyDown[b.dik[i]]) return true;
    return (b.mouseMask & mouseButtons) != 0;
}

float DiagonalTargetOffset(DiagKeys k) {
    if (k.fwd == k.back || k.left == k.right) return 0;
    return (k.fwd == k.right) ? 45.0f : -45.0f;
}

static float Wrap(float d) {   // to (-180, 180]
    d = fmodf(d, 360.0f);
    if (d > 180) d -= 360;
    if (d <= -180) d += 360;
    return d;
}

DiagOut DiagonalUpdate(DiagState* s, const DiagIn& in) {
    DiagOut o = {};
    const bool hide = in.allowed && DiagonalTargetOffset(in.keys) != 0;
    o.hideStrafe = hide;
    o.rest = s->restKnown ? s->rest : 200.0f;   // session DM-3: ~197 cm until learned
    o.dollyW = s->dollyW;
    if (!(in.dt > 0) || in.dt > 0.25f || !_finite(in.heroYaw) || !_finite(in.camYaw) || !_finite(in.heroX) ||
        !_finite(in.heroZ)) {
        s->init = false;   // a pause or a broken frame: speed is unknown, nothing turns
        s->still = 0;
        return o;
    }
    float speed = 0;
    if (s->init) speed = sqrtf((in.heroX - s->lastX) * (in.heroX - s->lastX) + (in.heroZ - s->lastZ) * (in.heroZ - s->lastZ)) / in.dt;
    // the camera's rest distance: where it settles behind the standing hero (not in a dialog: it is behind him)
    const float cah = sqrtf(in.camAtX * in.camAtX + in.camAtZ * in.camAtZ);
    s->still = speed < 10 ? s->still + in.dt : 0;
    if (cah > 0.2f && _finite(in.camX) && _finite(in.camZ) && s->still >= 0.3f) {
        const float ux = in.camAtX / cah, uz = in.camAtZ / cah, vx = in.heroX - in.camX, vz = in.heroZ - in.camZ;
        const float along = vx * ux + vz * uz, lat = vx * uz - vz * ux;
        if (along > 80 && along < 800 && fabsf(lat) < 0.2f * along) {
            if (!s->restKnown) { s->rest = along; s->restKnown = true; }
            else s->rest += (along - s->rest) * (1 - expf(-in.dt / 0.5f));
            o.rest = s->rest;
        }
    }
    s->init = true;
    s->lastX = in.heroX;
    s->lastZ = in.heroZ;
    // turn only once he is running (not standing in a dialog with keys held), but keep turning when slowed
    const float target = hide && (speed > 20 || fabsf(s->offset) > 1) ? DiagonalTargetOffset(in.keys) : 0;
    // two-stage ease (0.06 s each): the turn starts and ends gently, ~0.25 s for 45 deg; at most 400 deg/s
    const float k = 1 - expf(-in.dt / 0.06f);
    s->mid += (target - s->mid) * k;
    float step = (s->mid - s->offset) * k;
    const float maxStep = 400 * in.dt;
    step = step > maxStep ? maxStep : step < -maxStep ? -maxStep : step;
    if (fabsf(target - s->offset) < 0.01f && fabsf(target - s->mid) < 0.01f) { s->mid = target; step = target - s->offset; }
    s->offset += step;
    o.heroTurn = step;
    // the camera follows the aim while the hero is turned; afterwards it hands back to the game over ~0.15 s
    if (hide || fabsf(s->offset) > 0.5f) s->camW = 1;
    else s->camW *= expf(-in.dt / 0.15f);
    if (s->camW < 0.01f) s->camW = 0;
    // the camera keeps its forward-running distance while running diagonally; fades over ~0.2 s
    s->dollyW += ((hide ? 1.0f : 0.0f) - s->dollyW) * (1 - expf(-in.dt / 0.2f));
    if (s->dollyW < 0.01f) s->dollyW = 0;
    if (s->dollyW > 0.99f) s->dollyW = 1;
    o.dollyW = s->dollyW;
    const float aim = in.heroYaw + step - s->offset;
    o.camYawCorrection = -Wrap(in.camYaw - aim) * s->camW;
    return o;
}

unsigned StrafeFilterEvents(StrafeFilter* f, void* recs, unsigned objSize, unsigned count, unsigned capacity,
                            const bool strafe[256], bool hide) {
    if (!recs || objSize < 16) return count;
    uint8_t* r = (uint8_t*)recs;
    unsigned out = 0;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t ofs, data;
        memcpy(&ofs, r + i * objSize, 4);
        memcpy(&data, r + i * objSize + 4, 4);
        if (ofs < 256) f->real[ofs] = (data & 0x80) != 0;
        if (ofs < 256 && strafe[ofs]) {
            if (hide) continue;                     // the game keeps its view; re-synthesised below when shown
            f->game[ofs] = f->real[ofs];            // shown: passes as it is (a quick tap keeps both halves)
        }
        if (out != i) memmove(r + out * objSize, r + i * objSize, objSize);
        ++out;
    }
    for (int k = 0; k < 256 && out < capacity; ++k) {
        if (!strafe[k]) continue;
        const bool want = f->real[k] && !hide;
        if (want == f->game[k]) continue;
        uint8_t* rec = r + out * objSize;
        memset(rec, 0, objSize);
        const uint32_t ofs = (uint32_t)k, data = want ? 0x80 : 0;
        memcpy(rec, &ofs, 4);
        memcpy(rec + 4, &data, 4);
        f->game[k] = want;
        ++out;
    }
    return out;
}

float VobYawDeg(const float m[16]) { return atan2f(m[2], m[10]) * kDeg; }

static void RotY(float& x, float& z, float c, float s) {
    const float nx = x * c + z * s, nz = z * c - x * s;
    x = nx;
    z = nz;
}
void RotateYawDeg(float m[16], float d) {
    const float c = cosf(d / kDeg), s = sinf(d / kDeg);
    for (int col = 0; col < 3; ++col) RotY(m[col], m[8 + col], c, s);
}
void RotateAboutPivotYDeg(float m[16], float d, float px, float pz) {
    RotateYawDeg(m, d);
    const float c = cosf(d / kDeg), s = sinf(d / kDeg);
    float x = m[3] - px, z = m[11] - pz;
    RotY(x, z, c, s);
    m[3] = px + x;
    m[11] = pz + z;
}
