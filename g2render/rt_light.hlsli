// Phase 3: constants and helpers of the ray-traced light. All light here is linear: 1 leaves a texture as it is.
#ifndef RT_SPACE
#define RT_SPACE space0
#endif
cbuffer RtLight : register(b0, RT_SPACE) {
    float3 cam; uint frame;
    float3 dirX; float alphaRef;
    float3 dirY; float skyOn;
    float3 dir0; float roomFog;
    float4 viewport;                 // x, y, w, h of the drawn picture
    float2 jitterNdc; float2 depthToZ;
    float3 sunDir; float discSize;   // tangent of the sun's radius
    float3 sunCol; float shineOn;
    float3 moonDir; float historyOn;
    float3 moonCol; float passStep;
    float3 ambient; float picks;     // lamps asked per pixel
    float4 fogColor;                 // a: on
    float2 fogRange; uint2 size;
    float3 skyCol; float mirrors;    // the water traces what the screen does not show
    float3 skyGlow; float gather;    // more around the sun, morning and evening; rays per pixel for bounced light
    int4 probeNow[3];                // rt_probes.hlsli
    int4 probeOld, probeNext;
    float3 probeStep; uint probeLevel;
    float4 probeTurn;
    float4 prevViewZ;                // rt_denoise.hlsl
    float bounces, shineRays, seep, pad6;   // seep 0: no light but what rays find
    row_major float4x4 airBack;      // air.hlsl: place -> where it was in the frame before
    float3 airMap; float airTime;    // x and z of the ground map, 1 / its size
    float airHaze, airMist, airWater, airGold;
};
#include "rt_common.hlsli"
ByteAddressBuffer lightGrid : register(t2, RT_SPACE);   // lights.h
Texture2D<float> gDepth : register(t0, space3);
Texture2D<float4> gNormal : register(t1, space3);
Texture2D<float4> gBump : register(t7, space3);   // gbuffer.hlsli
Texture2D<float4> gAlbedo : register(t2, space3);
Texture2D<float4> openGround : register(t11, space3);   // air.h: height, how far below the land around, 1 where that is nature
Texture2D<float4> gLight : register(t3, space3);
RWTexture2D<float4> outLight : register(u0, space1);

#define KIND_SOLID 0
#define KIND_LEAF 1
#define KIND_GRASS 2
#define KIND_CHARACTER 3
struct Surface { float3 pos, n; float z; uint kind; bool room; float shine, metal; bool any; float bent; };   // bent: gbuffer.hlsli

float3 RayDir(float2 px) {
    const float2 ndc = (px - viewport.xy) / viewport.zw * float2(2, -2) + float2(-1, 1) - jitterNdc;
    return dir0 + ndc.x * dirX + ndc.y * dirY;
}
Surface Load(uint2 px) {
    Surface s = (Surface)0;
    const float d = gDepth[px];
    if (d >= 1) return s;
    s.any = true;
    s.z = depthToZ.y / (d - depthToZ.x);
    s.pos = cam + RayDir(px + 0.5) * s.z;
    const float4 n = gNormal[px];
    s.n = normalize(n.xyz * 2 - 1);
    s.bent = n.a > 0.8 ? 100 : n.a > 0.5 ? 30 : n.a > 0.2 ? 10 : 0;
    if (((uint)(gBump[px].a * 3 + 0.5) & 1) != 0) s.bent = n.a > 0.8 ? 12 : n.a > 0.5 ? 5 : n.a > 0.2 ? 2 : 230;
    const uint f = (uint)(gAlbedo[px].a * 255 + 0.5);
    s.kind = f & 3; s.room = (f & 4) != 0; const uint m = f >> 3; const bool split = shineRays > 0; s.shine = !split ? m / 31.0 : m < 16 ? m / 15.0 : 0; s.metal = split && m > 15 ? (m - 15) / 16.0 : 0;   // POLISHED
    return s;
}
// What seeps through the crowns of trees onto open ground: rays find nearly nothing there. Not in caves and houses, which
// lie below what the map calls ground.
float3 Seeping(float3 p, float3 n) {
    if (airMap.z <= 0 || skyOn <= 0 || seep <= 0) return 0;
    const float2 ground = openGround.SampleLevel(rtWrap, clamp((p.xz - airMap.xy) * airMap.z, 0.002, 0.998), 0).xz;
    return (0.20 * skyCol + 0.020 * sunCol * float3(0.8, 1, 0.45) + 0.13 * moonCol) * smoothstep(-300, -100, p.y - ground.x) * ground.y * ground.y * (0.65 + 0.35 * n.y);
}
uint Hash(uint x) { const uint s = x * 747796405u + 2891336453u, w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; return (w >> 22) ^ w; }
struct Rng { uint s; };
float Next(inout Rng r) { r.s = Hash(r.s); return (r.s >> 8) / 16777216.0; }
Rng Seed(uint2 px, uint f) { Rng r; r.s = Hash(px.x + Hash(px.y + Hash(f))); return r; }
Rng Seed(uint2 px) { Rng r; r.s = Hash(px.x + Hash(px.y + 77)); return r; }   // each pixel its own start; Turn() moves on
float Lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float2 DiscAt(float2 u) { const float a = 6.2831853 * u.x, q = sqrt(u.y); return q * float2(cos(a), sin(a)); }
float Turn(float start, float step) { return frac(start + (frame & 4095) * step); }   // frame by frame evenly over 0..1
void Basis(float3 n, out float3 a, out float3 b) {
    a = normalize(abs(n.y) < 0.9 ? cross(n, float3(0, 1, 0)) : cross(n, float3(1, 0, 0)));
    b = cross(n, a);
}

// How much of the light from l a surface takes. Leaves let some through; grass stands in all directions.
float Takes(float3 n, uint kind, float3 l) {
    const float d = dot(n, l);
    if (kind == KIND_LEAF) return max(d, 0) + 0.4 * max(-d, 0);
    if (kind == KIND_GRASS) return max(0.25 + 0.75 * d, 0);
    return max(d, 0);
}
// Where a ray from the surface starts. Trees stand still in the ray scene and sway in the picture: from outside their still self.
float3 Leave(Surface s, float3 l) {
    const float b = 1.0 + 0.0015 * s.z;
    if (s.kind == KIND_LEAF) return s.pos + l * (max(12, s.bent) + b);
    return s.pos + s.n * ((s.kind == KIND_CHARACTER ? max(1.5, s.bent) : s.bent) + b) + l * 0.5 * b;
}
bool Blocked(float3 from, float3 dir, float dist, uint mask) {
    if (dist <= 0) return false;
    RayDesc r;
    r.Origin = from; r.Direction = dir; r.TMin = 0; r.TMax = dist;
    return RtTrace(r, mask, alphaRef, true).t >= 0;
}

struct Lamp { float3 pos; float range; float3 color; };
static const uint kLightCells = 64, kLightAt = 4 + kLightCells * kLightCells, kLightListAt = kLightAt + 512 * 8;
Lamp LampAt(uint i) {
    const uint at = (kLightAt + i * 8) * 4;
    const float4 pr = asfloat(lightGrid.Load4(at));
    Lamp l; l.pos = pr.xyz; l.range = pr.w; l.color = asfloat(lightGrid.Load3(at + 16));
    return l;
}
// The lamps that may reach a place: first index into the list << 8 | how many
uint LampsAt(float3 p) {
    const uint4 head = lightGrid.Load4(0);
    if (head.w == 0) return 0;
    const int2 cell = (int2)floor((p.xz - asfloat(head.xy)) / asfloat(head.z));
    if (any(cell < 0) || any(cell >= (int)kLightCells)) return 0;
    return lightGrid.Load((4 + cell.y * kLightCells + cell.x) * 4);
}
uint LampIndex(uint list, uint i) { return lightGrid.Load((kLightListAt + (list >> 8) + i) * 4); }
// Strong close by, exactly 0 at the range, no step anywhere
float Falloff(float d, float range) {
    const float x = saturate(d / range), w = 1 - x * x;
    return w * w * 2.4 / (1 + 8 * x * x);   // 2.4: the game adds its lamps up in display values, which is far brighter than adding light
}
float3 LampFrom(Surface s, uint i, out float w) {
    const Lamp l = LampAt(i);
    const float3 to = l.pos - s.pos;
    const float d = length(to);
    w = 0;
    if (d >= l.range) return 0;
    const float3 c = l.color * Falloff(d, l.range) * Takes(s.n, s.kind, to / max(d, 1e-3));
    w = Lum(c);
    return c;
}
bool LampSeen(Surface s, float3 lamp, float2 spot) {
    float3 a, b;
    Basis(normalize(lamp - s.pos), a, b);
    const float2 q = spot * 8;                            // a flame is about this wide (cm)
    const float3 to = lamp + a * q.x + b * q.y - s.pos, dir = normalize(to), from = Leave(s, dir);
    const float d = dot(lamp + a * q.x + b * q.y - from, dir);
    return !Blocked(from, dir, d - 2, 1) && !Blocked(from, dir, d - 35, 6);   // its own fixture does not shade a lamp
}
// Lamps chosen by how much light they would give, evenly through the choice, their shadows traced: right on average.
float3 LampLight(Surface s, inout Rng rng, uint asked) {
    const uint list = LampsAt(s.pos), count = list & 255;
    float sum = 0, w;
    for (uint i = 0; i < count; ++i) { LampFrom(s, LampIndex(list, i), w); sum += w; }
    const float u = Turn(Next(rng), 0.6180340);
    const float2 r = float2(Next(rng), Next(rng));
    if (sum <= 0) return 0;
    float3 total = 0;
    [loop] for (uint k = 0; k < asked; ++k) {
        float left = (u + k) / asked * sum;
        for (uint n = 0; n < count; ++n) {
            const uint at = LampIndex(list, n);
            const float3 c = LampFrom(s, at, w);
            left -= w;
            if (w <= 0 || (left > 0 && n + 1 < count)) continue;
            if (LampSeen(s, LampAt(at).pos, DiscAt(float2(Turn(frac(r.x + k / (float)asked), 0.7548777), Turn(r.y, 0.5698403))))) total += c / w;
            break;
        }
    }
    return sum / asked * total;
}
float3 LampLight(Surface s, inout Rng rng) { return LampLight(s, rng, (uint)picks); }
// Sun or moon, whichever chance picks by strength
float3 SkyLamp(Surface s, inout Rng rng) {
    const float3 sun = sunCol * Takes(s.n, s.kind, sunDir), moon = moonCol * Takes(s.n, s.kind, moonDir);
    const float ws = Lum(sun), wm = Lum(moon);
    if (ws + wm <= 0) return 0;
    const bool pick = Turn(Next(rng), 0.6180340) * (ws + wm) < ws;
    float3 a, b;
    const float3 to = pick ? sunDir : moonDir;
    Basis(to, a, b);
    const float2 q = DiscAt(float2(Turn(Next(rng), 0.7548777), Turn(Next(rng), 0.5698403))) * discSize;
    const float3 dir = normalize(to + a * q.x + b * q.y);
    if (Blocked(Leave(s, dir), dir, 1e6, 7)) return 0;
    return pick ? sun * (ws + wm) / ws : moon * (ws + wm) / wm;
}
#ifndef DENOISE
#include "rt_probes.hlsli"
// What a ray met: its place and side, and the part of the light it gives back. False: a side that the game does not show.
bool Met(RayDesc r, RtFound f, float mip, out Surface s, out float3 own) {
    s = (Surface)0; own = 0;
    const RtGeometry g = rtGeometry[f.geometry];
    const uint3 tri = RtTriangle(g, f.prim);
    const float3 n = RtFacing(g, tri, f);
    const bool behind = dot(n, r.Direction) > 0;
    if (behind && f.mask == 1 && !(g.flags & 1)) return false;
    s.pos = r.Origin + r.Direction * f.t;
    s.n = behind ? -n : n;
    s.kind = g.flags & 1 ? KIND_LEAF : KIND_SOLID; s.any = true; s.z = 100;   // cards with holes: nearly all of them are leaves
    const float3 texel = rtTex[NonUniformResourceIndex(g.tex)].SampleLevel(rtWrap, RtUv(g, tri, f.bary), mip).rgb;
    own = min(pow(texel, 1.8) * (g.flags & 1 ? 2 : 1), 0.85);   // light goes to and fro among leaves
    return true;
}
#endif
