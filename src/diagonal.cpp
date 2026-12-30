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

void StrafeFilterForgetReal(StrafeFilter* f) { memset(f->real, 0, sizeof(f->real)); }
bool DiagonalNoteOwner(DiagState* s, const void* hero, const void* world) {
    if (s->hero == hero && s->world == world) return false;
    *s = DiagState{};   // nothing turns: the new hero keeps the heading he was loaded with
    s->hero = hero;
    s->world = world;
    return true;
}
bool StrafeHideNow(bool drawHide, DiagKeys keysNow) { return drawHide || DiagonalTargetOffset(keysNow) != 0; }
float DiagonalTargetOffset(DiagKeys k) {
    if (k.fwd == k.back || k.left == k.right) return 0;
    return (k.fwd == k.right) ? 45.0f : -45.0f;
}

static void RotY(float& x, float& z, float c, float s);

static const float kStep = 0.4f;
static float MeanOver(StepMean* s, float y, float dt, float time) {   // the newest y is noted too
    // above 500 fps the newest one is replaced, so that a whole step always fits
    if (s->n > 1 && s->dt[s->n - 1] + dt < 0.004f) { s->dt[s->n - 1] += dt; s->y[s->n - 1] = y; }
    else {
        if (s->n == StepMean::kMax) {
            memmove(s->dt, s->dt + 1, sizeof(float) * (s->n - 1));
            memmove(s->y, s->y + 1, sizeof(float) * (s->n - 1));
            --s->n;
        }
        s->dt[s->n] = dt; s->y[s->n++] = y;
    }
    // the mean of the last step, relative to y (the game's FPU has 24 bits); lines between the frames
    float sum = 0, len = 0;
    int i = s->n - 1;
    for (; i > 0 && len < time; --i) {
        const float d = s->dt[i], a = s->y[i] - y, b = s->y[i - 1] - y;
        if (!(d > 0)) continue;
        const float part = fminf(d, time - len);
        sum += (a + (b - a) * 0.5f * part / d) * part;
        len += part;
    }
    if (i > 0) {   // older ones are not needed any more
        memmove(s->dt, s->dt + i, sizeof(float) * (s->n - i));
        memmove(s->y, s->y + i, sizeof(float) * (s->n - i));
        s->n -= i;
    }
    return len > 0 ? y + sum / len : y;
}
float StepMeanAdd(StepMean* s, float y, float dt) {
    const float kSoft = 2, kDamp = 1.4f;   // softer falls behind for long, stiffer shows the bumps in the ground
    if (!_finite(y)) { s->n = 0; return y; }
    if (s->n > 0 && !(fabsf(y - s->y[s->n - 1]) <= 200)) s->n = 0;   // a teleport
    if (s->n == 0) { s->h = s->m = y; s->v = 0; }
    const float mean = MeanOver(s, y, dt, kStep);
    const int n = (int)ceilf(dt / 0.004f);   // small steps: the same at any frame rate
    for (int k = 0; k < n; ++k) {
        const float at = s->m + (mean - s->m) * (k + 0.5f) / n, t = dt / n;   // evenly on within the frame: else it runs ahead by half a frame
        const float e = at + s->v * kStep / 2 - s->h;   // the mean is where he was half a step ago
        s->v += kSoft * kSoft * e * t;
        s->h += (s->v + 2 * kDamp * kSoft * e) * t;
    }
    s->m = mean;
    return s->h;
}

float SteadyDistance(StepMean* s, float dist, float dt) {
    if (!(dt > 0) || dt > 0.25f || !(dist > 100 && dist < 700)) { s->n = 0; return 0; }   // a pause; in his head; a scene's camera
    if (s->n > 0 && fabsf(dist - s->y[s->n - 1]) > 5 + 1000 * dt) s->n = 0;   // a wall, a cut: running makes 300 cm/s at most
    const float d = MeanOver(s, dist, dt, 2 * kStep) - dist, want = fminf(fmaxf(d, -12), 12);
    if (want != d)   // the distance itself changes: what was before comes along, so that nothing is made up for later (to and fro)
        for (int i = 0; i < s->n - 1; ++i) s->y[i] += want - d;
    return want;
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
        s->camMode = 0;
        s->avgY.n = 0;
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
    // held at full weight while the game camera is still swinging back after a diagonal (camMode 2, which mode 1 becomes further down:
    // the frame between them must not let go, else the view turns by a part of that swing for one frame)
    if (hide || fabsf(s->offset) > 0.5f || s->camMode == 1 || s->camMode == 2) s->camW = 1;
    else s->camW *= expf(-in.dt / 0.4f);
    if (s->camW < 0.01f) s->camW = 0;
    const float aim = in.heroYaw + step - s->offset;
    o.camYawCorrection = -Wrap(in.camYaw - aim) * s->camW;
    // Held camera (DM-7). The game camera, relative to the hero, in the aim frame (after the yaw correction turns it
    // about the hero): along / lateral, height above the hero's average height, pitch.
    const float corr = o.camYawCorrection, cc = cosf(corr / kDeg), cs = sinf(corr / kDeg);
    const float aimR = (in.camYaw + corr) / kDeg, fx = sinf(aimR), fz = cosf(aimR);
    float ox = in.camX - in.heroX, oz = in.camZ - in.heroZ;
    RotY(ox, oz, cc, cs);
    const float avgY = StepMeanAdd(&s->avgY, in.heroY, in.dt);   // the run bob (~8 cm) removed
    const float gA = ox * fx + oz * fz, gL = ox * fz - oz * fx, gU = in.camY - avgY, gP = in.camPitch;
    if (!_finite(gA) || !_finite(gL) || !_finite(gU) || !_finite(gP)) { s->camMode = 0; return o; }
    if (!had) s->camMode = 0;
    // a wall: the game's camera much closer than the held one, still behind the hero in about the same direction
    const float dG = sqrtf(gA * gA + gL * gL), dR = sqrtf(s->rA * s->rA + s->rL * s->rL);
    const bool wall = s->camMode != 0 && dR > 1 && dG < 0.8f * dR && gA * s->rA + gL * s->rL > 0.7f * dG * dR;
    const bool jump = fabsf(gA - s->gA) > 150 || fabsf(gL - s->gL) > 150 || fabsf(gU - s->gU) > 150;
    const bool cut = had && ((jump && !wall) || fabsf(gP - s->gP) > 20);   // a pull-in at a wall is not a cut
    if (cut) s->camMode = 0;   // a camera cut (dialog, teleport): the game's camera, held again from there
    const bool turned = hide || fabsf(s->offset) > 0.5f;
    if (turned) {
        if (s->camMode == 0) {   // hold what was last shown (this frame's game camera has already started to move)
            const bool prev = had && !cut;
            s->rA = prev ? s->gA : gA; s->rL = prev ? s->gL : gL; s->rU = prev ? s->gU : gU; s->rP = prev ? s->gP : gP;
        }
        s->camMode = 1;
    } else if (s->camMode == 1) {
        s->camMode = 2;   // keep holding until the game camera has stopped swinging back
        s->holdT = s->settleT = 0;
    }
    const float yd = Wrap(in.camYaw - aim);
    if (s->camMode == 2) {
        const float inv = 1 / in.dt;
        const bool still = fabsf(yd) < 2 && fabsf(yd - s->lastYd) * inv < 10 && fabsf(gA - s->gA) * inv < 30 &&
                           fabsf(gL - s->gL) * inv < 30 && fabsf(gU - s->gU) * inv < 30 && fabsf(gP - s->gP) * inv < 3;
        s->holdT += in.dt;
        s->settleT = still ? s->settleT + in.dt : 0;
        if (s->settleT >= 0.1f || s->holdT > 2.5f) s->camMode = 3;   // then ease the small rest
    }
    s->lastYd = yd;
    // mouse look up/down: the game's own tilt passes (it lags the mouse), but no more of it than the mouse asked for, and only its way:
    // the rest is the game camera's swing. One mouse step tilts the game's camera by 0.06 to 0.13 deg (recorded sessions).
    // What is not used soon is forgotten (0.15 s, about the game's own lag), else a long look saves up enough for a whole swing.
    s->mouseP = cut || !had ? 0 : s->mouseP * expf(-in.dt / 0.15f) - 0.15f * (float)in.mouseDy;
    if (s->mouseP != 0) {
        const float d = gP - s->gP;
        const float pass = d * s->mouseP <= 0 ? 0 : fabsf(d) < fabsf(s->mouseP) ? d : s->mouseP;
        s->mouseP -= pass;
        const float p0 = s->rP / kDeg, p1 = (s->rP + pass) / kDeg;
        if ((s->camMode == 1 || s->camMode == 2) && pass != 0 && fabsf(p0) < 1.4f && fabsf(p1) < 1.4f) {   // the camera circles the point over the hero that it looks at
            const float dist = sqrtf(s->rA * s->rA + s->rL * s->rL), len = dist / cosf(p0);
            const float n = cosf(p1) / cosf(p0);
            s->rU += len * (sinf(p0) - sinf(p1));
            s->rA *= n; s->rL *= n; s->lim *= n;
            s->rP += pass;
        }
    }
    if (s->camMode == 3) {
        const float k = 1 - expf(-in.dt / 0.4f);
        s->rA += (gA - s->rA) * k; s->rL += (gL - s->rL) * k; s->rU += (gU - s->rU) * k; s->rP += (gP - s->rP) * k;
        if (fabsf(gA - s->rA) < 0.5f && fabsf(gL - s->rL) < 0.5f && fabsf(gU - s->rU) < 0.5f && fabsf(gP - s->rP) < 0.05f)
            s->camMode = 0;
    }
    s->gA = gA; s->gL = gL; s->gU = gU; s->gP = gP;
    if (s->camMode == 0) { s->lim = 0; s->wallB = 0; return o; }
    // in at once where the game's camera meets a wall, back out gently once it is clear
    const float dHeld = sqrtf(s->rA * s->rA + s->rL * s->rL);
    // (without a wall test of our own; with it this would only mistake a hero slowed by an obstacle for a wall)
    const bool wallNow = !in.trace && dHeld > 1 && dG < 0.8f * dHeld && gA * s->rA + gL * s->rL > 0.7f * dG * dHeld;
    const float want = wallNow ? dG : dHeld;
    if (!(s->lim > 0)) s->lim = dHeld;
    s->lim += (want - s->lim) * (1 - expf(-in.dt / (want < s->lim ? 0.04f : 0.35f)));
    if (s->lim > dHeld) s->lim = dHeld;
    const float sc = dHeld > 1 ? s->lim / dHeld : 1;
    float x = (s->rA * fx + s->rL * fz) * sc, z = (s->rA * fz - s->rL * fx) * sc;   // wanted offset, aim frame -> world
    float y = avgY + s->rU;
    if (in.trace) {   // our own wall test on the line the shown camera is on: from the hero's chest out to it
        const float st[3] = {in.heroX, in.heroY + 60, in.heroZ}, en[3] = {in.heroX + x, y, in.heroZ + z};
        const float dy = y - st[1], len = sqrtf(x * x + dy * dy + z * z);
        const float f = len > 1 ? in.trace(in.traceCtx, st, en) : 1;
        float clear = f < 1 ? f - 25 / len : 1;   // 25 cm in front of the wall
        clear = clear < 0 ? 0 : clear > 1 ? 1 : clear;
        const float want = _finite(clear) ? 1 - clear : 0;
        if (want > s->wallB) s->wallB = want;                                   // in at once
        else s->wallB += (want - s->wallB) * (1 - expf(-in.dt / 0.35f));      // out gently
        const float k = 1 - s->wallB;
        x *= k; z *= k; y = st[1] + dy * k;
    }
    RotY(x, z, cc, -cs);                                               // before the yaw correction
    o.camDX = in.heroX + x - in.camX;
    o.camDZ = in.heroZ + z - in.camZ;
    o.camDY = y - in.camY;
    o.camPitchCorrection = s->rP - gP;
    if (!_finite(o.camDX) || !_finite(o.camDY) || !_finite(o.camDZ) || !_finite(o.camPitchCorrection)) {
        o.camDX = o.camDY = o.camDZ = o.camPitchCorrection = 0;
        s->camMode = 0;
    }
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
