// Phase 3: the ray-traced light for things drawn after the picture is lit: water, glass, fading objects, smoke, spray.
// Shader model 6.5; root parameters: RtDrawParams (rt_scene.h). No chance in here: nothing smooths these afterwards.
#define RT_SPACE space7
// a constant buffer's names are the whole file's, also in a namespace
#define cam rt_cam
#define skyOn rt_skyOn
#define depthToZ rt_depthToZ
#define sunDir rt_sunDir
#define moonDir rt_moonDir
#define fogColor rt_fogColor
#define fogRange rt_fogRange
namespace rt {
#include "rt_light.hlsli"

// What a texture is multiplied with
float3 Shown(float3 light) { return pow(max(light + ambient, 0), 1 / 2.2); }
Surface At(float3 pos, float3 n, float z) {
    Surface s = (Surface)0;
    s.pos = pos; s.n = n; s.z = z; s.kind = KIND_SOLID; s.any = true;
    return s;
}
// 1 where the sun (or the moon) is seen
float Seen(Surface s, float3 dir, float3 color) { return Lum(color) > 1e-4 && dir.y > -0.05 && !Blocked(Leave(s, dir), dir, 1e6, 7) ? 1 : 0; }
// The light of the lamps around: those that matter, each with its shadow
float3 LampsOn(Surface s, bool allSides, uint most = 6) {   // most: rays at the most, the rest without
    const uint list = LampsAt(s.pos);
    float3 sum = 0;
    uint rays = 0;
    for (uint i = 0; i < (list & 255); ++i) {
        const uint at = LampIndex(list, i);
        const Lamp l = LampAt(at);
        float w;
        float3 c = LampFrom(s, at, w);
        if (allSides) { c = 0.35 * l.color * Falloff(length(l.pos - s.pos), l.range); w = Lum(c); }
        if (w < 0.004) continue;
        if (rays < most && ++rays && !LampSeen(s, l.pos, 0)) continue;
        sum += c;
    }
    return sum;
}
float3 LightOn(float3 pos, float3 n, float z) {
    const Surface s = At(pos, n, z);
    float3 c = ProbeLight(pos, n) + LampsOn(s, false);
    const float sun = saturate(dot(n, sunDir)), moon = saturate(dot(n, moonDir));
    if (sun > 0) c += sunCol * sun * Seen(s, sunDir, sunCol);
    if (moon > 0) c += moonCol * moon * Seen(s, moonDir, moonCol);
    return c;
}
// Smoke, dust and drops take light from all sides
float3 LightIn(float3 pos, float z) {
    const Surface s = At(pos, float3(0, 1, 0), z);
    float3 c = 0.6 * ProbeLight(pos, float3(0, 1, 0)) + 0.4 * ProbeLight(pos, float3(0, -1, 0)) + LampsOn(s, true);
    return c + 0.35 * (sunCol * Seen(s, sunDir, sunCol) + moonCol * Seen(s, moonDir, moonCol));
}
// What is seen along a ray, as the picture shows it; a: how far (negative: the sky)
float4 Along(float3 from, float3 dir) {
    RayDesc r;
    r.Origin = from; r.Direction = dir; r.TMin = 0; r.TMax = 60000;
    const RtFound f = RtTrace(r, 7, alphaRef, false);
    if (f.t < 0) return float4(0, 0, 0, -1);
    const RtGeometry g = rtGeometry[f.geometry];
    const uint3 tri = RtTriangle(g, f.prim);
    float3 n = RtFacing(g, tri, f);
    if (dot(n, dir) > 0) n = -n;
    const float3 at = from + dir * f.t, texel = rtTex[NonUniformResourceIndex(g.tex)].SampleLevel(rtWrap, RtUv(g, tri, f.bary), clamp(log2(max(f.t, 1) / 300), 0, 5) + 1).rgb;
    const Surface s = At(at, n, f.t);
    float3 c = ProbeLight(at, n) + LampsOn(s, false, 0);   // in a wavy mirror nobody misses a lamp's shadow
    const float sun = saturate(dot(n, sunDir));
    if (sun > 0) c += sunCol * sun * Seen(s, sunDir, sunCol);
    return float4(texel * Shown(c), f.t);
}
}  // namespace rt
#undef cam
#undef skyOn
#undef depthToZ
#undef sunDir
#undef moonDir
#undef fogColor
#undef fogRange
