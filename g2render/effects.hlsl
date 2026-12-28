// Phase 1H: particles, decals, trails and see-through level polygons, in the order the engine sorted them.
cbuffer Effect : register(b0) {
    row_major float4x4 viewProj;
    float4 fogColor;
    float2 fogRange;      // start, end (view-space z)
    float2 depthToZ;      // view z = depthToZ.y / (depth - depthToZ.x)
    uint flags;           // EffectFlags
    uint kind;            // 0: covers what is behind, 1: adds light, 2: darkens
};
Texture2D<float4> tex : register(t0);
Texture2D<float> depth : register(t1);
SamplerState texSampler : register(s0);

#ifdef RAYS
#include "rt_draw.hlsli"
#endif
struct VIn { float3 pos : POSITION; float4 col : COLOR; float2 uv : TEXCOORD; float soft : SOFT; };
struct VOut { float4 pos : SV_Position; float4 col : COLOR; float2 uv : TEXCOORD0; nointerpolation float soft : SOFT; };
struct POut { float4 color : SV_Target0; float4 glow : SV_Target1; float reactive : SV_Target2; };

VOut VSMain(VIn i) {
    VOut o;
    o.pos = mul(float4(i.pos, 1), viewProj);
    if (flags & 8) {   // EFFECT_LEVEL: 3 mm and 0.01 % nearer, so it never fights the solid polygon it lies on
        const float w = o.pos.w, n = w * 0.9999 - 0.3;
        if (n > 0) o.pos.z = max(depthToZ.x + depthToZ.y / n, 0) * w;
    }
    o.col = i.col;
#ifdef RAYS
    if (flags & 16) {   // EFFECT_LIT: in place of the light the game gave it. A constant light (stained glass) stays
        const float3 light = rt::Shown(rt::LightIn(i.pos, o.pos.w));
        if (flags & 8) { if (any(abs(i.col.rgb * 255 - 200) > 0.6)) o.col.rgb = light; }
        else o.col.rgb *= clamp(light, rt::seep > 0 ? 0.2 : 0, 1.3);
    }
#endif
    o.uv = i.uv;
    o.soft = i.soft;
    return o;
}

// A puff of steam (EFFECT_PUFF), no picture: thin and torn at its edge. uv: -1..1 over the quad, u + 8 k for the k-th kind
float Speck(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float Cloud(float2 p) {
    const float2 c = floor(p), f = p - c, s = f * f * (3 - 2 * f);
    return lerp(lerp(Speck(c), Speck(c + float2(1, 0)), s.x), lerp(Speck(c + float2(0, 1)), Speck(c + 1), s.x), s.y);
}
float Puff(float2 uv) {
    const float k = round(uv.x / 8);
    const float2 q = uv - float2(8 * k, 0), at = q * 1.7 + float2(k * 17.3, k * 5.1);
    const float torn = Cloud(at) * 0.55 + Cloud(at * 2.1 + 9) * 0.3 + Cloud(at * 4.3 + 4) * 0.15, edge = saturate(1 - dot(q, q));
    return edge * edge * saturate(0.25 + 1.5 * (torn - 0.2));
}
POut PSMain(VOut i) {
    const float4 t = tex.Sample(texSampler, i.uv);
    float4 c = i.col;
    if (flags & 1) c.rgb *= t.rgb;
    if (flags & 2) c.a *= t.a;
    if (flags & 128) c.a *= Puff(i.uv);
    const float z = i.pos.w;
    if (flags & 4) c.rgb = lerp(fogColor.rgb, c.rgb, saturate((fogRange.y - z) / max(fogRange.y - fogRange.x, 1e-4)));
    if (i.soft > 0) {
        const float d = depth.Load(int3(i.pos.xy, 0));
        const float behind = d < 1 ? depthToZ.y / (d - depthToZ.x) - z : i.soft;
        c.a *= saturate(behind / i.soft);
    }
    POut o;
    o.color = c;
    o.glow = float4(kind == 0 ? float3(0, 0, 0) : c.rgb, c.a);
    if (flags & 32) {   // 64: added whatever its alpha. EFFECT_STRIP: lightning glows, the wide faint trail of a weapon does not
        const float bright = saturate((flags & 64 ? 1 : c.a) * max(c.r, max(c.g, c.b)));
        o.glow.rgb *= bright * bright;
    }
    // Phase 2: the older frames know nothing of this pixel's particle (up to 0.9: fully reactive pixels shimmer)
    o.reactive = min(0.9, kind == 1 ? c.a * max(c.r, max(c.g, c.b)) : c.a);
    return o;
}
