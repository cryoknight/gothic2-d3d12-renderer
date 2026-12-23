// Phase 1F post pass: HDR scene (R16G16B16A16F) -> shared colour target (R8G8B8A8), filmic tone curve.
#include "tonemap.h"
cbuffer Post : register(b0) { uint look; float exposure; float glowStrength; uint pad; };
Texture2D<float4> scene : register(t0);
Texture2D<float4> glow : register(t1);   // Phase 1H: light around bright effects, half size
SamplerState lin : register(s0);

float4 VSMain(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 PSMain(float4 pos : SV_Position) : SV_Target {
    const float4 s = scene.Load(int3(pos.xy, 0));
    float3 x = s.rgb;
    if (glowStrength > 0) {
        float2 size;
        scene.GetDimensions(size.x, size.y);
        x += glow.SampleLevel(lin, pos.xy / size, 0).rgb * glowStrength;
    }
    x *= exposure;
    float3 o;
    if (look & 1) o = float3(TonemapChannel(x.r), TonemapChannel(x.g), TonemapChannel(x.b));
    else o = saturate(x);
    return float4(o, s.a);
}
