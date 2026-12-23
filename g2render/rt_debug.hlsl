// Tests: one ray through the centre of each pixel. The direction has a view-space z of 1, so t is the hit's view-space z.
cbuffer C : register(b0) { float3 cam; uint n; float3 dirX; float alphaRef; float3 dirY; float pad0; float3 dir0; float pad1; };
#include "rt_common.hlsli"
RWByteAddressBuffer hits : register(u0);
[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    if (id.x >= n || id.y >= n) return;
    const float2 ndc = float2(id.x + 0.5, -(id.y + 0.5)) / n * 2 + float2(-1, 1);
    RayDesc r;
    r.Origin = cam; r.Direction = dir0 + ndc.x * dirX + ndc.y * dirY; r.TMin = 0; r.TMax = 1e6;
    const RtFound f = RtTrace(r, 0xFF, alphaRef, false);
    hits.Store4((id.y * n + id.x) * 16, uint4(asuint(f.t), f.mask, f.geometry, f.prim));
}
