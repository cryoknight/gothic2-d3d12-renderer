// g2render vob shader (Phase 1C): static-mesh vobs with Classic lighting, as D3D7 fixed function lights them for the
// engine: per vertex, colour = saturate(ambient + sum(light diffuse * max(0, N.L) * attenuation)), material diffuse =
// ambient = 1, emissive 0; texture MODULATE. Row-vector convention: clip = pos * world * viewProj.
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    float4 viewZ;        // column 2 of the view matrix
    float4 fogColor;     // rgb; a > 0: linear fog on
    float2 fogRange;
    uint alphaTest;      // 1: discard texels with alpha below info.z
    uint unused;
};
struct Light {
    float4 colorType;    // rgb diffuse, w: 1 point, 2 spot (lit as a point), 3 directional
    float4 posRange;     // world position, range
    float4 dir;          // world direction the light travels (directional)
    float4 att;          // 1 / (x + y d + z d^2)
};
cbuffer Instance : register(b1) {
    row_major float4x4 world;   // object -> world
    uint4 info;                 // x ambient (D3DCOLOR), y light count, z alpha reference (0 = 128)
    Light lights[8];
};
Texture2D tex : register(t0);
SamplerState texSampler : register(s0);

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
};
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
};

VOut VSMain(VIn i) {
    VOut o;
    const float4 wp = mul(float4(i.pos, 1), world);
    const float3 n = normalize(mul(i.nrm, (float3x3)world));
    const uint a = info.x;
    float3 c = float3((a >> 16) & 255, (a >> 8) & 255, a & 255) / 255.0;
    const uint count = min(info.y, 8u);
    for (uint k = 0; k < count; ++k) {
        const Light l = lights[k];
        float3 toLight;
        float att = 1;
        if ((uint)l.colorType.w == 3) {
            toLight = -l.dir.xyz;
        } else {
            const float3 v = l.posRange.xyz - wp.xyz;
            const float d = length(v);
            if (d > l.posRange.w) continue;
            toLight = v;
            const float den = l.att.x + l.att.y * d + l.att.z * d * d;
            att = den > 0 ? 1 / den : 1;
        }
        c += l.colorType.rgb * max(0, dot(n, normalize(toLight))) * att;
    }
    o.light = saturate(c);
    o.pos = mul(wp, viewProj);
    o.uv = i.uv;
    o.viewZ = dot(wp, viewZ);
    return o;
}

POut PSMain(VOut i) {
    const float4 t = tex.Sample(texSampler, i.uv);
    if (alphaTest != 0 && t.a * 255.0 < (info.z != 0 ? (float)info.z : 128.0) - 0.5) discard;
    float3 c = t.rgb * i.light;
    if (fogColor.a > 0) {
        const float f = saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4));
        c = lerp(fogColor.rgb, c, f);
    }
    POut o;
    o.color = float4(c, 1);
    o.depth = i.pos.z;
    return o;
}
