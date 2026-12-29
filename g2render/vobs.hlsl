// g2render vob shader (Phase 1C): static-mesh vobs with Classic lighting, as D3D7 fixed function lights them for the
// engine: per vertex, colour = saturate(ambient + sum(light diffuse * max(0, N.L) * attenuation)), material diffuse =
// ambient = 1, emissive 0; texture MODULATE. Row-vector convention: clip = pos * world * viewProj.
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    float4 viewZ;        // column 2 of the view matrix
    float4 fogColor;     // rgb; a > 0: linear fog on
    float2 fogRange;
    uint alphaTest;      // bit 0: discard texels with alpha below info.z; bits 8-15: reflection strength * 255
    float blendAlpha;    // 0: solid; else a see-through part or a fading object: its material's opacity (1 when solid)
};
struct Light {
    float4 colorType;    // rgb diffuse, w: 1 point, 2 spot (lit as a point), 3 directional
    float4 posRange;     // world position, range
    float4 dir;          // world direction the light travels (directional)
    float4 att;          // 1 / (x + y d + z d^2)
};
cbuffer Instance : register(b1) {
    row_major float4x4 world;   // object -> world
    uint4 info;                 // x ambient (D3DCOLOR), y light count, z alpha reference (0 = 128), w asuint(transparency)
    Light lights[8];
    float4 wind;                // Phase 1E: x minY, y maxY (object space), z wind (0: still), w time (s)
    float4 camera;              // world position; w 1: reflections on (not in the models' constants)
    row_major float4x4 prevWorld;   // Phase 2: object -> world a frame ago
};
#include "wind.hlsli"
#include "motion.hlsli"
#include "classic.hlsli"
#include "dissolve.hlsli"
Texture2D tex : register(t0);
SamplerState texSampler : register(s0);

#ifdef RAYS
#include "rt_draw.hlsli"
#endif
struct VIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
};
struct VOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 light : COLOR;
    float viewZ : TEXCOORD2;
    float3 toEye : TEXCOORD3;   // world, camera - vertex
    float3 nrm : TEXCOORD4;
    float3 back : COLOR1;       // the light on the other side, for leaf cards
    float4 prevClip : PREVCLIP; // Phase 2
    float bent : BENT;          // how far the wind has moved it
};
#ifdef GBUFFER
#include "gbuffer.hlsli"
#ifndef KIND
#define KIND (alphaTest & 1 ? KIND_LEAF : KIND_SOLID)
#endif
#else
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
    float2 motion : SV_Target2;
};
#endif

VOut VSMain(VIn i) {
    VOut o;
    float4 wp = mul(float4(i.pos, 1), world), was = mul(float4(i.pos, 1), prevWorld);
    float3 n = normalize(mul(i.nrm, (float3x3)world));
    if (wind.z > 0) {   // height from the mesh (object space), bend along the world's wind direction
        const float3 vp = float3(world[3][0], world[3][1], world[3][2]);
        wp.xyz += WindOffset(i.pos, wind.x, wind.y, wind.z, vp, wind.w);
        was.xyz += WindOffset(i.pos, wind.x, wind.y, wind.z, float3(prevWorld[3][0], prevWorld[3][1], prevWorld[3][2]), prevTime);
        n = WindNormal(n, i.pos, wind.x, wind.y, wind.z, vp, wind.w);
    }
    o.bent = length(wp.xyz - mul(float4(i.pos, 1), world).xyz);
    o.light = ClassicLight(wp.xyz, n);
    o.back = (alphaTest & 1) ? ClassicLight(wp.xyz, -n) : o.light;
    o.pos = mul(wp, viewProj);
    o.prevClip = mul(was, prevViewProj);
    o.uv = i.uv;
    o.viewZ = dot(wp, viewZ);
    o.toEye = camera.xyz - wp.xyz;
    o.nrm = n;
    return o;
}

#include "detail.hlsli"
#include "relief.hlsli"
#ifdef GBUFFER
// Pictures of armour and blades (world.cpp: PolishedMetal): grey, bright and even places are the metal; mail, cloth, leather and
// ornaments are not. Judged on a picture about 64 texels wide.
float Metal(float2 uv) {
    float w, h, levels;
    tex.GetDimensions(0, w, h, levels);
    const float m = min(max(log2(max(w, 1) / 64), 0), levels - 1), fine = max(m - 2, 0);
    const float3 c = tex.SampleLevel(texSampler, uv, m).rgb, lum = float3(0.2126, 0.7152, 0.0722);
    const float most = max(c.r, max(c.g, c.b)), sat = (most - min(c.r, min(c.g, c.b))) / max(most, 1e-3), l = dot(c, lum);
    float uneven = 0;
    [unroll] for (int k = 0; k < 4; ++k) {
        const float d = dot(tex.SampleLevel(texSampler, uv + float2(k & 1 ? 0.3 : -0.3, k & 2 ? 0.3 : -0.3) / 64, fine).rgb, lum) - l;
        uneven += d * d / 4;
    }
    return (1 - smoothstep(0.14, 0.32, sat)) * smoothstep(0.14, 0.36, l) * (1 - smoothstep(0.08, 0.24, sqrt(uneven)));
}
// The five bits of gbuffer.hlsli
uint ShineCode(uint bits, float2 uv) {
    const float s = ((bits >> 8) & 255) / 255.0;
    if ((bits & 0x10000) == 0) return (uint)(s * 31 + 0.5);
    const float m = (bits & 0x20000) != 0 ? Metal(uv) : 0;
    return m > 0.03 ? 15 + clamp((uint)(m * 16 + 0.5), 1, 16) : (uint)(s * 15 + 0.5);
}
#endif
POut PSMain(VOut i) {
    Dissolve(alphaTest, i.pos.xy);
    ThinNear(alphaTest, alphaTest & 1, (wind.y - wind.x) * length(world[1].xyz), i.viewZ, i.pos.xy);
    const float4 t = SampleDetail(i.uv, alphaTest & 1 ? cutoutBias : mipBias, alphaTest);
    if ((alphaTest & 1) != 0 && t.a * 255.0 < (info.z != 0 ? (float)info.z : 128.0) - 0.5) discard;
    const float3 plain = normalize(dot(i.nrm, i.toEye) < 0 ? -i.nrm : i.nrm), bump = Bumped(plain, -i.toEye, i.uv, alphaTest);
#ifdef GBUFFER
    return GOut(0, t.rgb, plain, KIND, false, ShineCode(alphaTest, i.uv), i.pos.z, PixelMotion(i.pos.xy, i.prevClip), DETAILED(alphaTest) ? max(i.bent, INSIDE(alphaTest)) : i.bent, bump, (alphaTest & 0xF8) != 0);
#else
#ifdef RAYS   // seen through or fading: drawn after the picture was lit
    const float3 light = rt::Shown(rt::LightOn(rt_cam - i.toEye, normalize(dot(i.nrm, i.toEye) < 0 ? -i.nrm : i.nrm), i.viewZ));
#else
    float3 light = dot(i.nrm, i.toEye) < 0 ? i.back : i.light;
    if (alphaTest & 4) light *= BumpShade(plain, bump, false);
#endif
    float3 c = t.rgb * light;
    float cover = blendAlpha * t.a;
    float lead = 0;
    float3 ripple = 0;
    if (blendAlpha > 3) {   // strange liquids in glass (tools/hd/metalwork.py): what is over 3 is how much they hide; bubbles rise in them
        const float3 v = normalize(i.toEye), own = camera.xyz - i.toEye - world[3].xyz;
        const bool top = abs(normalize(i.nrm).y) > 0.92;    // level: seen from above bubbles do not rise, they come up and burst
        const float2 q = top ? own.xz : float2(dot(own, normalize(cross(float3(0, 1, 0), v) + 1e-5)), own.y);
        float bubble = 0, rim = 0;
        [unroll] for (int k = 0; k < 2; ++k) {              // small ones, and fewer large ones that rise faster
            const float wide = k ? 1.9 : 1.05, high = wide * (top ? 1 : 2.3);
            const float col = floor(q.x / wide), h = frac(sin(col * 91.17 + k * 37.7) * 43758.5453);
            const float y = q.y - (top ? 0 : wind.w * (k ? 5.5 : 3.2) * (0.7 + 0.6 * h)) + h * 50, row = floor(y / high);
            const float a = frac(sin(row * 12.9898 + col * 78.233 + k * 7.1) * 43758.5453);
            const float r = wide * (0.12 + 0.2 * a) * step(top ? (k ? 0.85 : 0.7) : k ? 0.6 : 0.35, a) * (top ? sqrt(frac(wind.w * (0.5 + 0.5 * h) + a * 7)) : 1);
            const float2 off = float2((frac(q.x / wide) - 0.5) * wide - (top ? 0 : sin(wind.w * 4 + a * 40)) * wide * 0.12, (frac(y / high) - 0.5) * high);
            const float d = length(off), soft = max(top ? length(fwidth(q)) * 0.7 : fwidth(q.x), 0.04);
            const float seen = saturate(r / (soft * 1.4));       // smaller than a pixel: it fades, else far away all would be foam
            if (r > 0) { bubble = max(bubble, seen * (1 - smoothstep(r - soft, r + soft, d))); rim = max(rim, seen * (1 - smoothstep(0, soft + r * 0.35, abs(d - r)))); }
        }
        const float slow = 0.5 + 0.25 * sin(q.x * 0.35 + wind.w * 0.9 + 1.7 * sin(q.y * 0.4 - wind.w * 0.6)) + 0.25 * sin(q.y * 0.55 - wind.w * 1.3 + q.x * 0.2);
        c = t.rgb * light * (0.75 + 0.5 * slow) + t.rgb * (0.10 + 0.10 * slow);            // it glows a little by itself
        c = lerp(c, t.rgb * light * 1.5 + 0.22 * light + t.rgb * 0.2, saturate(0.35 * bubble + 0.65 * rim));
        const float edge = pow(1 - saturate(abs(dot(normalize(i.nrm), v))), 3);           // along its outline one looks through the glass and more of the liquid
        cover = saturate(blendAlpha - 3 + 0.5 * rim + 0.06 * bubble + 0.3 * edge);
    } else if (blendAlpha > 2) {   // the broth in a cauldron (world.cpp: HasBroth): what is over 2 is how much of it hides the pot, looking straight down
        const float2 at = (camera.xyz - i.toEye).xz;
        const float s = wind.w;
        const float2 g = float2(cos(at.x * 0.31 + s * 1.7) + 0.7 * cos(at.x * 0.19 - at.y * 0.42 - s * 2.3), cos(at.y * 0.35 - s * 1.9) - 0.9 * cos(at.x * 0.19 - at.y * 0.42 - s * 2.3));
        ripple = float3(g.x, 0, g.y) * 0.035;
        const float down = saturate(abs(dot(normalize(i.nrm), normalize(i.toEye))));
        c = t.rgb * (blendAlpha > 2.33 ? float3(1.3, 1.6, 1.05) : 1.15) * light;      // the soup is green, as it looks in the game
        cover = 1 - pow(abs(3 - blendAlpha), 1 / max(down, 0.3));    // a slanting look goes through more of it
    } else if (blendAlpha > 1) {   // a window pane (world.cpp: kGlass): clear glass in a lattice of lead, diamonds of 14 x 17 cm
        const float2 q = float2(i.uv.x * 3 + i.uv.y * 6, i.uv.x * 3 - i.uv.y * 6), w = max(fwidth(q), 1e-4);
        const float2 off = 0.5 - abs(frac(q) - 0.5), line_ = lerp(1 - smoothstep(0.028, 0.028 + w, off), 0.06, saturate(w * 2 - 0.5));   // far away: how much of it is lead
        lead = max(line_.x, line_.y);
        const float2 cell = floor(q);
        const float one = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);   // no two pieces of old glass are the same
        c = lerp(float3(0.55, 0.62, 0.52) * (0.8 + 0.4 * one), float3(0.10, 0.10, 0.11), lead) * light;
        cover = lerp((blendAlpha - 1) * (0.7 + 0.6 * one), 1, lead);
    }
    const float shine = ((alphaTest >> 8) & 255) / 255.0;
    if (shine > 0) {   // the open sky (the fog's colour, brighter upwards) or dark ground, stronger at glancing angles
        const float3 v = normalize(i.toEye);
        float3 n = normalize(i.nrm + ripple);
        if (dot(n, v) < 0) n = -n;
        const float up = reflect(-v, n).y;
        const float3 env = lerp(fogColor.rgb * 0.25, fogColor.rgb * 1.2 + 0.1, smoothstep(-0.3, 0.6, up)) *
                           saturate(0.2 + dot(light, 0.4));
        const float k = shine * (0.3 + 0.6 * pow(1 - saturate(dot(n, v)), 4));
        c = lerp(c, env, saturate(k) * (1 - 0.8 * lead));
        if (blendAlpha > 1 || shine > 0.85) cover = max(cover, 0.8 * saturate(k));   // shine: thin glass is seen by what it mirrors
    }
    if (fogColor.a > 0) {
        const float f = saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4));
        c = lerp(fogColor.rgb, c, f);
    }
    POut o;
    o.color = float4(c, blendAlpha > 0 ? cover * (1 - asfloat(info.w)) : 1);
    o.depth = i.pos.z;
    o.motion = PixelMotion(i.pos.xy, i.prevClip);
    return o;
#endif
}
