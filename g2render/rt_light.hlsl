// Phase 3: the direct light of sun, moon and lamps (compute), and the picture made of light and textures (full screen).
#include "rt_light.hlsli"

[numthreads(8, 8, 1)]
void CSDirect(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const Surface s = Load(id.xy);
    float3 c = 0;
    if (s.any) {
        Rng rng = Seed(id.xy);
        c = SkyLamp(s, rng);
        c += LampLight(s, rng);
        const float3 n = s.kind == KIND_GRASS ? float3(0, 1, 0) : s.n;
        c += s.kind == KIND_LEAF ? 0.7 * ProbeLight(s.pos, n) + 0.3 * ProbeLight(s.pos, -n) : ProbeLight(s.pos, n);
    }
    outLight[id.xy] = float4(min(c, 60), s.any);
}

float4 VSScreen(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
// rgb is added, what was there (things that shine by themselves) is multiplied with a
Texture2D<float4> gBump : register(t7, space3);   // gbuffer.hlsli
// How much of a light arrives: never more than all; where the plain surface faces away from it, little can be said.
float Arrives(float has, float plain, float bump) { return saturate(has / (max(plain, 0.5 * bump) + 0.03)); }
// The light a bump takes, from the light its plain surface has (smoothed, with its shadows): as much more or less as lamps,
// sun, moon and the light around would give it. What the lamps can explain is theirs: indoors the sun is out there too.
float3 OnBump(Surface s, float3 has, float3 b) {
    float3 lamp = 0, lampBump = 0;
    const uint list = LampsAt(s.pos), count = list & 255;
    for (uint i = 0; i < count; ++i) {
        const Lamp l = LampAt(LampIndex(list, i));
        const float3 to = l.pos - s.pos;
        const float d = length(to);
        if (d >= l.range) continue;
        const float3 c = l.color * Falloff(d, l.range) / max(d, 1e-3);
        lamp += c * max(dot(s.n, to), 0); lampBump += c * max(dot(b, to), 0);
    }
    const float3 sky = sunCol * max(dot(s.n, sunDir), 0) + moonCol * max(dot(s.n, moonDir), 0), skyBump = sunCol * max(dot(b, sunDir), 0) + moonCol * max(dot(b, moonDir), 0);
    const float3 around = ProbeLight(s.pos, s.n), aroundBump = ProbeLight(s.pos, b);
    const float direct = max(Lum(has - around), 0), byLamp = Lum(lamp);
    const float3 more = (lampBump - lamp) * Arrives(direct, byLamp, Lum(lampBump)) + (skyBump - sky) * Arrives(max(direct - byLamp - 0.02, 0), Lum(sky), Lum(skyBump));
    return max(has + more + aroundBump - around, has * 0.25);
}
float4 PSCompose(float4 pos : SV_Position) : SV_Target0 {
    const uint2 px = (uint2)pos.xy;
    const Surface s = Load(px);
    if (!s.any) discard;
    const float4 bump = gBump[px];
    const float3 b = normalize(bump.xyz * 2 - 1), has = gLight[px].rgb;
    const float3 light = pow(max((bump.a > 0 ? OnBump(s, has, b) : has) + ambient, 0), 1 / 2.2);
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
