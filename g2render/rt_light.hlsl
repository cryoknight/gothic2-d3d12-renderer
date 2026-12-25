// Phase 3: the direct light of sun, moon and lamps (compute), and the picture made of light and textures (full screen).
#include "rt_light.hlsli"
#include "rt_see.hlsli"

// Bounced light by the pixel's own rays, more of them where more would come from. Where one lands: sun or moon, a lamp, and
// after the last bounce the probes, which know all further ones.
float3 Gathered(Surface s, float3 n, uint2 px) {
    Rng still = Seed(px), rng = Seed(px, frame);
    const float2 start = float2(Next(still), Next(still));
    float3 sum = 0;
    [loop] for (uint k = 0; k < (uint)gather; ++k) {
        Surface at = s;
        float3 up = n, part = 1, light = 0;
        float2 u = frac(float2(Turn(start.x, 0.7548777), Turn(start.y, 0.5698403)) + k * float2(0.5, 0.5));   // the first ray evenly over time
        if (s.kind == KIND_LEAF && Next(rng) < 0.3) up = -n;
        [loop] for (uint b = 0; b < (uint)bounces; ++b) {
            float3 x, y;
            Basis(up, x, y);
            const float2 q = DiscAt(u);
            RayDesc r;
            r.Direction = normalize(x * q.x + y * q.y + up * sqrt(max(1 - dot(q, q), 1e-4)));
            r.Origin = Leave(at, r.Direction); r.TMin = 0; r.TMax = 100000;
            const RtFound f = RtTrace(r, 7, alphaRef, false);
            if (f.t < 0) { light += part * SkyFrom(r.Direction); break; }
            float3 own;
            if (!Met(r, f, 4, at, own)) break;
            part *= own;
            light += part * (SkyLamp(at, rng) + LampLight(at, rng, 1));
            if (b + 1 == (uint)bounces) light += part * AroundOf(at);
            up = at.n;
            u = float2(Next(rng), Next(rng));
        }
        sum += min(light, 6);                               // one lucky ray would leave a bright speck
    }
    return sum / gather;
}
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
        if (gather > 0) c += Gathered(s, n, id.xy);
        else c += s.kind == KIND_LEAF ? 0.7 * ProbeLight(s.pos, n) + 0.3 * ProbeLight(s.pos, -n) : ProbeLight(s.pos, n);
    }
    outLight[id.xy] = float4(min(c, 60), s.any);
}

float4 VSScreen(uint id : SV_VertexID) : SV_Position {
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
// rgb is added, what was there (things that shine by themselves) is multiplied with a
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
// What polished metal mirrors: a few fixed directions close together, as it is never quite flat. No chance, as nothing smooths it.
float3 Mirrored(Surface s, float3 dir) {
    static const float2 kAt[4] = {float2(0.5, 0.2), float2(-0.5, -0.2), float2(-0.2, 0.5), float2(0.2, -0.5)};
    float3 x, y, sum = 0;
    Basis(dir, x, y);
    [loop] for (uint k = 0; k < (uint)shineRays; ++k) {
        float3 d = normalize(dir + (x * kAt[k].x + y * kAt[k].y) * 0.07);
        d = normalize(d + s.n * max(0.02 - dot(d, s.n), 0));      // not into the metal itself
        const float4 c = Along(Leave(s, d), d, 3);
        sum += c.a < 0 ? min(pow(max(SkyFrom(d), 0), 1 / 2.2), 1.2) : min(c.rgb, 1.2);
    }
    return sum / shineRays;
}
float4 PSCompose(float4 pos : SV_Position) : SV_Target0 {
    const uint2 px = (uint2)pos.xy;
    const Surface s = Load(px);
    if (!s.any) discard;
    const float4 bump = gBump[px];
    const float3 b = normalize(bump.xyz * 2 - 1), has = gLight[px].rgb;
    const float3 light = pow(max((bump.a > 0.5 ? OnBump(s, has, b) : has) + ambient + (s.room ? 0 : Seeping(s.pos, bump.a > 0.5 ? b : s.n)), 0), 1 / 2.2);
    float3 c = gAlbedo[px].rgb * light;
    if (s.metal > 0 && shineRays > 0) {   // the picture's own shading stays to be seen in what it mirrors
        const float3 v = -normalize(RayDir(pos.xy)), n = normalize(bump.a > 0.5 ? s.n + 0.5 * b : s.n), own = gAlbedo[px].rgb;
        const float3 tint = lerp(1, own / max(max(own.r, max(own.g, own.b)), 0.05), 0.6) * saturate(0.35 + 1.2 * Lum(own));
        c = lerp(c, Mirrored(s, reflect(-v, n)) * tint, s.metal * (0.5 + 0.4 * pow(1 - saturate(dot(n, v)), 4)));
    }
    if (s.shine > 0) {   // as vobs.hlsl
        const float3 v = -normalize(RayDir(pos.xy));
        const float up = reflect(-v, s.n).y;
        const float3 env = lerp(fogColor.rgb * 0.25, fogColor.rgb * 1.2 + 0.1, smoothstep(-0.3, 0.6, up)) * saturate(0.2 + dot(light, 0.4));
        c = lerp(c, env, saturate(s.shine * (0.3 + 0.6 * pow(1 - saturate(dot(s.n, v)), 4))));
    }
    const float f = fogColor.a > 0 ? saturate((fogRange.y - s.z) / max(fogRange.y - fogRange.x, 1e-4)) : 1;
    return float4(c * f + fogColor.rgb * (s.room ? roomFog : 1) * (1 - f), f);
}
