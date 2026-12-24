// Phase 1F post pass: HDR scene (R16G16B16A16F) -> shared colour target (R8G8B8A8), filmic tone curve.
#include "tonemap.h"
cbuffer Post : register(b0) { uint look; float exposure; float glowStrength; uint water; float2 outSize; };
Texture2D<float4> scene : register(t0);
Texture2D<float4> glow : register(t1);   // Phase 1H: light around bright effects, half size
Texture2D<float> sceneZ : register(t2);
Texture2D<float4> drawnScene : register(t3);   // before upscaling: only its alpha tells where nothing was drawn
Texture2D<float> waterZ : register(t4);        // the depth with the water's surface, when there is water
SamplerState lin : register(s0);
struct Out { float4 colour : SV_Target0; float depth : SV_Target1; };

float4 VSMain(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
Out PSMain(float4 pos : SV_Position) {
    float2 size;                          // the scene may be smaller than the output (Phase 2)
    scene.GetDimensions(size.x, size.y);
    const float2 uv = pos.xy / outSize;
    const int3 at = int3(uv * size, 0);
    const float4 s = all(size == outSize) ? scene.Load(at) : scene.SampleLevel(lin, uv, 0);
    float3 x = s.rgb;
    if (glowStrength > 0) x += glow.SampleLevel(lin, uv, 0).rgb * glowStrength;
    x *= exposure;
    float3 o;
    if (look & 1) o = float3(TonemapChannel(x.r), TonemapChannel(x.g), TonemapChannel(x.b));
    else o = saturate(x);
    Out r;
    float2 drawn;                         // the depth keeps the drawn size when an upscaler has made the picture larger
    sceneZ.GetDimensions(drawn.x, drawn.y);
    r.depth = sceneZ.Load(int3(uv * drawn, 0));
    if (water) r.depth = min(r.depth, waterZ.Load(int3(uv * drawn, 0)));
    r.colour = float4(o, drawnScene.Load(int3(uv * drawn, 0)).a);
    return r;
}
// An item of the inventory, drawn kFine times as large (premultiplied, nothing around it), averaged. outSize: its cell's corner.
static const int kFine = 4;
float4 PSAverage(float4 pos : SV_Position) : SV_Target {
    const int2 at = int2(pos.xy - outSize) * kFine;
    float4 sum = 0;
    for (int y = 0; y < kFine; ++y)
        for (int x = 0; x < kFine; ++x) sum += scene.Load(int3(at + int2(x, y), 0));
    return sum / (kFine * kFine);
}
