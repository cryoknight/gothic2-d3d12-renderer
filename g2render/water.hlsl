// Phase 1F: seas, lakes, rivers and ponds. Drawn after everything solid, over copies of the picture and its depth.
// Heights and distances in cm. Colours in the game's display space, as everywhere in g2render.
cbuffer Water : register(b0) {
    row_major float4x4 viewProj;
    float4 viewZ;                    // view-space z = dot(float4(pos, 1), viewZ)
    float3 cam;      float time;
    float4 fogColor;                 // a > 0: fog on
    float2 fogRange; float2 depthToZ;   // view z = depthToZ.y / (depth - depthToZ.x)
    float3 sunDir;   float rain;     // 0..1, 0 when it snows
    float3 moonDir;  float skyOn;
    float4 screen;                   // viewport x, y, w, h
};
cbuffer Body : register(b1) {
    float amp;       // of the swell; 0: only ripples
    float slope;     // of the ripples
    float foamy;     // how much foam the shore gets
    float density;   // how fast the water swallows light (per cm)
};
cbuffer Light : register(b2) { uint4 lut[128]; };   // world.hlsl's: static light level -> colour now
Texture2D<float4> tex : register(t0);
Texture2D<float4> skyMap : register(t1);     // the upper half of the sky: x turns once around, y = sqrt(height angle / 90)
Texture2D<float4> scene : register(t2);
Texture2D<float> depth : register(t3);
SamplerState wrapS : register(s0);
SamplerState clampS : register(s1);
#include "lights.hlsli"

static const float kPi = 3.14159265;
static const float2 kWind = float2(0.8, 0.6);

float3 StaticLight(float3 col) {
    const uint k = (uint)round(max(col.r, max(col.g, col.b)) * 255.0), e = lut[k >> 2][k & 3];
    return (e >> 24) != 0 ? float3((e >> 16) & 255, (e >> 8) & 255, e & 255) / 255.0 : col;
}
float Hash(int2 p) {
    uint h = (uint)p.x * 0x8da6b343u ^ (uint)p.y * 0xd8163841u;
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return (float)((h ^ (h >> 15)) & 0xFFFFFFu) / 16777215.0;
}
float Noise(float2 p) {
    const float2 i = floor(p), f = p - i, u = f * f * (3 - 2 * f);
    const int2 c = (int2)i;
    return lerp(lerp(Hash(c), Hash(c + int2(1, 0)), u.x), lerp(Hash(c + int2(0, 1)), Hash(c + int2(1, 1)), u.x), u.y);
}
float Cells(float2 p, float t) {   // distance to the nearest of slowly wandering points, 0..~1
    const int2 c = (int2)floor(p);
    float best = 2;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = c + int2(x, y);
            const float a = Hash(q) * 6.28 + t, b = Hash(q + 5171) * 6.28 + t * 0.8;
            const float2 d = (float2)q + 0.5 + 0.38 * float2(sin(a), cos(b)) - p;
            best = min(best, dot(d, d));
        }
    return sqrt(best);
}

// ---- waves: sharpened sines, long ones move the surface, all of them turn its normal
float2 Turn(float2 d, float a) { return float2(d.x * cos(a) - d.y * sin(a), d.x * sin(a) + d.y * cos(a)); }
void Wave(float2 p, float2 dir, float len, float height, float seed, inout float h, inout float2 grad) {
    const float k = 2 * kPi / len, phase = k * dot(dir, p) - sqrt(981 * k) * time + seed;
    const float s = exp(sin(phase) - 1);        // 0.14 .. 1, mean 0.47
    h += height * (s - 0.47);
    grad += height * s * cos(phase) * k * dir;
}
static const float kSwellLen[5] = {2900, 1900, 1240, 760, 450};
static const float kSwellTurn[5] = {0.0, 0.55, -0.45, 1.05, -0.95};
static const float kSwellPart[5] = {0.34, 0.26, 0.19, 0.13, 0.08};
float Swell(float2 p, out float2 grad) {
    float h = 0;
    grad = 0;
    for (int i = 0; i < 5; ++i) Wave(p, Turn(kWind, kSwellTurn[i]), kSwellLen[i], amp * 1.7 * kSwellPart[i], i * 1.9, h, grad);
    return h;
}
// The small ones only turn the normal. Those finer than a pixel drop out; "lost" is the slope variance they had.
float2 Ripples(float2 p, float pixel, out float lost) {
    float2 grad = 0;
    float len = 310, turn = 0.3, h = 0;
    lost = 0;
    for (int i = 0; i < 10; ++i) {
        const float seen = saturate(len / (pixel * 2.5) - 1);
        const float gust = 0.45 + 1.1 * Noise(p / (len * 5.3) + i * 7.7 + time * 0.03);
        if (seen > 0) {
            float2 g = 0;
            Wave(p + grad * len * 0.35, Turn(kWind, turn), len, slope * len / (2 * kPi) * 2.1, i * 2.7, h, g);
            grad += g * seen * gust;
        }
        lost += (1 - seen) * slope * slope * 0.8;
        len *= 0.66;
        turn += 2.39996;   // golden angle, the wind side weighted by the first ones
    }
    return grad;
}
float2 Rings(float2 p) {   // of raindrops
    float2 g = 0;
    for (int k = 0; k < 2; ++k) {
        const float2 q = p / 21 + k * 17.31;
        const int2 c = (int2)floor(q);
        const float t = time * 1.4 + Hash(c + k * 77) * 9, age = frac(t);
        const int turn = (int)floor(t);
        if (Hash(c + turn * 131 + k) > rain) continue;
        const float2 at = 0.3 + 0.4 * float2(Hash(c + turn * 31), Hash(c + turn * 57 + 9)), d = frac(q) - at;
        const float r = length(d), w = r - age * 0.32;
        g += d / max(r, 1e-3) * sin(w * 60) * exp(-w * w * 900) * (1 - age);
    }
    return g * 0.35;
}

// ---- geometry
struct VIn { float3 pos : POSITION; float2 uv : TEXCOORD; float4 col : COLOR; float2 flow : FLOW; };
struct CP { float3 pos : POSITION; float2 uv : TEXCOORD; float3 light : COLOR; float2 flow : FLOW; float open : OPEN; };
CP VSMain(VIn i) {
    CP o;
    o.pos = i.pos;
    o.uv = i.uv;
    o.light = StaticLight(i.col.rgb);
    o.flow = i.flow;
    o.open = smoothstep(0.08, 0.30, max(i.col.r, max(i.col.g, i.col.b)));   // caves and cellars do not mirror the sky
    return o;
}
struct Factors { float edge[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };
float SwellAt(float dist) { return 1 - smoothstep(9000, 15000, dist); }
float EdgeFactor(float3 a, float3 b) {   // from the edge alone: both triangles that share it agree
    const float dist = distance((a + b) * 0.5, cam);
    if (amp < 3 || dist - distance(a, b) > 15000) return 1;
    return clamp(distance(a, b) / max(45, dist * 0.035), 1, 40);
}
Factors PatchMain(InputPatch<CP, 3> p) {
    Factors f;
    float3 z;
    for (int i = 0; i < 3; ++i) z[i] = dot(float4(p[i].pos, 1), viewZ);
    f.edge[0] = EdgeFactor(p[1].pos, p[2].pos);
    f.edge[1] = EdgeFactor(p[2].pos, p[0].pos);
    f.edge[2] = EdgeFactor(p[0].pos, p[1].pos);
    f.inside = (f.edge[0] + f.edge[1] + f.edge[2]) / 3;
    if (max(z.x, max(z.y, z.z)) < -100) f.edge[0] = f.edge[1] = f.edge[2] = f.inside = 0;   // behind the camera
    return f;
}
[domain("tri")] [partitioning("fractional_odd")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("PatchMain")]
CP HSMain(InputPatch<CP, 3> p, uint i : SV_OutputControlPointID) { return p[i]; }

struct VOut {
    float4 pos : SV_Position;
    float3 wp : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float2 at : TEXCOORD2;      // where on the still surface
    float3 light : COLOR;
    float2 flow : FLOW;
    float open : OPEN;
};
[domain("tri")]
VOut DSMain(Factors f, float3 b : SV_DomainLocation, const OutputPatch<CP, 3> p) {
    VOut o;
    o.wp = p[0].pos * b.x + p[1].pos * b.y + p[2].pos * b.z;
    o.uv = p[0].uv * b.x + p[1].uv * b.y + p[2].uv * b.z;
    o.light = p[0].light * b.x + p[1].light * b.y + p[2].light * b.z;
    o.flow = p[0].flow * b.x + p[1].flow * b.y + p[2].flow * b.z;
    o.open = p[0].open * b.x + p[1].open * b.y + p[2].open * b.z;
    o.at = o.wp.xz;
    if (amp > 0) {
        float2 g;
        o.wp.y += Swell(o.at, g) * SwellAt(distance(o.wp, cam));
    }
    o.pos = mul(float4(o.wp, 1), viewProj);
    return o;
}

// ---- light
float ZOf(float d) { return d < 1 ? depthToZ.y / (d - depthToZ.x) : 1e7; }
float SceneZ(float2 uv) { return ZOf(depth.Load(int3(screen.xy + saturate(uv) * (screen.zw - 1), 0))); }
float3 SceneAt(float2 uv) {
    float2 size;
    scene.GetDimensions(size.x, size.y);
    return scene.SampleLevel(clampS, (screen.xy + saturate(uv) * screen.zw) / size, 0).rgb;
}
float2 UvOf(float4 clip) { return clip.xy / clip.w * float2(0.5, -0.5) + 0.5; }
float3 Fogged(float3 c, float z) {
    return fogColor.a > 0 ? lerp(fogColor.rgb, c, saturate((fogRange.y - z) / max(fogRange.y - fogRange.x, 1e-4))) : c;
}
float3 SkyAt(float3 d, float open, float3 light) {
    const float3 dim = lerp(light * 0.10, fogColor.rgb * (fogColor.a > 0 ? 1 : 0.3), open);
    if (skyOn == 0) return dim;
    const float up = asin(saturate(d.y)) / (kPi / 2);
    return lerp(dim, skyMap.SampleLevel(wrapS, float2(atan2(d.z, d.x) / (2 * kPi) + 0.5, clamp(sqrt(up), 0.004, 0.996)), 0).rgb, open);
}
// What the picture shows along the mirrored ray; a = how sure
float4 Mirror(float3 from, float3 d) {
    float t = 25, last = 0;
    [loop] for (int i = 0; i < 30; ++i) {
        const float4 c = mul(float4(from + d * t, 1), viewProj);
        const float2 uv = UvOf(c);
        if (c.w <= 1 || any(uv < 0) || any(uv > 1)) return 0;
        const float behind = c.w - SceneZ(uv);
        if (behind > 0) {
            if (behind > (t - last) * 1.6 + 60) { last = t; t *= 1.27; continue; }   // passed behind something nearer
            float lo = last, hi = t;
            for (int k = 0; k < 5; ++k) {
                const float mid = 0.5 * (lo + hi);
                const float4 m = mul(float4(from + d * mid, 1), viewProj);
                if (m.w > SceneZ(UvOf(m))) hi = mid; else lo = mid;
            }
            const float2 hit = UvOf(mul(float4(from + d * hi, 1), viewProj));
            const float2 e = saturate(min(hit, 1 - hit) * float2(10, 8));
            return float4(SceneAt(hit), e.x * e.y * (1 - smoothstep(20, 30, (float)i)));
        }
        last = t;
        t *= 1.27;
    }
    return 0;
}
float Glint(float3 n, float3 v, float3 l, float rough) {   // GGX lobe
    const float3 h = normalize(v + l);
    const float nh = saturate(dot(n, h)), a2 = rough * rough, q = nh * nh * (a2 - 1) + 1;
    return a2 / (kPi * q * q) * saturate(dot(n, l) * 4) * 0.25;
}
float3 LampGlints(float3 wp, float3 n, float3 v, float rough) {
    const uint4 head = lightGrid.Load4(0);
    if (head.w == 0) return 0;
    const int2 cell = (int2)floor((wp.xz - asfloat(head.xy)) / asfloat(head.z));
    if (any(cell < 0) || any(cell >= (int)kLightCells)) return 0;
    const uint c = lightGrid.Load((4 + cell.y * kLightCells + cell.x) * 4);
    float3 sum = 0;
    for (uint i = 0; i < min(c & 255, 24u); ++i) {
        const uint at = (kLightAt + lightGrid.Load((kLightListAt + (c >> 8) + i) * 4) * 8) * 4;
        const float4 pr = asfloat(lightGrid.Load4(at));
        const float3 to = pr.xyz - wp;
        const float d = length(to);
        if (d < pr.w) sum += asfloat(lightGrid.Load3(at + 16)) * (1 - d / pr.w) * min(Glint(n, v, to / max(d, 1e-3), rough), 6);
    }
    return sum;
}

float4 PSMain(VOut i) : SV_Target {
    const float2 suv = (i.pos.xy - screen.xy) / screen.zw;
    const float z = i.pos.w, dist = distance(i.wp, cam);
    const float3 v = (cam - i.wp) / max(dist, 1e-3);
    const float3 plain = SceneAt(suv);

    // ---- the surface
    const float2 dx = ddx(i.at), dy = ddy(i.at);
    const float pixel = max(max(length(dx), length(dy)), 0.05);
    float2 grad = 0, swell;
    float lost, crest = 0;
    if (amp > 0) {
        const float part = SwellAt(dist);
        crest = Swell(i.at, swell) * part / amp;
        grad += swell * lerp(0.35, 1, part) * saturate(900 / pixel);
    }
    const float run = length(i.flow);
    if (run > 1) {   // running water: two copies of the ripples, each carried along for a while
        const float T = 2.6, a = frac(time / T), b = frac(time / T + 0.5);
        float l2;
        const float2 ga = Ripples(i.at - i.flow * a * T, pixel, lost), gb = Ripples(i.at + 731 - i.flow * b * T, pixel, l2);
        grad += lerp(ga, gb, abs(2 * a - 1)) * 1.6;
    } else {
        grad += Ripples(i.at, pixel, lost);
    }
    if (rain > 0.02 && dist < 2500) grad += Rings(i.at) * (1 - dist / 2500) * saturate(12 / pixel - 1);
    float3 n = normalize(float3(-grad.x, 1, -grad.y));
    const float rough = sqrt(0.0009 + lost * 1.4 + 0.004 * rain);

    const float3 light = i.light;
    float3 tint = tex.SampleLevel(wrapS, i.uv, 16).rgb;   // the old texture's mean colour: each water keeps its own
    const float3 hue = tint / max(max(tint.r, max(tint.g, tint.b)), 0.02);
    const float day = smoothstep(-0.10, 0.20, sunDir.y);
    const float3 lamps = PointLights(i.wp, float3(0, 1, 0));

    if (cam.y < i.wp.y - 0.5 && v.y < 0) {   // ---- seen from below: a bright window above, a dark mirror around it
        const float3 m = -n;
        const float up = saturate(dot(v, m));
        const float window = smoothstep(0.60, 0.74, up);
        const float2 off = grad * 0.10 * float2(1, 1);
        const float3 above = max(SceneAt(suv + off), light * float3(0.55, 0.68, 0.72)) * lerp(0.55, 1.1, window);
        const float3 c = lerp(hue * light * 0.16 + fogColor.rgb * 0.35, above, window);
        return float4(Fogged(c, z), 1);
    }

    // ---- what lies under it
    float zBehind = SceneZ(suv);
    const float thick0 = max(zBehind - z, 0) * dist / max(z, 1);
    const float2 shift = grad * float2(1, -1) * min(thick0, 220) / max(z, 60) * 0.20;
    float2 ruv = suv + shift;
    float zr = SceneZ(ruv);
    if (zr < z) { ruv = suv; zr = zBehind; }              // would show something in front of the water
    const float thick = max(zr - z, 0) * dist / max(z, 1);
    const float3 bottom = cam - v * (dist * zr / max(z, 1));
    const float deep = max(i.wp.y - bottom.y, 0);         // straight down
    float3 below = SceneAt(ruv);
    if (deep < 260 && dist < 5000 && day > 0) {           // sunlight dancing on the ground
        const float2 q = bottom.xz + sunDir.xz / max(sunDir.y, 0.25) * deep;
        const float net = Cells(q / 46, time * 0.9) * Cells(q / 71 + 3.7, -time * 0.7);
        below *= 1 + 1.7 * pow(saturate(net * 1.25), 3) * day * (1 - rain) * i.open * saturate(deep / 25) * exp(-deep / 110) * (1 - dist / 5000);
    }
    const float3 swallow = exp(-density * (1.5 - hue) * (thick + deep * 0.6));
    const float3 body = (tint * 0.42 + hue * 0.055) * light + tint * lamps * 0.4;
    float3 c = below * swallow + body * (1 - swallow);

    // ---- what it mirrors
    float3 nf = normalize(float3(n.x, n.y + 2.2 * saturate(dist / 12000), n.z));   // far away the waves hide each other
    float3 r = reflect(-v, nf);
    r.y = max(r.y, 0.015);
    r = normalize(r);
    const float nv = saturate(dot(nf, v));
    const float fresnel = 0.02 + 0.98 * pow(1 - nv, 5) / (1 + 9 * rough);
    float3 mirror = SkyAt(r, i.open, light);
    float seen = 0;
    if (fresnel > 0.025) {
        const float4 hit = Mirror(i.wp + float3(0, 1, 0), r);
        mirror = lerp(mirror, hit.rgb, hit.a);
        seen = hit.a;
    }
    c = lerp(c, mirror, fresnel * 0.92);
    if (skyOn > 0) {
        const float open = (1 - seen) * i.open * (1 - 0.95 * rain);
        const float3 sunCol = float3(1.0, 0.86, 0.66) * smoothstep(-0.02, 0.10, sunDir.y) * lerp(float3(1.0, 0.55, 0.28), 1, smoothstep(0, 0.35, sunDir.y));
        c += open * sunCol * min(Glint(n, v, sunDir, max(rough, 0.05)) * 0.30, 3);
        c += open * float3(0.55, 0.62, 0.75) * smoothstep(0, 0.2, moonDir.y) * (1 - day) * min(Glint(n, v, moonDir, max(rough, 0.07)) * 0.045, 0.7);
    }
    c += LampGlints(i.wp, n, v, max(rough, 0.16)) * 0.35;

    // ---- foam where it meets something, and on the highest crests
    const float still = max(i.wp.y - (cam - v * (dist * zBehind / max(z, 1))).y, 0);
    float foam = 0;
    if (pixel < 40) {
        const float2 q = i.at + grad * 14;
        const float lace = 1 - smoothstep(0.02, 0.42, abs(Cells(q / 23, time * 0.5) - 0.62)) * 0.55 - 0.45 * Noise(q / 7);
        const float reach = 22 + 40 * Noise(i.at / 170 + time * 0.05) + 16 * sin(time * 0.9 + Noise(i.at / 320) * 9);
        const float edge = 1 - saturate(still / max(reach, 8));
        foam = saturate(smoothstep(0.42, 0.95, edge * 0.8 + lace * 0.45)) * saturate(edge * 4) * foamy;
        if (amp > 3) foam += smoothstep(0.62, 0.95, crest * 1.5 + 0.35 * Noise(i.at / 60)) * saturate(lace) * 0.40;
        if (run > 60) foam += saturate(run / 220) * smoothstep(0.55, 0.95, Noise((i.at - i.flow * time) / 26) * 0.6 + lace * 0.45) * 0.5;
        foam *= saturate(2 - pixel / 20);
    }
    c = lerp(c, (light * 0.92 + 0.02) * float3(0.95, 0.98, 1) + lamps * 0.5, saturate(foam) * 0.8);

    c = Fogged(c, z);
    // the rim: no hard line where the ground rises out of it
    return float4(lerp(plain, c, saturate(still / 5 + saturate(dist / 6000))), 1);
}

// ---- spray: bursts where the swell meets the shore (water.cpp chooses them)
cbuffer SprayView : register(b1) { float3 right; float pad0; float3 upv; float pad1; float3 sprayLight; float pad2; };
struct Burst { float3 pos; float age; float2 dir; float power; float seed; };
StructuredBuffer<Burst> bursts : register(t5);
struct SOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float alpha : ALPHA; float z : TEXCOORD1; };
static const uint kDropsPerBurst = 40;
SOut VSSpray(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    const Burst b = bursts[iid / kDropsPerBurst];
    const int k = (int)(iid % kDropsPerBurst), s = (int)(b.seed * 9973);
    const float r0 = Hash(int2(k, s)), r1 = Hash(int2(k + 100, s)), r2 = Hash(int2(k + 200, s)), r3 = Hash(int2(k + 300, s));
    const float t = b.age - r3 * 0.22, life = 0.55 + 0.6 * r2;
    const float2 side = float2(-b.dir.y, b.dir.x);
    // up, a little back over the land, fanned out along the shore
    const float3 vel = float3(side.x, 0, side.y) * (r1 - 0.5) * 190 + float3(b.dir.x, 0, b.dir.y) * (30 - 90 * r2) + float3(0, (120 + 230 * r0) * (0.45 + 0.75 * b.power), 0);
    const float3 p = b.pos + float3(side.x, 0, side.y) * (r2 - 0.5) * 90 + vel * t - float3(0, 0.5 * 700 * t * t, 0);
    const float size = (r0 < 0.6 ? 2.2 + 2 * r1 : 9 + 13 * r1) * (0.6 + 1.1 * saturate(t / life));   // drops, and mist
    const float2 q = float2(vid == 1 || vid == 2 || vid == 4 ? 1 : -1, vid == 2 || vid == 4 || vid == 5 ? 1 : -1);
    SOut o;
    o.pos = t < 0 || t > life ? float4(0, 0, -1, 1) : mul(float4(p + (right * q.x + upv * q.y) * size, 1), viewProj);
    o.uv = q;
    o.alpha = (r0 < 0.6 ? 0.55 : 0.16) * saturate(t * 12) * saturate((life - t) / (0.5 * life));
    o.z = o.pos.w;
    return o;
}
float4 PSSpray(SOut i) : SV_Target {
    const float r = dot(i.uv, i.uv);
    const float a = i.alpha * saturate(1 - r) * saturate((ZOf(depth.Load(int3(i.pos.xy, 0))) - i.z) / 12);
    if (a < 0.004) discard;
    return float4(Fogged(sprayLight, i.z), a);
}
