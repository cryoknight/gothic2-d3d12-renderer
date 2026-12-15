#include <math.h>
#include <float.h>
#include <string.h>
#include "diagonal.h"

static const float kDeg = 57.2957795f;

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
    if (!(in.dt > 0) || in.dt > 0.25f || !_finite(in.heroYaw) || !_finite(in.camYaw) || !_finite(in.heroX) ||
        !_finite(in.heroZ) || !_finite(in.camPitch)) {
        s->init = false;   // a pause or a broken frame: speed is unknown, nothing turns; camera corrections restart
        s->ex = s->ez = s->pitchC = 0;
        return o;
    }
    const bool had = s->init;
    const float vx = had ? (in.heroX - s->lastX) / in.dt : 0, vz = had ? (in.heroZ - s->lastZ) / in.dt : 0;
    const float speed = sqrtf(vx * vx + vz * vz);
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
    const float aim = in.heroYaw + step - s->offset;
    o.camYawCorrection = -Wrap(in.camYaw - aim) * s->camW;
    // The game camera trails a point that follows the hero (first order, ~0.4 s; DM-5). Keep the difference between
    // that trail and the trail of a hero running unturned (his velocity rotated back by the offset): adding it puts
    // the rendered camera behind the hero along the aim, at the forward-running distance. Zero when not turned.
    {
        const float tau = 0.4f, c = cosf(-s->offset / kDeg), sn = sinf(-s->offset / kDeg);
        const float hx = vx * c + vz * sn, hz = vz * c - vx * sn;   // RotY by -offset
        const float k2 = 1 - expf(-in.dt / tau);
        s->ex += ((vx - hx) * tau - s->ex) * k2;
        s->ez += ((vz - hz) * tau - s->ez) * k2;
        const float len = sqrtf(s->ex * s->ex + s->ez * s->ez);
        if (len > 200) { s->ex *= 200 / len; s->ez *= 200 / len; }
        if (len < 0.01f && fabsf(s->offset) < 0.01f) s->ex = s->ez = 0;
    }
    // pitch: while the hero is turning, cancel the game camera's pitch changes; afterwards hand back over ~0.7 s
    if (had) {
        if (fabsf(step) > 20 * in.dt) s->pitchC -= in.camPitch - s->lastPitch;
        else s->pitchC *= expf(-in.dt / 0.7f);
        s->pitchC = s->pitchC > 10 ? 10 : s->pitchC < -10 ? -10 : s->pitchC;
        if (fabsf(s->pitchC) < 0.001f) s->pitchC = 0;
    }
    s->lastPitch = in.camPitch;
    o.camDX = s->ex;
    o.camDZ = s->ez;
    o.camPitchCorrection = s->pitchC;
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
