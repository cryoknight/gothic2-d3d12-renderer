// The air in front of the camera (air.h). CSAir: the light arriving in each cell and how thick the mist is there, smoothed over
// time. CSAirSum: added up from the camera on. PSAir: over the picture.
#include "rt_light.hlsli"
Texture3D<float4> airOld : register(t8, space3);      // rgb: light, a: thickness per m; of the frame before
Texture3D<float4> airNow : register(t9, space3);
Texture3D<float4> airSum : register(t10, space3);     // rgb: light coming from up to here, a: how much of what lies behind is seen
Texture2D<float> airDepth : register(t12, space3);
RWTexture3D<float4> outAir : register(u4, space1);
RWTexture3D<float4> outSum : register(u5, space1);

static const float3 kAir = float3(160, 90, 64);
static const float kAirFar = 16000, kCurve = 4;       // cm; thinner cells near the camera
float AirZ(float w) { return kAirFar * (exp(kCurve * w) - 1) / (exp(kCurve) - 1); }
float AirW(float z) { return log(1 + saturate(z / kAirFar) * (exp(kCurve) - 1)) / kCurve; }
float4 AirAt(Texture3D<float4> t, float3 uvw) { return t.SampleLevel(rtWrap, clamp(uvw, 0.5 / kAir, 1 - 0.5 / kAir), 0); }

float Hash3(int3 p) { return (Hash(p.x + Hash(p.y + Hash(p.z))) >> 8) / 16777216.0; }
float Noise3(float3 p) {
    const int3 i = (int3)floor(p);
    const float3 f = p - i, u = f * f * (3 - 2 * f);
    float s = 0;
    for (uint k = 0; k < 8; ++k) {
        const int3 o = int3(k & 1, (k >> 1) & 1, k >> 2);
        const float3 w = lerp(1 - u, u, (float3)o);
        s += w.x * w.y * w.z * Hash3(i + o);
    }
    return s;
}
// In a building: what is straight above was built. Under rock or trees one is outside, and nothing is above the highest surface.
bool Indoors(float3 p) {
    if (airMap.z > 0 && p.y > openGround.SampleLevel(rtWrap, clamp((p.xz - airMap.xy) * airMap.z, 0.002, 0.998), 0).x + 400) return false;
    RayDesc r;
    r.Origin = p; r.Direction = float3(0, 1, 0); r.TMin = 0; r.TMax = 4000;
    const RtFound f = RtTrace(r, 1, alphaRef, false);
    return f.t >= 0 && (rtGeometry[f.geometry].flags & 2);
}
// Thickness per m. Thin haze everywhere; mist lies on the ground, most of it in hollows, in slowly drifting banks.
float Thickness(float3 p) {
    float t = airHaze;
    if (airMap.z > 0) {
        const float2 g = openGround.SampleLevel(rtWrap, clamp((p.xz - airMap.xy) * airMap.z, 0.002, 0.998), 0).xy;
        float up = (p.y - g.x) / 100;                     // m above the ground
        t *= exp(-max(up - 10, 0) / 25);                  // thin above the tree tops: the sky stays clear
        if (airMist > 0) {
            float hollow = lerp(0.22, 1, smoothstep(0, 900, g.y));
            if (up < -1) {                                // under a rock: the floor is below
                RayDesc r;
                r.Origin = p; r.Direction = float3(0, -1, 0); r.TMin = 0; r.TMax = 1500;
                const float t1 = RtTrace(r, 1, alphaRef, false).t;
                up = t1 < 0 ? 15 : t1 / 100;
                hollow = 0.5;
            }
            const float3 q = p / float3(1400, 500, 1400) + float3(airTime * 0.020, 0, airTime * 0.013);
            const float banks = smoothstep(0.30, 0.75, 0.65 * Noise3(q) + 0.35 * Noise3(q * 2.7 + 9));
            t += airMist * hollow * exp(-max(up, 0) / lerp(2, 4.5, hollow)) * lerp(0.25, 1.6, banks);
        }
    }
    return t;
}
// How light turns in haze: most of it goes on forward. 1 for light that goes everywhere alike.
float Forward(float mu, float g) { return (1 - g * g) / pow(max(1 + g * g - 2 * g * mu, 1e-3), 1.5); }
float Turned(float mu) { return min(0.55 * Forward(mu, 0.72) + 0.45 * Forward(mu, 0.1), 6); }

[numthreads(4, 4, 4)]
void CSAir(uint3 id : SV_DispatchThreadID) {
    const float3 mid = (id + 0.5) / kAir;
    const float2 midPx = viewport.xy + mid.xy * viewport.zw + jitterNdc * float2(0.5, -0.5) * viewport.zw;
    const float3 at = cam + RayDir(midPx) * AirZ(mid.z);
    float4 was = -1;
    if (historyOn > 0) {
        const float4 q = mul(float4(at, 1), airBack);
        const float3 uvw = float3(q.xy / max(q.w, 1e-3) * float2(0.5, -0.5) + 0.5, AirW(q.w));
        if (q.w > 0 && all(uvw.xy > -0.01) && all(uvw.xy < 1.01) && q.w < kAirFar * 1.02) was = AirAt(airOld, uvw);
    }
    const bool fresh = was.a < 0;
    if (!fresh && ((id.x + id.y + id.z + frame) & 1)) { outAir[id] = was; return; }   // every other cell in turn
    const float start = Hash3(id);
    const float3 r = float3(Turn(frac(start * 17.13), 0.8191725), Turn(frac(start * 53.7), 0.6710436), Turn(start, 0.5497005));
    const float3 uvw = (id + r) / kAir;
    const float z = AirZ(uvw.z);
    const float3 way = RayDir(viewport.xy + uvw.xy * viewport.zw + jitterNdc * float2(0.5, -0.5) * viewport.zw), p = cam + way * z, v = normalize(way);
    if (Indoors(at)) { outAir[id] = float4(fresh ? 0 : was.rgb, 0); return; }   // at once: no mist drifts in; by the cell's middle, else one a wall cuts would flicker
    float3 light = 0;
    const float ls = Lum(sunCol), lm = Lum(moonCol);
    if (ls > 1e-4 && sunDir.y > -0.05 && !Blocked(p, sunDir, 1e6, 7)) light += 1.7 * sunCol * Turned(dot(v, sunDir));    // more than its share: shafts are what one looks for
    if (lm > 1e-5 && moonDir.y > -0.05 && !Blocked(p, moonDir, 1e6, 7)) light += 1.3 * moonCol * Turned(dot(v, moonDir));
    const uint list = LampsAt(p), count = list & 255;      // one lamp, chosen by its light, for all
    float sum = 0;
    for (uint i = 0; i < count; ++i) { const Lamp l = LampAt(LampIndex(list, i)); sum += Lum(l.color) * Falloff(length(l.pos - p), l.range); }
    if (sum > 1e-4) {
        float left = Turn(frac(start * 91.7), 0.6180340) * sum;
        for (uint n = 0; n < count; ++n) {
            const Lamp l = LampAt(LampIndex(list, n));
            const float d = length(l.pos - p), w = Lum(l.color) * Falloff(d, l.range);
            left -= w;
            if (w <= 0 || (left > 0 && n + 1 < count)) continue;
            const float3 to = (l.pos - p) / max(d, 1e-3);
            if (!Blocked(p, to, d - 2, 1) && !Blocked(p, to, d - 35, 6)) light += 0.6 * l.color * Falloff(d, l.range) * sum / w * min(Turned(dot(v, to)), 2);
            break;
        }
    }
    light += 0.4 * (ProbeLight(p, float3(0, 1, 0)) + ProbeLight(p, float3(0, -1, 0))) + Seeping(p, 0);
    const float4 now = float4(min(light, 12), Thickness(p));
    outAir[id] = fresh ? now : lerp(was, now, 0.12);
}
[numthreads(8, 8, 1)]
void CSAirSum(uint3 id : SV_DispatchThreadID) {
    const float2 px = viewport.xy + (id.xy + 0.5) / kAir.xy * viewport.zw;
    const float lengthen = length(RayDir(px));
    float3 sum = 0;
    float through = 1, z = 0;
    [loop] for (uint k = 0; k < (uint)kAir.z; ++k) {
        const float4 a = airNow[uint3(id.xy, k)];
        const float to = AirZ((k + 1) / kAir.z), pass = exp(-max(a.a, 0) * (to - z) * lengthen / 100);
        sum += through * (1 - pass) * a.rgb;
        through *= pass;
        z = to;
        outSum[uint3(id.xy, k)] = float4(sum, through);   // at the cell's far side
    }
}
float4 PSAir(float4 pos : SV_Position) : SV_Target0 {
    const float d = airWater > 0 ? min(gDepth[(uint2)pos.xy], airDepth[(uint2)pos.xy]) : gDepth[(uint2)pos.xy];
    const float z = d >= 1 ? kAirFar : min(depthToZ.y / (d - depthToZ.x), kAirFar);
    const float2 uv = (pos.xy - viewport.xy) / viewport.zw;
    if (any(uv < 0) || any(uv > 1)) return float4(0, 0, 0, 1);
    const float w = AirW(z) * kAir.z;                      // cells passed
    float4 a = AirAt(airSum, float3(uv, (w - 0.5) / kAir.z));
    if (w < 1) a = lerp(float4(0, 0, 0, 1), a, saturate(w));
    const float gone = 1 - a.a;
    if (gone < 1e-4) return float4(0, 0, 0, 1);
    // as a white surface in this light would look, in the brown and gold of the game's land (as AirWarm)
    const float3 plain = 0.92 * pow(max(a.rgb / gone, 0), 1 / 2.2), c = lerp(plain, dot(plain, float3(0.30, 0.59, 0.11)) * float3(1.26, 0.97, 0.62), airGold);
    const float grain = frac(52.9829189 * frac(dot(pos.xy, float2(0.06711056, 0.00583715)))) - 0.5;   // against banding
    return float4(max(c * gone + grain / 255, 0), a.a);
}
