// Phase 3: looks around from every probe of one grid (CSProbeRays) and folds the result into the grid (CSProbeLight, CSProbeSight).
#include "rt_light.hlsli"

float3 Turn(float4 q, float3 v) { return v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
float3 RayOf(uint i) {   // spread evenly over the sphere, the whole set turned anew each time
    const float y = 1 - (2 * i + 1) / (float)kProbeRays, r = sqrt(saturate(1 - y * y)), a = i * 2.39996323;
    return Turn(probeTurn, float3(r * cos(a), y, r * sin(a)));
}
uint RowOf(int3 i) { return (uint)(i.x + kProbes.x * (i.y + kProbes.y * i.z)); }
int3 CellOf(int3 i) { const int3 first = probeNext.xyz; return first + Wrap(i - Wrap(first)); }

[numthreads(8, 8, 1)]
void CSProbeRays(uint3 id : SV_DispatchThreadID) {
    const int3 i = int3(id.y % kProbes.x, id.y / kProbes.x % kProbes.y, id.y / (kProbes.x * kProbes.y));
    if (id.x >= kProbeRays || i.z >= kProbes.z) return;
    RayDesc r;
    r.Origin = ProbeAt(CellOf(i), probeStep[probeLevel]);
    r.Direction = RayOf(id.x);
    r.TMin = 0; r.TMax = 100000;
    const RtFound f = RtTrace(r, 7, alphaRef, false);
    if (f.t < 0) { outRays[id.xy] = float4(SkyFrom(r.Direction), r.TMax); return; }
    const RtGeometry g = rtGeometry[f.geometry];
    const uint3 tri = RtTriangle(g, f.prim);
    float3 n = RtFacing(g, tri, f);
    const bool behind = dot(n, r.Direction) > 0;
    if (behind && f.mask == 1 && !(g.flags & 1)) { outRays[id.xy] = float4(0, 0, 0, -f.t); return; }   // the game does not show this side
    Surface s = (Surface)0;
    s.pos = r.Origin + r.Direction * f.t;
    s.n = behind ? -n : n;
    s.kind = KIND_SOLID;
    s.any = true;
    s.z = 100;
    const float3 texel = rtTex[NonUniformResourceIndex(g.tex)].SampleLevel(rtWrap, RtUv(g, tri, f.bary), 5).rgb;
    const float3 own = min(pow(texel, 1.8), 0.85);
    Rng rng = Seed(id.xy + uint2(probeLevel * 977, 0), frame);
    const float3 light = SkyLamp(s, rng) + LampLight(s, rng) + ProbeLight(s.pos, s.n);
    outRays[id.xy] = float4(min(own * light, 20), f.t);
}

groupshared float4 gsRays[kProbeRays];
// The direction a texel of a tile stands for; the border repeats the texels across the edge
float3 TexelDir(uint2 t, int inner) {
    int2 p = (int2)t - 1;
    if (p.x < 0 || p.x >= inner) { p.x = p.x < 0 ? 0 : inner - 1; p.y = inner - 1 - p.y; }
    if (p.y < 0 || p.y >= inner) { p.y = p.y < 0 ? 0 : inner - 1; p.x = inner - 1 - p.x; }
    return OctDir((p + 0.5) / inner * 2 - 1);
}
bool Known(int3 cell) { return probeOld.w && all(cell >= probeOld.xyz) && all(cell < probeOld.xyz + kProbes); }
int3 IndexOf(uint3 group) { return int3(group.x % kProbes.x, group.x / kProbes.x, group.y); }

[numthreads(8, 8, 1)]
void CSProbeLight(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint n : SV_GroupIndex) {
    const int3 i = IndexOf(group);
    const uint row = RowOf(i);
    for (uint k = n; k < kProbeRays; k += 64) gsRays[k] = probeRays[uint2(k, row)];
    GroupMemoryBarrierWithGroupSync();
    const float3 d = TexelDir(t.xy, 6);
    float3 sum = 0;
    float all = 0, behind = 0;
    for (uint r = 0; r < kProbeRays; ++r) {
        if (gsRays[r].a < 0) { ++behind; continue; }
        const float w = max(dot(d, RayOf(r)), 0);
        sum += gsRays[r].rgb * w;
        all += w;
    }
    const uint2 px = uint2(group.x * 8, (group.y + probeLevel * kProbes.z) * 8) + t.xy;
    const float4 was = outProbeLight[px];
    const float known = Known(CellOf(i)) ? probeSight[uint2(group.x * 16, (group.y + probeLevel * kProbes.z) * 16)].z : 0;
    const float open = behind < 0.25 * kProbeRays ? 1 : 0;
    const float3 now = all > 0 ? sum / all : 0;
    const float keep = min(known / (known + 1), 0.95);
    outProbeLight[px] = float4(lerp(now, was.rgb, keep), known > 0 ? lerp(open, was.a, keep) : open);
}
[numthreads(16, 16, 1)]
void CSProbeSight(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint n : SV_GroupIndex) {
    const int3 i = IndexOf(group);
    if (n < kProbeRays) gsRays[n] = probeRays[uint2(n, RowOf(i))];
    GroupMemoryBarrierWithGroupSync();
    const float3 d = TexelDir(t.xy, 14);
    float2 sum = 0;
    float all = 0;
    for (uint r = 0; r < kProbeRays; ++r) {
        const float w = pow(max(dot(d, RayOf(r)), 0), 40), a = gsRays[r].a,
                    far = min((a < 0 ? -0.2 * a : a) / probeStep[probeLevel], 1.75);   // a wall seen from behind counts as close
        sum += float2(far, far * far) * w;
        all += w;
    }
    const uint2 px = uint2(group.x * 16, (group.y + probeLevel * kProbes.z) * 16) + t.xy;
    const float4 was = outProbeSight[px];
    const float known = Known(CellOf(i)) ? was.z : 0;
    const float2 now = sum / max(all, 1e-6);
    outProbeSight[px] = float4(lerp(now, was.xy, min(known / (known + 1), 0.95)), min(known + 1, 100), 0);
}
