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
    float clearness; float3 pad;     // [Water] Clarity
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
Texture2D<float4> noiseMap : register(t6);
SamplerState wrapS : register(s0);
SamplerState clampS : register(s1);
#include "lights.hlsli"
#ifdef RAYS
#include "rt_draw.hlsli"
#endif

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
// noiseMap (water.cpp MakeNoise) repeats: rg the slope and b the height of a random field, 64 bumps across; a the distance to the
// nearest of 32 x 32 scattered points
float Noise(float2 p) { return noiseMap.SampleLevel(wrapS, p / 64, 0).b * 0.5 + 0.5; }
float Cells(float2 p) { return noiseMap.SampleLevel(wrapS, p / 32, 0).a; }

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
// Random, not sines: sines this short add up to a visible lattice. Each size is two fields that pass through each other.
float2 Ripples(float2 p, float pixel, out float lost) {
    float2 grad = 0;
    float len = 190, turn = 0.3;
    lost = 0;
    for (int i = 0; i < 7; ++i) {
        const float seen = saturate(len / (pixel * 1.5) - 1), part = i < 2 ? 0.7 : 1, lod = log2(max(pixel * 8 / len, 1));
        if (seen > 0) {
            const float gust = 0.55 + 0.9 * Noise(p / (len * 6) + i * 7.7 + time * 0.03);
            float2 sum = 0;
            for (int k = 0; k < 2; ++k) {
                const float a = turn + k * 2.2;
                float sn, cs;
                sincos(a, sn, cs);
                const float2 q = float2(p.x * cs + p.y * sn, p.y * cs - p.x * sn);
                // longer across the way it runs than along it, like waves
                const float2 g = noiseMap.SampleLevel(wrapS, (q / float2(len, len * 1.7) - float2(time * sqrt(156 * len) * 0.45 / len, 0) + 31.7 * i + 11.3 * k) / 64, lod).rg * 4 / float2(1, 1.7);
                sum += float2(g.x * cs - g.y * sn, g.x * sn + g.y * cs);
            }
            grad += sum * slope * 0.62 * part * seen * gust;
        }
        lost += (1 - seen) * slope * slope * 0.5 * part;
        len *= 0.56;
        turn += 2.39996;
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
float SceneZ(float2 uv) { return ZOf(depth.Load(int3(screen.xy + min(floor(saturate(uv) * screen.zw), screen.zw - 1), 0))); }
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
        if (d >= pr.w) continue;
        const float3 c = asfloat(lightGrid.Load3(at + 16)) * (1 - d / pr.w) * min(Glint(n, v, to / max(d, 1e-3), rough), 6);
#ifdef RAYS
        if (max(c.r, max(c.g, c.b)) < 0.03 || !rt::LampSeen(rt::At(wp, float3(0, 1, 0), 100), pr.xyz, 0)) continue;
#endif
        sum += c;
    }
    return sum;
}

float4 Surface(VOut i) {
    const float2 suv = (i.pos.xy - screen.xy) / screen.zw;
    const float z = i.pos.w, dist = distance(i.wp, cam);
    const float3 v = (cam - i.wp) / max(dist, 1e-3);
    const float3 plain = SceneAt(suv);

    // ---- the surface
    const float2 dx = ddx(i.at), dy = ddy(i.at);
    const float pixel = max(sqrt(length(dx) * length(dy)), 0.05);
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

#ifdef RAYS
    const rt::Surface here = rt::At(i.wp, float3(0, 1, 0), z);
    const float sunSeen = rt::Seen(here, sunDir, sunCol), moonSeen = rt::Seen(here, moonDir, moonCol);
    const float3 light = rt::Shown(rt::ProbeLight(i.wp, float3(0, 1, 0)) + sunCol * saturate(sunDir.y) * sunSeen + moonCol * saturate(moonDir.y) * moonSeen);
#else
    const float sunSeen = 1, moonSeen = 1;
    const float3 light = i.light;
#endif
    static const float3 rt_sun = float3(1.0, 0.86, 0.66);
    float3 tint = tex.SampleLevel(wrapS, i.uv, 16).rgb;   // the old texture's mean colour: each water keeps its own
    const float3 hue = tint / max(max(tint.r, max(tint.g, tint.b)), 0.02);
    const float day = smoothstep(-0.10, 0.20, sunDir.y);
#ifdef RAYS
    const float3 lamps = rt::LampsOn(here, false);
    const float outside = rt::seep > 0 ? i.open : 1;      // the level's own mark for caves; without it the rays to sun and moon tell, and the mirrored one
#else
    const float outside = i.open;
    const float3 lamps = PointLights(i.wp, float3(0, 1, 0));
#endif

    if (cam.y < i.wp.y - 0.5 && v.y < 0) {   // ---- seen from below: the world above in a round window, around it a mirror
        const float3 m = -n;
        const float ci = saturate(dot(v, m)), s2 = 1.77 * (1 - ci * ci);          // 1.33 squared
        const float ct = sqrt(saturate(1 - s2));
        const float mirrored = s2 >= 1 ? 1 : 0.02 + 0.98 * pow(1 - ct, 5);
        float2 at = suv + grad * float2(1, -1) * 0.16;
        if (SceneZ(at) < z) at = suv;                                             // something in the water, before the surface
        float3 above = SceneAt(at);
        if (skyOn <= 0) above = max(above, light * float3(0.55, 0.68, 0.72));
        const float3 out_ = -v * 1.33 + m * (1.33 * ci - ct);                     // where the light came from
        if (skyOn > 0) above += sunSeen * rt_sun * pow(saturate(dot(normalize(out_), sunDir)), 220) * 1.6 * day * (1 - 0.95 * rain);
        const float3 deepLight = hue * light * 0.30;
        float3 back = deepLight;
        const float3 r = reflect(-v, m);
#ifdef RAYS
        if (mirrored > 0.04 && mirrors > 0) {   // never from the screen: where that ends there would be a step
            const float4 far = rt::Along(i.wp - float3(0, 2, 0), r);
            if (far.a >= 0) back = lerp(deepLight, far.rgb, exp(-far.a / (900 * clearness)));
        }
#endif
        return float4(Fogged(lerp(above * lerp(1, hue, 0.25), back, mirrored), z), 1);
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
        const float net = Cells(q / 46 + time * float2(0.21, 0.13)) * Cells(q / 71 + 3.7 - time * float2(0.09, 0.17));
        below *= 1 + 1.7 * pow(saturate(net * 1.25), 3) * day * sunSeen * (1 - rain) * outside * saturate(deep / 25) * exp(-deep / 110) * (1 - dist / 5000);
    }
    const float3 swallow = exp(-density * (1.5 - hue) * (thick + deep * 0.6));
    // the light that comes back out of the water: more through the flanks turned to the sun and the thin crests, less in the
    // troughs, and the old texture's drifting pattern, so that it is never one flat colour
    const float2 toSun = sunDir.xz / max(length(sunDir.xz), 1e-3) * day + kWind * (1 - day);
    const float drift = tex.Sample(wrapS, i.uv + grad * 0.02 + kWind * time * 0.004).g / max(tint.g, 0.02);
    const float shade = clamp(1 - dot(grad, toSun) * 2.2 + crest * 0.45, 0.45, 2.2) * lerp(1, clamp(drift, 0.5, 2.2), 0.45);
    const float3 body = (tint * 0.50 + hue * hue * 0.075) * light * shade + tint * lamps * 0.4;
    float3 c = below * swallow + body * (1 - swallow);

    // ---- what it mirrors
    float3 nf = normalize(float3(n.x, n.y + 2.2 * saturate(dist / 12000), n.z));   // far away the waves hide each other
    float3 r = reflect(-v, nf);
    r.y = max(r.y, 0.015);
    r = normalize(r);
    const float nv = saturate(dot(nf, v));
    const float fresnel = 0.02 + 0.98 * pow(1 - nv, 5) / (1 + 9 * rough);
    float open0 = outside;
#ifdef RAYS
    if (rt::seep <= 0 && mirrors == 0) open0 = rt::Blocked(i.wp + float3(0, 1, 0), r, 1e6, 7) ? 0 : 1;
#endif
    float3 mirror = SkyAt(r, open0, light);
    float seen = 0;
    {   // straight down too: a step shows on dark ground
        const float4 hit = Mirror(i.wp + float3(0, 1, 0), r);
#ifdef RAYS
        if (mirrors > 0 && hit.a < 0.98) {   // not on the screen: a ray finds it, or the open sky
            const float4 far = rt::Along(i.wp + float3(0, 1, 0), r);
            mirror = far.a < 0 ? SkyAt(r, 1, light) : Fogged(far.rgb, z + far.a);
        }
#endif
        mirror = lerp(mirror, hit.rgb, hit.a);
        seen = hit.a;
    }
    c = lerp(c, mirror, fresnel * 0.92);
    if (skyOn > 0) {
        const float open = (1 - seen) * outside * (1 - 0.95 * rain);
        const float3 sunCol = float3(1.0, 0.86, 0.66) * smoothstep(-0.02, 0.10, sunDir.y) * lerp(float3(1.0, 0.55, 0.28), 1, smoothstep(0, 0.35, sunDir.y));
        c += sunSeen * open * sunCol * min(Glint(n, v, sunDir, max(rough, 0.07)) * 0.16, 1.1);
        c += moonSeen * open * float3(0.55, 0.62, 0.75) * smoothstep(0, 0.2, moonDir.y) * (1 - day) * min(Glint(n, v, moonDir, max(rough, 0.07)) * 0.045, 0.7);
    }
    c += LampGlints(i.wp, n, v, max(rough, 0.16)) * 0.35;

    // ---- foam where it meets something, and on the highest crests
    const float still = max(i.wp.y - (cam - v * (dist * zBehind / max(z, 1))).y, 0);
    float foam = 0;
    if (pixel < 40) {
        const float2 torn = noiseMap.SampleLevel(wrapS, i.at / (64 * 47) + time * 0.0006, 0).rg * 60 + noiseMap.SampleLevel(wrapS, i.at / (64 * 13), 0).rg * 16;
        const float2 q = i.at + grad * 14 + torn;   // no two bubbles alike
        const float lace = 1 - smoothstep(0.02, 0.42, abs(Cells(q / 23 + 0.05 * time) - 0.62)) * 0.55 - 0.45 * Noise(q / 7);
        const float reach = 9 + 15 * Noise(i.at / 170 + time * 0.05) + 7 * sin(time * 0.9 + Noise(i.at / 320) * 9);
        const float edge = 1 - saturate(still / max(reach, 8));
        foam = saturate(smoothstep(0.50, 1.10, edge * 0.72 + lace * 0.50)) * saturate(edge * 3) * foamy;
        if (amp > 3) foam += smoothstep(0.62, 0.95, crest * 1.5 + 0.35 * Noise(i.at / 60)) * saturate(lace) * 0.40;
        if (amp > 3) {   // rafts of old foam, drawn out along the wind
            const float2 w = float2(dot(i.at, kWind), dot(i.at, float2(-kWind.y, kWind.x))) + float2(time * 18, 0);
            const float raft = smoothstep(0.64, 0.92, Noise(w / float2(900, 260)) * 0.6 + Noise(w / float2(210, 70)) * 0.25 + Noise(i.at / 24) * 0.15);
            foam += raft * smoothstep(0.30, 0.95, lace) * 0.28;
        }
        if (run > 60) foam += saturate(run / 220) * smoothstep(0.55, 0.95, Noise((i.at - i.flow * time) / 26) * 0.6 + lace * 0.45) * 0.5;
        foam *= saturate(2 - pixel / 20);
    }
    c = lerp(c, (light * 0.92 + 0.02) * float3(0.95, 0.98, 1) + lamps * 0.5, saturate(foam) * 0.62);

    c = Fogged(c, z);
    // the rim: no hard line where the ground rises out of it
    return float4(lerp(plain, c, saturate(still / 5 + saturate(dist / 6000))), 1);
}

// ---- under water: the whole picture once more, everything seen through the water. Light fades with the way through it, red
// first; the sun comes down in shafts and draws its net on the ground; specks drift.
cbuffer UnderView : register(b1) { float3 vx; float level; float3 vy; float uPad0; float3 vz; float uPad1; float3 openLight; float uPad2; float3 waterHue; float uPad3; };
float4 VSUnder(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float Net(float2 q) { return pow(saturate(Cells(q / 46 + time * float2(0.21, 0.13)) * Cells(q / 71 + 3.7 - time * float2(0.09, 0.17)) * 1.25), 3); }
float Specks(float3 d, float reach) {
    static const float kCell = 34;
    const float3 o = cam / kCell + float3(0.10, -0.03, 0.07) * time;
    float3 cell = floor(o);
    const float3 way = 1 / max(abs(d), 1e-4), back = step(d, -1e-9), turn = 1 - 2 * back;
    float3 next = lerp(cell + 1 - o, o - cell, back) * way;
    float sum = 0;
    [loop] for (int i = 0; i < 16; ++i) {
        const int3 c = (int3)cell;
        const int k = c.y * 7919;
        const float3 at = cell + 0.25 + 0.5 * float3(Hash(c.xz + k), Hash(c.zx + k + 311), Hash(c.xz - k + 97)) - o;
        const float t = dot(at, d), dist = t * kCell;
        if (dist > 12 && dist < reach) {
            const float size = (0.10 + 0.22 * Hash(c.xz + k + 55)) + dist * 0.0009;       // cm, never much below a pixel
            const float off = length(at - d * t) * kCell;
            sum += (1 - smoothstep(size * 0.4, size, off)) * smoothstep(12, 50, dist) * (1 - smoothstep(180, 420, dist)) * Hash(c.zx - k);
        }
        const float3 step3 = next.x <= next.y && next.x <= next.z ? float3(1, 0, 0) : next.y <= next.z ? float3(0, 1, 0) : float3(0, 0, 1);
        cell += step3 * turn;
        next += step3 * way;
    }
    return min(sum, 1);
}
float4 PSUnder(float4 pos : SV_Position) : SV_Target {
    const float2 suv = (pos.xy - screen.xy) / screen.zw;
    const float2 ndc = suv * float2(2, -2) + float2(-1, 1);
    const float3 ray = vz + ndc.x * vx + ndc.y * vy;                                      // for a view depth of 1
    const float stretch = length(ray);
    const float3 d = ray / stretch;
    const float solid = SceneZ(suv), nearest = ZOf(tex.Load(int3(pos.xy, 0)).r);         // t0: the depth with the surface in it
    const float reach = min(nearest * stretch, 60000), here = max(level - cam.y, 0);
    const float day = smoothstep(-0.10, 0.20, sunDir.y);
#ifdef RAYS
    const float3 light = rt::Shown(rt::ProbeLight(cam, float3(0, 1, 0)) + (sunCol * saturate(sunDir.y) + moonCol * saturate(moonDir.y)) * 0.8);
#else
    const float3 light = openLight;
#endif
    const float3 fade = (1.65 - 1.2 * waterHue) * 0.00060 / clearness;
    const float3 below = normalize(float3(sunDir.x * 0.75, max(sunDir.y, 0.45), sunDir.z * 0.75));   // the sun, bent by the surface
    float3 c = scene.Load(int3(pos.xy, 0)).rgb;
    if (solid <= nearest * 1.0001 && solid < 1e6) {
        const float3 p = cam + d * reach;
        const float deep = max(level - p.y, 0);
        const float2 q = p.xz + below.xz / below.y * deep;
        float lit = day * (1 - rain) * saturate(deep / 25) * exp(-deep / 900) * (1 - smoothstep(2500, 5000, reach));
#ifdef RAYS
        if (lit > 0.01) lit *= rt::Seen(rt::At(p - d * 3, float3(0, 1, 0), reach), sunDir, sunCol);
#endif
        c *= 1 + (Net(q) * 2.4 - 0.12) * lit;
        c *= exp(-fade * deep * 0.5);
    }
    const float3 through = exp(-fade * reach);
    const float3 deepLight = waterHue * light * lerp(0.20, 0.80, smoothstep(-0.6, 0.9, d.y)) * exp(-fade * here * 0.6);
    c = c * through + deepLight * (1 - through);

    // shafts of light
    const float power = day * (1 - rain) * (0.25 + 0.75 * pow(saturate(dot(d, below) * 0.5 + 0.5), 3));
    if (power > 0.01) {
        const float len = min(reach, 1600), step1 = len / 16;
        const float start = frac(52.9829189 * frac(dot(floor(pos.xy), float2(0.06711056, 0.00583715))) + frac(time * 37.3));
        float sum = 0, seen = 1;
        [loop] for (int i = 0; i < 16; ++i) {
            const float t = (i + start) * step1;
            const float3 p = cam + d * t;
            const float deep = level - p.y;
            if (deep < 0) break;
#ifdef RAYS
            if ((i & 3) == 0) seen = rt::Seen(rt::At(p, float3(0, 1, 0), t), sunDir, sunCol);
#endif
            const float2 q = p.xz + below.xz / below.y * deep;
            const float beam = Cells(q / 190 + time * float2(0.05, 0.03)) * Cells(q / 290 + 5.1 - time * float2(0.03, 0.04));
            sum += seen * pow(saturate(beam * 1.5), 3) * exp(-t / (700 * clearness)) * exp(-deep / 1400);
        }
        c += sum * step1 * 0.0045 * power * light * lerp(waterHue, 1, 0.45);
    }
    c += Specks(d, reach) * light * lerp(waterHue, 1, 0.5) * 0.30;
    return float4(c, 1);
}

// ---- spray: bursts where the swell meets the shore (water.cpp chooses them)
cbuffer SprayView : register(b1) { float3 right; float pad0; float3 upv; float pad1; float3 sprayLight; float pad2; };
struct POut { float4 color : SV_Target0; float4 reactive : SV_Target1; };
POut PSMain(VOut i) {   // Phase 2: glitter and foam do not move as the surface does
    POut o;
    o.color = Surface(i);
    o.reactive = float4(0.25, 0, 0, 1);
    return o;
}

struct Burst { float3 pos; float age; float2 dir; float power; float seed; };
StructuredBuffer<Burst> bursts : register(t5);
struct SOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float alpha : ALPHA; float z : TEXCOORD1; float2 at : TEXCOORD2; nointerpolation float3 light : COLOR; };
static const uint kDropsPerBurst = 40;
SOut VSSpray(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    const Burst b = bursts[iid / kDropsPerBurst];
    const int k = (int)(iid % kDropsPerBurst), s = (int)(b.seed * 9973);
    const float r0 = Hash(int2(k, s)), r1 = Hash(int2(k + 100, s)), r2 = Hash(int2(k + 200, s)), r3 = Hash(int2(k + 300, s));
    const float t = b.age - r3 * 0.22, life = 0.55 + 0.6 * r2;
    const float2 side = float2(-b.dir.y, b.dir.x);
    // up, a little back over the land, fanned out along the shore
    const float3 vel = float3(side.x, 0, side.y) * (r1 - 0.5) * 190 + float3(b.dir.x, 0, b.dir.y) * (30 - 90 * r2) + float3(0, (150 + 420 * r1 * r0) * (0.4 + 0.9 * b.power), 0);
    const float3 p = b.pos + float3(side.x, 0, side.y) * (r2 - 0.5) * 90 + vel * t - float3(0, 0.5 * 700 * t * t, 0);
    const float size = (r0 < 0.6 ? 2.4 + 2.6 * r2 : 14 + 24 * r2) * (0.6 + 1.3 * saturate(t / life));   // drops, and mist
    const float2 q = float2(vid == 1 || vid == 2 || vid == 4 ? 1 : -1, vid == 2 || vid == 4 || vid == 5 ? 1 : -1);
    SOut o;
    o.pos = t < 0 || t > life ? float4(0, 0, -1, 1) : mul(float4(p + (right * q.x + upv * q.y) * size, 1), viewProj);
    o.light = sprayLight;
#ifdef RAYS
    if (t >= 0 && t <= life) o.light = rt::Shown(rt::LightIn(b.pos + float3(0, 40, 0), o.pos.w)) * 1.1;
#endif
    o.uv = q;
    o.alpha = (r0 < 0.6 ? 0.80 : 0.26) * saturate(t * 12) * saturate((life - t) / (0.5 * life));
    o.z = o.pos.w;
    o.at = r0 < 0.6 ? 0 : float2(r1, r2) * 40 + q * size / 7;   // mist is torn, drops are round
    return o;
}
POut PSSpray(SOut i) {
    const float r = dot(i.uv, i.uv);
    const float torn = i.at.x == 0 ? 1 : saturate(Noise(i.at) * 1.5 + Noise(i.at * 2.7) * 0.9 - 0.75);
    const float a = i.alpha * torn * saturate(1 - r) * saturate((ZOf(depth.Load(int3(i.pos.xy, 0))) - i.z) / 12);
    if (a < 0.004) discard;
    POut o;
    o.color = float4(Fogged(i.light, i.z), a);
    o.reactive = float4(0.9, 0, 0, a);
    return o;
}

// ---- waterfalls (falls.cpp): sheets that run down, glassy at the lip and whiter the deeper they fall, frayed at their sides; the mist at
// their foot, and the froth that drifts away from it over the pool. Laid over the picture.
cbuffer FallView : register(b1) { uint fallKind; float3 fallPad; };
struct FIn { float3 pos : POSITION; float3 nrm : NORMAL; float2 st : TEXCOORD0; float2 rd : TEXCOORD1; float4 col : COLOR; };
struct FOut {
    float4 pos : SV_Position;
    float3 wp : TEXCOORD0;
    float3 nrm : NORMAL;
    float2 st : TEXCOORD1;       // metres across and down
    float2 rd : TEXCOORD2;       // cm to the open side, cm fallen
    float3 light : COLOR;
    float sun : TEXCOORD3;
};
FOut VSFall(FIn i) {
    FOut o;
    float3 p = i.pos;
    if (fallKind == 0) {         // it bulges and thins as it goes, but not where it hangs on to something
        const float run = i.st.y - time * 4.6;
        const float b = sin(run * 2.3 + sin(i.st.x * 1.7) * 2) * 0.5 + sin(run * 3.9 + i.st.x * 2.9) * 0.3 + sin(i.st.x * 5.1 + run * 1.1) * 0.2;
        p += i.nrm * b * 7 * smoothstep(80, 500, i.rd.y) * smoothstep(0, 80, i.rd.x);
    }
    o.wp = p;
    o.pos = mul(float4(p, 1), viewProj);
    o.nrm = i.nrm;
    o.st = i.st;
    o.rd = i.rd;
    o.sun = 1;
    o.light = StaticLight(i.col.rgb);
#ifdef RAYS
    o.sun = 0;
    const float w = o.pos.w;
    if (w > -100 && all(abs(o.pos.xy) < w * 1.2 + 200)) {   // light goes through it and around in it, so also from behind
        const float3 n = fallKind == 2 ? float3(0, 1, 0) : i.nrm;
        const rt::Surface s = rt::At(p + n * 12, n, max(w, 1));
        const float sun = rt::Seen(s, sunDir, sunCol), moon = rt::Seen(s, moonDir, moonCol);
        const float3 c = 0.65 * rt::ProbeLight(s.pos, n) + 0.35 * rt::ProbeLight(s.pos, float3(0, 1, 0)) + rt::LampsOn(s, true, 3) +
                         sunCol * sun * (0.30 + 0.60 * saturate(dot(n, sunDir))) + moonCol * moon * (0.30 + 0.60 * saturate(dot(n, moonDir)));
        o.light = rt::Shown(c);
        o.sun = sun;
    }
#endif
    return o;
}
// Soft mist at the foot: puffs are thrown up, hang and thin out, for ever; each comes out of nothing and goes into nothing
struct Base { float3 pos; float2 dir; float seed; float force; uint color; };
StructuredBuffer<Base> bases : register(t5);
static const uint kPuffsPerBase = 18, kBillows = 11;      // water.cpp draws as many; the others are the wide, thin haze above
struct MOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float2 at : TEXCOORD1;       // in the noise
    float height : TEXCOORD2;    // cm over the foot
    nointerpolation float alpha : ALPHA;
    nointerpolation float size : TEXCOORD3;
    float3 light : COLOR;
};
MOut VSMist(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    const Base b = bases[iid / kPuffsPerBase];
    const int k = (int)(iid % kPuffsPerBase), s = (int)(b.seed * 9973);
    const bool billow = k < (int)kBillows;
    const float rounds = round(3600 / ((billow ? 1.25 : 3.2) * (0.8 + 0.5 * Hash(int2(k + 17, s))))), life = 3600 / rounds;   // whole ones: the clock starts anew every hour
    const float turn = time / life + Hash(int2(k, s + 5)), u = frac(turn), t = u * life;
    const int own = ((int)floor(turn) % (int)rounds) * 31 + k;
    const float r0 = Hash(int2(own, s)), r1 = Hash(int2(own + 101, s)), r2 = Hash(int2(own + 203, s)), r3 = Hash(int2(own + 307, s));
    const float grown = 0.45 + 0.55 * b.force;
    const float2 side = float2(-b.dir.y, b.dir.x);
    float3 p = b.pos + float3(side.x, 0, side.y) * (r0 - 0.5) * 100 + float3(b.dir.x, 0, b.dir.y) * (4 + 26 * r3);
    float size;
    if (billow) {
        p += (float3(b.dir.x, 0, b.dir.y) * (15 + 60 * r1) + float3(side.x, 0, side.y) * (r2 - 0.5) * 80) * t * grown;
        p.y += (10 + (90 + 190 * r1 * r2) * t - 85 * t * t) * grown;
        size = (30 + 18 * r3 + 46 * sqrt(u)) * grown;
    } else {
        p += (float3(b.dir.x, 0, b.dir.y) * (20 + 30 * r1) + float3(side.x, 0, side.y) * (r2 - 0.5) * 50) * t * grown;
        p.y += (25 + (28 + 26 * r1) * t) * grown;
        size = (75 + 105 * u + 25 * r3) * grown;
    }
    const float2 q = float2(vid == 1 || vid == 2 || vid == 4 ? 1 : -1, vid == 2 || vid == 4 || vid == 5 ? 1 : -1);
    const float3 wp = p + (right * q.x + upv * q.y) * size;
    MOut o;
    o.pos = mul(float4(wp, 1), viewProj);
    o.uv = q;
    o.at = float2(r0, r3) * 64 + (q * size + float2(0, -14 * t)) / 13;
    o.height = wp.y - b.pos.y;
    o.size = size;
    o.alpha = (billow ? 0.74 : 0.20) * (0.5 + 0.5 * b.force) * smoothstep(0, 0.22, u) * smoothstep(1, 0.35, u);
#ifndef RAYS
    o.light = StaticLight(float3((b.color >> 16) & 255, (b.color >> 8) & 255, b.color & 255) / 255.0);
#else
    // Every corner of every puff asks at a place of its own: a shadow passes through the mist, it does not switch it
    o.light = sprayLight;
    const float4 c = mul(float4(p, 1), viewProj);
    const float3 ask = b.pos + float3(b.dir.x, 0, b.dir.y) * (25 + 30 * r3) + float3(side.x, 0, side.y) * ((r0 - 0.5) * 100 + 45 * q.x * dot(right.xz, side)) + float3(0, 65 + 35 * q.y + 30 * r1, 0);
    if (c.w > -200 && all(abs(c.xy) < c.w * 1.3 + 300)) o.light = rt::Shown(rt::LightIn(ask, max(c.w, 1)));
#endif
    return o;
}
POut PSMist(MOut i) {
    const float r = length(i.uv), z = i.pos.w;
    // no line where it stands on the water or before the rock, none when the camera goes through it
    const float fade = smoothstep(-6, 26, i.height) * saturate((ZOf(depth.Load(int3(i.pos.xy, 0))) - z) / (i.size * 0.6)) * saturate((z - 25) / 90) * saturate((1 - r) * 2.5);
    if (fade * i.alpha < 0.002) discard;
    const float thick = Noise(i.at) * 0.6 + Noise(i.at * 2.3 + 11) * 0.3 + Noise(i.at * 5.1) * 0.1;
    const float round1 = smoothstep(1, 0, r + (thick - 0.5) * 0.5 * smoothstep(0, 0.5, r));
    const float a = i.alpha * round1 * lerp(0.60, 1.30, thick) * fade;
    if (a < 0.003) discard;
    POut o;
    o.color = float4(Fogged(saturate(i.light * float3(1.02, 1.10, 1.14) * (0.90 + 0.14 * i.uv.y + (thick - 0.5) * 0.25)), z), a);
    o.reactive = float4(0.6, 0, 0, a);
    return o;
}
float Lum3(float3 c) { return dot(c, float3(0.3, 0.59, 0.11)); }
// The random field, never finer than the pixels; step: metres between two of them, across and down
float Field(float2 p, float2 per, float2 step) {
    const float2 px = step * per * 8;            // seen askew one way is much coarser: something in between, or it is all one grey
    const float lod = log2(max(max(sqrt(px.x * px.y), max(px.x, px.y) * 0.3), 1));
    return noiseMap.SampleLevel(wrapS, p * per / 64, lod).b * 0.5 + 0.5;
}
POut PSFall(FOut i) {
    const float z = i.pos.w, dist = distance(i.wp, cam);
    const float3 v = (cam - i.wp) / max(dist, 1e-3);
    const float room = (SceneZ((i.pos.xy - screen.xy) / screen.zw) - z) * dist / max(z, 1);   // to what stands behind it
    const float2 step = float2(length(float2(ddx(i.st.x), ddy(i.st.x))), length(float2(ddx(i.st.y), ddy(i.st.y))));
    float foam, alpha, relief = 0, glassy = 0;
    if (fallKind == 2) {         // ---- froth on the pool, carried outwards by two copies of the pattern
        const float2 at = i.wp.xz;
        const float T = 1.9, a = frac(time / T), b = frac(time / T + 0.5), speed = 95;
        const float2 qa = at - i.nrm.xz * speed * a * T, qb = at + 517 - i.nrm.xz * speed * b * T;
        const float2 torn = noiseMap.SampleLevel(wrapS, at / (64 * 31) + time * 0.004, 0).rg * 40;
        const float la = Cells((qa + torn) / 21) * 0.6 + Noise((qa + torn) / 9) * 0.4, lb = Cells((qb + torn) / 21) * 0.6 + Noise((qb + torn) / 9) * 0.4;
        const float lace = lerp(la, lb, abs(2 * a - 1)), near1 = saturate(1 - i.rd.x / 330);
        const float big = Noise(at / 60 + time * 0.25) * 0.6 + Noise(at / 23 - time * 0.4) * 0.4;
        foam = saturate((lace * 0.75 + big * 0.55 + near1 * 1.15 - 1.16) * 2.6);
        alpha = foam * 0.88 * saturate(near1 * 3) * saturate(room / 6);
        relief = lace - 0.5;
    } else {
        const float fallen = i.rd.y, white = smoothstep(10, 620, fallen), t = time;
        float2 st = i.st;
        st.x += (Field(st - float2(0, t * 3.1), float2(1.1, 0.35), step) - 0.5) * 0.35 * white;   // the strands sway
        const float ropes = Field(st - float2(0, t * 4.4), float2(2.6, 0.30), step), strands = Field(st - float2(3.7, t * 5.5), float2(7.5, 0.75), step),
                    threads = Field(st - float2(9.1, t * 6.6), float2(23, 2.1), step), pulse = Field(st - float2(5.3, t * 5.0), float2(0.8, 0.55), step),
                    drops = Field(st - float2(1.9, t * 7.2), float2(31, 11), step);
        const float body = ropes * 0.34 + strands * 0.28 + threads * 0.18 + pulse * 0.20;
        foam = smoothstep(lerp(0.50, 0.26, white), lerp(0.80, 0.56, white), body + (drops - 0.5) * 0.34 * white);
        relief = (strands - Field(st - float2(3.72 - 0.05, t * 5.5), float2(7.5, 0.75), step)) * 2.6 + (threads - 0.5) * 0.35 + (ropes - 0.5) * 0.4;
        glassy = 1 - foam;
        alpha = lerp(lerp(0.42, 0.55, white), 0.96, foam);
        // it comes apart at the sides, more so further down
        const float reach = lerp(14, 85, smoothstep(0, 1000, fallen));
        const float hold = i.rd.x / reach + (strands * 0.5 + threads * 0.3 + pulse * 0.4 - 0.62) * 1.5 * saturate(i.rd.x / 12);
        alpha *= smoothstep(0.12, 0.75, hold) * saturate(i.rd.x / 6);
        alpha *= saturate(room / 14);
    }
    if (fallKind != 2) alpha *= smoothstep(0.03, 0.30, abs(dot(normalize(i.nrm), v)));   // no hard line where a sheet turns away
    if (alpha < 0.004) discard;
    const float3 n = normalize(i.nrm), seenSide = dot(n, v) < 0 ? -n : n;
    const float day = smoothstep(-0.02, 0.10, sunDir.y);
    float3 c = i.light * float3(0.90, 0.94, 0.96) * clamp(0.95 + relief * 0.42, 0.50, 1.25);
    if (glassy > 0) {            // the smooth part mirrors the sky and lets the rock through
        const float3 bent = normalize(seenSide + float3(0, 0.25, 0) + cross(seenSide, float3(0, 1, 0)) * relief * 0.7);
        const float3 r = reflect(-v, bent);
        const float f = min(0.04 + 0.96 * pow(1 - saturate(dot(bent, v)), 5), 0.35);   // torn as it is, never a mirror
#ifdef RAYS
        const float open = saturate(Lum3(i.light) * 1.5);
#else
        const float open = smoothstep(0.08, 0.30, max(i.light.r, max(i.light.g, i.light.b)));
#endif
        const float3 clear = i.light * float3(0.30, 0.40, 0.42) + SkyAt(normalize(float3(r.x, max(r.y, 0.05), r.z)), open, i.light) * f * 0.8;
        c = lerp(c, clear, glassy);
        if (skyOn > 0) c += open * i.sun * day * (1 - 0.95 * rain) * float3(1.0, 0.86, 0.66) * min(Glint(bent, v, sunDir, 0.16) * 0.10, 0.5) * glassy;
    }
    POut o;
    o.color = float4(Fogged(saturate(c), z), alpha);
    o.reactive = float4(0.7, 0, 0, alpha);
    return o;
}
