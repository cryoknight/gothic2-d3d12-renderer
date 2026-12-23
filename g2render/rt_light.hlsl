// Phase 3: the direct light of sun, moon and lamps (compute), and the picture made of light and textures (full screen).
#include "rt_light.hlsli"

[numthreads(8, 8, 1)]
void CSDirect(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const Surface s = Load(id.xy);
    float3 c = 0;
    if (s.any) {
        Rng rng = Seed(id.xy, frame);
        c = SkyLamp(s, rng);
        c += 0.5 * (LampLight(s, rng) + LampLight(s, rng));
        const float3 n = s.kind == KIND_GRASS ? float3(0, 1, 0) : s.n;
        c += s.kind == KIND_LEAF ? 0.7 * ProbeLight(s.pos, n) + 0.3 * ProbeLight(s.pos, -n) : ProbeLight(s.pos, n);
    }
    outLight[id.xy] = float4(min(c, 60), 1);
}

float4 VSScreen(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
// rgb is added, what was there (things that shine by themselves) is multiplied with a
float4 PSCompose(float4 pos : SV_Position) : SV_Target0 {
    const uint2 px = (uint2)pos.xy;
    const Surface s = Load(px);
    if (!s.any) discard;
    const float3 light = pow(max(gLight[px].rgb + ambient, 0), 1 / 2.2);
    float3 c = gAlbedo[px].rgb * light;
    if (s.shine > 0) {   // as vobs.hlsl
        const float3 v = -normalize(RayDir(pos.xy));
        const float up = reflect(-v, s.n).y;
        const float3 env = lerp(fogColor.rgb * 0.25, fogColor.rgb * 1.2 + 0.1, smoothstep(-0.3, 0.6, up)) * saturate(0.2 + dot(light, 0.4));
        c = lerp(c, env, saturate(s.shine * (0.3 + 0.6 * pow(1 - saturate(dot(s.n, v)), 4))));
    }
    const float f = fogColor.a > 0 ? saturate((fogRange.y - s.z) / max(fogRange.y - fogRange.x, 1e-4)) : 1;
    return float4(c * f + fogColor.rgb * (s.room ? roomFog : 1) * (1 - f), f);
}
