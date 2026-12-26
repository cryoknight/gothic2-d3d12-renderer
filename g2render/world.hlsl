// g2render world shader. Row-vector convention (D3D7): clip = pos * view * proj.
// Outputs: SV_Target0 colour (alpha 1 = world pixel), SV_Target1 the projected depth (for ddraw.dll's composite).
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    float4 viewZ;        // column 2 of the view matrix: view-space z = dot(float4(pos, 1), viewZ)
    float4 fogColor;     // rgb; a > 0: linear fog on
    float2 fogRange;     // start, end (view-space z)
    uint alphaTest;      // 1: discard texels with alpha < 0.5
    uint hasLightmap;
};
// Per frame: the engine's static light colours (FramePacket::lightLut) and texture-stage ops (FramePacket::texOp).
cbuffer Light : register(b1) {
    uint4 lut[128];      // [0..255] vertex-lit, [256..511] lightmapped; D3DCOLOR, alpha 0 = use the vertex colour
    uint4 ops;           // stage 0 / 1 op: x, y vertex-lit; z, w lightmapped (D3DTOP; 0 = MODULATE)
    uint4 srcs;          // what each stage samples, same order: 1 material texture, 2 lightmap, 0 = default
    uint4 alpha;         // x: alpha-test reference 0..255 (texels below it are cut), 0 = 128; y: time (s, float bits); z: trees in the table; w: how much of the fog's light rooms get (float bits)
};
#include "wind.hlsli"
#include "motion.hlsli"
#include "lights.hlsli"
#include "dissolve.hlsli"
// Phase 1E: the trees built into the level mesh (WorldTree): minY, maxY, wind, phase; entry 0 stays still
StructuredBuffer<float4> trees : register(t2);
// Phase 1E grass clutter (clutter.h): instanced prototype meshes, lit by the ground's own static light
cbuffer Clutter : register(b2) {
    float4 grassCam;     // xyz camera (world), w radius (cm)
    float4 grassMesh;    // x: mesh lowest y, y: mesh height, z: target height (cm), w: wind
};
struct GrassInstance { float3 pos; float yaw; float scale; uint color; uint proto; float rank; };
StructuredBuffer<GrassInstance> grass : register(t3);
// Phase 4B: detailed firs in the places of the level's own
struct FirInstance { row_major float4x4 world; uint tree, color, bits, unused; };
StructuredBuffer<FirInstance> firs : register(t3);
Texture2D tex : register(t0);
Texture2D lightmap : register(t1);
SamplerState texSampler : register(s0);
SamplerState lmSampler : register(s1);

struct VIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    float2 lmuv : TEXCOORD1;
    float4 col : COLOR;
    uint tree : TREE;
};
struct VOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float2 lmuv : TEXCOORD1;
    float3 light : COLOR;
    float viewZ : TEXCOORD2;
    float3 wpos : TEXCOORD3;
    float3 nrm : NORMAL;
    float4 prevClip : PREVCLIP;   // Phase 2: where it was a frame ago
    nointerpolation uint hd : HD; // Phase 4B: dissolve.hlsli
#ifdef GBUFFER
    float3 tint : TINT;           // of the texture (grass)
    nointerpolation uint kind : KIND;
    float bent : BENT;            // how far the wind has moved it
#endif
};

// D3D7 texture stage op on (arg1, arg2): MODULATE (0 = default, 4), 2X (5), 4X (6), SELECTARG1 (2), SELECTARG2 (3)
float3 StageOp(uint op, float3 arg1, float3 arg2) {
    if (op == 1) return arg2;   // DISABLE: the stage passes CURRENT through
    if (op == 2) return arg1;
    if (op == 3) return arg2;
    if (op == 5) return saturate(arg1 * arg2 * 2);
    if (op == 6) return saturate(arg1 * arg2 * 4);
    if (op == 7) return saturate(arg1 + arg2);          // ADD
    if (op == 8) return saturate(arg1 + arg2 - 0.5);    // ADDSIGNED
    return arg1 * arg2;
}
#ifdef GBUFFER
#include "gbuffer.hlsli"
#else
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
    float2 motion : SV_Target2;
};
#endif

float3 StaticLight(float3 col, uint lightmapped) {   // the colour the engine draws this static light level with now
    const uint k = (lightmapped != 0 ? 256 : 0) + (uint)round(max(col.r, max(col.g, col.b)) * 255.0);
    const uint e = lut[k >> 2][k & 3];
    return (e >> 24) != 0 ? float3((e >> 16) & 255, (e >> 8) & 255, e & 255) / 255.0 : col;
}

// 0..1, smooth over some metres: darker, lusher patches in a meadow
float GrassPatch(float2 p) {
    p *= 0.0034;   // rad per cm: about 18 m a wave, and a finer one across it
    return saturate(0.5 + 0.28 * sin(p.x + 1.7 * sin(p.y * 0.63)) + 0.28 * sin(p.y * 1.9 + 1.3 * sin(p.x * 1.41)));
}

VOut VSClutter(float3 pos : POSITION, float2 uv : TEXCOORD0, uint id : SV_InstanceID) {
    const GrassInstance g = grass[id];
    // the grass thins out with distance (clutter.h ClutterKeep): each clump grows in by itself, far away; at the edge of
    // the radius all of it shrinks to nothing. The clumps that remain get wider, so that the meadow still looks covered.
    const float dist = length(g.pos.xz - grassCam.xz);
    const float keep = pow(2000.0 / max(dist, 1.0), 2);
    const float fade = saturate((grassCam.w - dist) / (0.2 * grassCam.w)) * saturate((keep - g.rank) / (0.3 * keep));
    const float wide = min(pow(saturate(keep), -0.3), 1.8);
    const float s = g.scale * fade * grassMesh.z / max(grassMesh.y, 1.0);
    const float c = cos(g.yaw), n = sin(g.yaw);
    const float3 q = float3(pos.x * wide, pos.y - grassMesh.x, pos.z * wide) * s;
    float3 wp = float3(q.x * c + q.z * n, q.y, q.z * c - q.x * n);
    const float phase = dot(g.pos.xz, float2(0.0021, 0.0017)) + g.yaw * 0.15;
    VOut o;
    o.prevClip = mul(float4(wp + WindBend(pos.y, grassMesh.x, grassMesh.x + grassMesh.y, grassMesh.w * fade, phase, prevTime) + g.pos, 1), prevViewProj);
    wp += WindBend(pos.y, grassMesh.x, grassMesh.x + grassMesh.y, grassMesh.w * fade, phase, asfloat(alpha.y)) + g.pos;
    o.pos = mul(float4(wp, 1), viewProj);
    o.uv = uv;
    o.lmuv = 0;
    // the blade textures are darker than the ground they cover; each clump has its own shade, warmer or cooler
    const float shade = frac(g.yaw * 7.31);
    o.light = StaticLight(float3((g.color >> 16) & 255, (g.color >> 8) & 255, g.color & 255) / 255.0, 0) *
              lerp(float3(1.1, 1.2, 1.15), float3(1.45, 1.35, 1.2), shade) * lerp(0.72, 1.08, GrassPatch(g.pos.xz));
    o.viewZ = dot(float4(wp, 1), viewZ);
    o.wpos = wp;
    o.nrm = float3(0, 1, 0);   // as the ground it stands on
    o.hd = 0;
#ifdef GBUFFER
    o.light = 0;
    o.tint = lerp(float3(1.1, 1.2, 1.15), float3(1.45, 1.35, 1.2), shade) * lerp(0.72, 1.08, GrassPatch(g.pos.xz));
    o.kind = KIND_GRASS;
    o.bent = 0;                   // grass is not in the ray scene
#endif
    return o;
}

// The forest floor (floor.h): plants, leaves and twigs of their own colours. grassCam: camera, radius; grassMesh: full distance, height, kind, wind
struct FloorInstance { float3 pos; float yaw; float scale; uint nrm, color; float rank; };
StructuredBuffer<FloorInstance> floorAt : register(t3);
float3 FloorColour(uint kind, float2 uv, float own) {
    const float l = frac(uv.y * 7.3 + own), tip = uv.x;
    if (kind == 0) {                              // fallen leaves: brown, ochre, some still green
        const float3 c = l < 0.4 ? float3(0.36, 0.22, 0.10) : l < 0.7 ? float3(0.46, 0.31, 0.13) : l < 0.88 ? float3(0.25, 0.16, 0.09) : float3(0.33, 0.33, 0.13);
        return c * (0.75 + 0.4 * tip);
    }
    if (kind == 1) return lerp(float3(0.10, 0.09, 0.04), lerp(float3(0.22, 0.30, 0.09), float3(0.42, 0.36, 0.13), l * l), smoothstep(0.05, 0.6, tip));
    if (kind == 2) return lerp(float3(0.13, 0.13, 0.06), lerp(float3(0.17, 0.26, 0.09), float3(0.27, 0.31, 0.11), l), smoothstep(0.1, 0.9, tip));
    if (kind == 3) return lerp(float3(0.24, 0.22, 0.10), lerp(float3(0.38, 0.42, 0.16), float3(0.62, 0.53, 0.27), l), smoothstep(0.0, 0.8, tip));
    return lerp(float3(0.20, 0.145, 0.095), float3(0.29, 0.23, 0.16), l);
}
VOut VSFloor(float3 pos : POSITION, float3 nrm : NORMAL, float2 uv : TEXCOORD0, uint id : SV_InstanceID) {
    const FloorInstance g = floorAt[id];
    const uint kind = (uint)grassMesh.z;
    const float dist = length(g.pos.xz - grassCam.xz);
    const float keep = pow(grassMesh.x / max(dist, 1.0), 2);
    const float s = g.scale * saturate((grassCam.w - dist) / (0.25 * grassCam.w)) * saturate((keep - g.rank) / (0.3 * keep));
    const float c = cos(g.yaw), n = sin(g.yaw), wide = min(pow(saturate(keep), -0.25), 1.5);
    float3 q = float3(pos.x * wide, pos.y, pos.z * wide) * s;
    q = float3(q.x * c + q.z * n, q.y, q.z * c - q.x * n);
    const float3 up = normalize(float3(g.nrm & 1023, (g.nrm >> 10) & 1023, (g.nrm >> 20) & 1023) / 1023.0 * 2 - 1);
    q.y -= dot(q.xz, up.xz) / max(up.y, 0.5);     // along the slope
    const float phase = dot(g.pos.xz, float2(0.0021, 0.0017)) + g.yaw * 0.15;
    VOut o;
    const float3 was = q + g.pos + WindBend(pos.y, 0, grassMesh.y, grassMesh.w * s, phase, prevTime);
    const float3 wp = q + g.pos + WindBend(pos.y, 0, grassMesh.y, grassMesh.w * s, phase, asfloat(alpha.y));
    o.prevClip = mul(float4(was, 1), prevViewProj);
    o.pos = mul(float4(wp, 1), viewProj);
    // flat things a little nearer in depth only: the ground is not exactly the game's (land.h), least where one stands
    const float lift = (kind == 0 || kind == 4) ? 2 + 18 * smoothstep(1200, 3500, dist) : 0;
    const float4 near_ = mul(float4(wp + normalize(grassCam.xyz - wp) * lift, 1), viewProj);
    if (near_.w > 1) o.pos.z = near_.z / near_.w * o.pos.w;
    const float3 m = float3(nrm.x * c + nrm.z * n, nrm.y, nrm.z * c - nrm.x * n);
    const float3 colour = FloorColour(kind, uv, g.yaw * 1.31) * lerp((kind == 0 || kind == 4) ? 0.8 : 0.35, 1.25, smoothstep(0, 1, saturate(pos.y / grassMesh.y))) * (kind == 3 ? 0.8 + 0.2 * abs(m.y) : 0.45 + 0.55 * pow(abs(m.y), 1.5)) * (0.75 + 0.5 * frac(uv.y * 23.1 + g.yaw)) * lerp(0.85, 1.12, GrassPatch(g.pos.xz * 1.7));
    o.uv = colour.xy;
    o.lmuv = float2(colour.z, 0);
    o.light = StaticLight(float3((g.color >> 16) & 255, (g.color >> 8) & 255, g.color & 255) / 255.0, 0) * 1.6;   // our colours are true ones, the game's light is for its bright pictures
    o.viewZ = dot(float4(wp, 1), viewZ);
    o.wpos = wp;
    o.nrm = up;                                   // lit as the ground it stands on
    o.hd = 0;
#ifdef GBUFFER
    o.light = 0; o.tint = 1; o.kind = KIND_GRASS; o.bent = 0;
#endif
    return o;
}

VOut VSFir(float3 pos : POSITION, float3 nrm : NORMAL, float2 uv : TEXCOORD0, uint id : SV_InstanceID) {
    const FirInstance f = firs[id];
    VOut o;
    const float4 at = mul(float4(pos, 1), f.world);
    float4 p = at, q = at;
    if (f.tree != 0 && f.tree < alpha.z) {             // as the level's own tree bends
        const float4 t = trees[f.tree];
        p.xyz += WindBend(at.y, t.x, t.y, t.z * treeWind, t.w, asfloat(alpha.y));
        q.xyz += WindBend(at.y, t.x, t.y, t.z * treeWind, t.w, prevTime);
    }
    o.pos = mul(p, viewProj);
    o.prevClip = mul(q, prevViewProj);
    o.uv = uv;
    o.lmuv = 0;
    o.light = StaticLight(float3((f.color >> 16) & 255, (f.color >> 8) & 255, f.color & 255) / 255.0, 0);
    o.viewZ = dot(p, viewZ);
    o.wpos = p.xyz;
    o.nrm = normalize(mul(nrm, (float3x3)f.world));
    o.hd = f.bits;
#ifdef GBUFFER
    o.light = 0;
    o.tint = 1;
    o.kind = (alphaTest & 1) ? KIND_LEAF : KIND_SOLID;
    o.bent = length(p.xyz - at.xyz);
#endif
    return o;
}

VOut VSMain(VIn i) {
    VOut o;
    float4 p = float4(i.pos, 1), q = p;
    if (i.tree != 0 && i.tree < alpha.z) {
        float4 t = trees[i.tree];
        t.z *= treeWind;
        p.xyz += WindBend(i.pos.y, t.x, t.y, t.z, t.w, asfloat(alpha.y));
        q.xyz += WindBend(i.pos.y, t.x, t.y, t.z, t.w, prevTime);
    }
    o.pos = mul(p, viewProj);
    o.prevClip = mul(q, prevViewProj);
    o.uv = i.uv;
    o.lmuv = i.lmuv;
    o.light = i.col.a == 0 ? i.col.rgb : StaticLight(i.col.rgb, hasLightmap);   // alpha 0: a constant light
    o.viewZ = dot(p, viewZ);
    o.wpos = p.xyz;
    o.nrm = i.nrm;
    o.hd = 0;
#ifdef GBUFFER
    if (i.col.a != 0) o.light = 0;   // the rays light it; a constant light shines by itself
    o.tint = i.col.a != 0 ? 1 : 0;
    o.kind = (alphaTest & 1) ? KIND_LEAF : KIND_SOLID;
    o.bent = length(p.xyz - i.pos);
#endif
    return o;
}

POut PSFloor(VOut i) {
    const float3 own = float3(i.uv, i.lmuv.x);
#ifdef GBUFFER
    return GOut(0, own, i.nrm, KIND_GRASS, false, 0, i.pos.z, PixelMotion(i.pos.xy, i.prevClip), 0, i.nrm);
#else
    float3 c = own * (i.light + PointLights(i.wpos, normalize(i.nrm)));
    if (fogColor.a > 0) c = lerp(fogColor.rgb, c, saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4)));
    POut o;
    o.color = float4(c, 1);
    o.depth = i.pos.z;
    o.motion = PixelMotion(i.pos.xy, i.prevClip);
    return o;
#endif
}

#include "detail.hlsli"
#include "relief.hlsli"
#include "rock.hlsli"
#define ROCK(bits) (((bits) >> 8) & 1)
POut PSMain(VOut i) {
    const uint hd = alphaTest | i.hd;
    Dissolve(hd, i.pos.xy);
    ThinNear(hd, alphaTest & 1, 1e4, i.viewZ, i.pos.xy);
    float4 t = SampleDetail(i.uv, (alphaTest & 1) ? cutoutBias : mipBias, alphaTest);
    if ((alphaTest & 1) != 0 && t.a * 255.0 < (alpha.x != 0 ? (float)alpha.x : 128.0) - 0.5) discard;
    float3 bump = Bumped(i.nrm, i.wpos, i.uv, alphaTest);
    if (ROCK(alphaTest)) {
        float shade;
        bump = Rock(i.nrm, bump, i.wpos, dots.y, shade);
        t.rgb *= shade * RockGrain(i.nrm, i.wpos, i.uv, dots.y, alphaTest);
    }
#ifdef GBUFFER
    return GOut(t.rgb * i.light, saturate(t.rgb * i.tint), i.nrm, i.kind, hasLightmap != 0, 0, i.pos.z, PixelMotion(i.pos.xy, i.prevClip), DETAILED(hd) ? max(i.bent, 1) : i.bent, bump
#ifdef LAND
        , true
#endif
        );
#else
    float3 c;
    if (hasLightmap != 0) {   // two stages, each sampling the material texture or the lightmap (FramePacket::texSrc)
        float3 lm = lightmap.Sample(lmSampler, i.lmuv).rgb;
        uint s0 = srcs.z != 0 ? srcs.z : 1, s1 = srcs.w != 0 ? srcs.w : 2;
        c = StageOp(ops.z, s0 == 2 ? lm : t.rgb, i.light);
        c = StageOp(ops.w, s1 == 2 ? lm : t.rgb, c);
    } else {
        c = StageOp(ops.x, t.rgb, i.light);
    }
    if (alphaTest & 0x104) c *= BumpShade(normalize(i.nrm), bump, hasLightmap != 0);
    c += t.rgb * PointLights(i.wpos, normalize(bump));
    if (fogColor.a > 0) {
        float f = saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4));
        // rooms (lightmapped) fade to the dark of a doorway: outdoor haze inside made far doors glow like the sky
        c = lerp(fogColor.rgb * (hasLightmap != 0 ? asfloat(alpha.w) : 1.0), c, f);
    }
    POut o;
    o.color = float4(c, 1);
    o.depth = i.pos.z;
    o.motion = PixelMotion(i.pos.xy, i.prevClip);
    return o;
#endif
}
