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
    uint4 alpha;         // x: alpha-test reference 0..255 (texels below it are cut), 0 = 128; y: time (s, float bits); z: trees in the table
};
#include "wind.hlsli"
// Phase 1E: the trees built into the level mesh (WorldTree): minY, maxY, wind, phase; entry 0 stays still
StructuredBuffer<float4> trees : register(t2);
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
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
};

VOut VSMain(VIn i) {
    VOut o;
    float4 p = float4(i.pos, 1);
    if (i.tree != 0 && i.tree < alpha.z) {
        const float4 t = trees[i.tree];
        p.xyz += WindBend(i.pos.y, t.x, t.y, t.z, t.w, asfloat(alpha.y));
    }
    o.pos = mul(p, viewProj);
    o.uv = i.uv;
    o.lmuv = i.lmuv;
    uint level = (uint)round(max(i.col.r, max(i.col.g, i.col.b)) * 255.0);
    uint k = (hasLightmap != 0 ? 256 : 0) + level;
    uint e = lut[k >> 2][k & 3];
    o.light = (e >> 24) != 0 ? float3((e >> 16) & 255, (e >> 8) & 255, e & 255) / 255.0 : i.col.rgb;
    o.viewZ = dot(p, viewZ);
    return o;
}

POut PSMain(VOut i) {
    float4 t = tex.Sample(texSampler, i.uv);
    if (alphaTest != 0 && t.a * 255.0 < (alpha.x != 0 ? (float)alpha.x : 128.0) - 0.5) discard;
    float3 c;
    if (hasLightmap != 0) {   // two stages, each sampling the material texture or the lightmap (FramePacket::texSrc)
        float3 lm = lightmap.Sample(lmSampler, i.lmuv).rgb;
        uint s0 = srcs.z != 0 ? srcs.z : 1, s1 = srcs.w != 0 ? srcs.w : 2;
        c = StageOp(ops.z, s0 == 2 ? lm : t.rgb, i.light);
        c = StageOp(ops.w, s1 == 2 ? lm : t.rgb, c);
    } else {
        c = StageOp(ops.x, t.rgb, i.light);
    }
    if (fogColor.a > 0) {
        float f = saturate((fogRange.y - i.viewZ) / max(fogRange.y - fogRange.x, 1e-4));
        c = lerp(fogColor.rgb, c, f);
    }
    POut o;
    o.color = float4(c, 1);
    o.depth = i.pos.z;
    return o;
}
