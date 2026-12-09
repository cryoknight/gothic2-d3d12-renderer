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
};
struct VOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float2 lmuv : TEXCOORD1;
    float4 col : COLOR;
    float viewZ : TEXCOORD2;
};
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
};

VOut VSMain(VIn i) {
    VOut o;
    float4 p = float4(i.pos, 1);
    o.pos = mul(p, viewProj);
    o.uv = i.uv;
    o.lmuv = i.lmuv;
    o.col = i.col;
    o.viewZ = dot(p, viewZ);
    return o;
}

POut PSMain(VOut i) {
    float4 t = tex.Sample(texSampler, i.uv);
    if (alphaTest != 0 && t.a < 0.5) discard;
    float3 c = t.rgb * i.col.rgb;
    if (hasLightmap != 0) c *= lightmap.Sample(lmSampler, i.lmuv).rgb;
    if (fogColor.a > 0) {
        float f = saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4));
        c = lerp(fogColor.rgb, c, f);
    }
    POut o;
    o.color = float4(c, 1);
    o.depth = i.pos.z;
    return o;
}
