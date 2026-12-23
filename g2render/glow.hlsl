// Phase 1H: light around bright effects. The glow target is halved five times, then added back up, each step blurred.
cbuffer Glow : register(b0) { float2 texel; float weight; float pad; };   // texel: of the source
Texture2D<float4> src : register(t0);
SamplerState lin : register(s0);

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD) : SV_Position {
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float3 At(float2 uv, float x, float y) { return src.SampleLevel(lin, uv + float2(x, y) * texel, 0).rgb; }

float4 PSDown(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target {   // 13 taps: small lights do not shimmer
    float3 c = At(uv, 0, 0) * 0.125;
    c += (At(uv, -1, -1) + At(uv, 1, -1) + At(uv, -1, 1) + At(uv, 1, 1)) * 0.125;
    c += (At(uv, -2, 0) + At(uv, 2, 0) + At(uv, 0, -2) + At(uv, 0, 2)) * 0.0625;
    c += (At(uv, -2, -2) + At(uv, 2, -2) + At(uv, -2, 2) + At(uv, 2, 2)) * 0.03125;
    return float4(c, 1);
}
float4 PSUp(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target {     // 3x3 tent
    float3 c = At(uv, 0, 0) * 4;
    c += (At(uv, -1, 0) + At(uv, 1, 0) + At(uv, 0, -1) + At(uv, 0, 1)) * 2;
    c += At(uv, -1, -1) + At(uv, 1, -1) + At(uv, -1, 1) + At(uv, 1, 1);
    return float4(c / 16 * weight, 1);
}
