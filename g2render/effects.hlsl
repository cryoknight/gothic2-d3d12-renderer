// Phase 1H: particles, decals, trails and see-through level polygons, in the order the engine sorted them.
cbuffer Effect : register(b0) {
    row_major float4x4 viewProj;
    float4 fogColor;
    float2 fogRange;      // start, end (view-space z)
    float2 depthToZ;      // view z = depthToZ.y / (depth - depthToZ.x)
    uint flags;           // EffectFlags
    uint kind;            // 0: covers what is behind, 1: adds light, 2: darkens
    float share;          // how much of this picture is there, while a cobweb changes into the pack's
    float webbed;         // 1: tex holds the pack's threads (webs.h)
    float4 tile[2];       // u0 v0 u1 v1 of each layer
    float3 eye;
    float flat;           // 1: one layer, a spider's wheel
};
Texture2D<float4> tex : register(t0);
Texture2D<float> depth : register(t1);
SamplerState texSampler : register(s0);

#ifdef RAYS
#include "rt_draw.hlsli"
#endif
struct VIn { float3 pos : POSITION; float4 col : COLOR; float2 uv : TEXCOORD; float soft : SOFT; };
struct VOut { float4 pos : SV_Position; float4 col : COLOR; float2 uv : TEXCOORD0; nointerpolation float soft : SOFT; float3 at : AT; };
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
        else o.col.rgb *= clamp(light, webbed > 0.5 ? (rt::seep > 0 ? 0.75 : 0.3) : rt::seep > 0 ? 0.2 : 0, 1.3);   // cobwebs stay visible in the dark
    }
#endif
    o.uv = i.uv;
    o.at = i.pos - eye;   // small numbers: Web looks at how it changes from pixel to pixel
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
// Threads in place of the game's flat picture: two sheets that belly out before and behind the polygon and wave a little, seen from the eye
float4 Web(VOut i) {
    const float3 px = ddx(i.at), py = ddy(i.at);
    const float2 ux = ddx(i.uv), uy = ddy(i.uv);
    const float turn = ux.x * uy.y - ux.y * uy.x;
    const float3 n = normalize(cross(px, py) + 1e-12), ray = normalize(i.at);
    float3 along = 0, down = 0;                      // cm to one u, one v
    if (abs(turn) > 1e-14) { along = (px * uy.y - py * ux.y) / turn; down = (py * ux.x - px * uy.x) / turn; }
    const float wide = length(along), high = length(down), lean = dot(ray, n);
    const float room = clamp(min(wide, high) * 0.05, 0, 12);
    float4 sum = 0;
    float open = 1;
    for (int k = 0; k < 2 - (flat > 0.5 ? 1 : 0); ++k) {
        float2 uv = i.uv;
        if (flat < 0.5 && wide > 1 && high > 1) {
            const float belly = 4 * saturate(uv.x * (1 - uv.x)) * saturate(0.35 + 0.65 * uv.y), wave = 0.6 * sin(uv.x * 9 + k * 2.1 + 2 * uv.y) + 0.4 * sin(uv.y * 7 + k * 4 + uv.x * 3);
            const float h = room * ((k ? 1 : -1) + 0.5 * wave) * belly;
            const float3 go = ray * (h * lean / (lean * lean + 0.04)) - n * h * (lean * lean / (lean * lean + 0.04));   // to where the ray meets the sheet; not endless along it
            uv += float2(dot(go, along) / (wide * wide), dot(go, down) / (high * high));
        }
        const float2 span = tile[k].zw - tile[k].xy;
        float4 t = tex.SampleGrad(texSampler, tile[k].xy + saturate(uv) * span, ux * span, uy * span);
        if (any(uv != saturate(uv))) t.a = 0;        // its edges are empty
        if (flat < 0.5) {                            // it seldom reaches a wall there: no straight end, some threads go farther than others
            const float far = 0.07 + 0.16 * Cloud(float2(uv.y * 14 + k * 31, uv.x * 2.5)) + 0.10 * Cloud(float2(uv.y * 47 + k * 7, uv.x * 5));
            const float end = 0.04 + 0.12 * Cloud(float2(uv.x * 14 + k * 13, uv.y * 2.5 + 3));
            t.a *= smoothstep(0, far, min(uv.x, 1 - uv.x)) * smoothstep(0, end, min(uv.y, 1 - uv.y));
        }
        sum.rgb += open * t.a * t.rgb;
        open *= 1 - t.a;
    }
    sum.a = 1 - open;
    sum.rgb /= max(sum.a, 1e-4);
    return sum;
}
POut PSMain(VOut i) {
    float4 t = tex.Sample(texSampler, i.uv);
    if (webbed > 0.5) {
        t = Web(i);
        if (!(flags & 2)) t.rgb *= t.a;              // the game adds the colour alone, its picture being black between the threads
    }
    float4 c = i.col;
    if (flags & 1) c.rgb *= t.rgb;
    if (flags & 2) c.a *= t.a;
    if (flags & 128) c.a *= Puff(i.uv);
    c.a *= share;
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
