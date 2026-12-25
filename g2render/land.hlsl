// The natural ground, rounded: the level's own triangles divided on the graphics card, as shape.hlsl does with objects. The curves come
// from land.cpp; both triangles at an edge have the same ones, and what is made of them here depends on the edge alone, so nothing opens.
#include "world.hlsl"
ByteAddressBuffer land : register(t8);   // LandTri, 96 bytes: c at 0, near_ at 72, nrm at 84
struct Bend {
    float edge[3] : SV_TessFactor;
    float inside : SV_InsideTessFactor;
    float3 at[6] : BEND;
};
// How much of the far shape is there: none near the camera (feet stand on the game's own ground), all of it from 45 m on
// By the edge's nearest point: a long edge can pass under one's feet with both ends far away. Its ends in a fixed order, so that both triangles get the same.
float Far(float3 a, float3 b) {
    if (a.x > b.x || (a.x == b.x && a.z > b.z)) { const float3 c = a; a = b; b = c; }
    const float3 d = b - a, p = landEye.xyz - a;
    return smoothstep(1200, 4500, length(p - d * saturate(dot(p, d) / max(dot(d, d), 1e-6))));
}
float Near(float3 p) { return landEye.w * (1 - smoothstep(11000, 15000, length(p - landEye.xyz))); }   // land.h kLandRounded: beyond it the triangles are drawn plain
float3 Limited(float3 c, float most) { return c * min(1, most / max(length(c), 1e-6)); }
Bend Bent(InputPatch<VOut, 3> v, uint id : SV_PrimitiveID) {
    Bend o;
    const float zoom = length(float3(viewProj[0][1], viewProj[1][1], viewProj[2][1])) * motionViewport.w * 0.5;
    float f[3];
    [unroll] for (uint e = 0; e < 3; ++e) {
        const uint k = (e + 1) % 3;
        const float far_ = Far(v[e].wpos, v[k].wpos);
        const float near_ = asfloat(land.Load(id * 96 + 72 + e * 4));
        o.at[e * 2] = Limited(asfloat(land.Load3(id * 96 + e * 24)), lerp(near_, 60, far_)) * Near(v[e].wpos);
        o.at[e * 2 + 1] = Limited(asfloat(land.Load3(id * 96 + e * 24 + 12)), lerp(near_, 60, far_)) * Near(v[k].wpos);
        // pieces so many that none is half a pixel off the curve
        f[e] = clamp(sqrt(max(length(o.at[e * 2]), length(o.at[e * 2 + 1])) * 0.75 * zoom / max(min(v[e].pos.w, v[k].pos.w), 1) * 2), 1, 12);
    }
    o.edge[0] = f[1]; o.edge[1] = f[2]; o.edge[2] = f[0];
    o.inside = max(f[0], max(f[1], f[2]));
    return o;
}
[domain("tri")] [partitioning("fractional_odd")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("Bent")]
VOut HSMain(InputPatch<VOut, 3> v, uint i : SV_OutputControlPointID, uint id : SV_PrimitiveID) {
    VOut o = v[i];
    const uint n = land.Load(id * 96 + 84 + i * 4);
    if (n != 0) o.nrm = normalize(lerp(normalize(o.nrm), normalize(float3(n & 1023, (n >> 10) & 1023, (n >> 20) & 1023) / 1023.0 * 2 - 1), Near(o.wpos)));
    return o;
}
[domain("tri")]
VOut DSMain(Bend b, float3 u : SV_DomainLocation, const OutputPatch<VOut, 3> v) {
    VOut o;
#define MIX(what) (v[0].what * u.x + v[1].what * u.y + v[2].what * u.z)
    const float3 d = 3 * u.x * u.y * (b.at[0] * u.x + b.at[1] * u.y) + 3 * u.y * u.z * (b.at[2] * u.y + b.at[3] * u.z) +
                     3 * u.z * u.x * (b.at[4] * u.z + b.at[5] * u.x) + 1.5 * u.x * u.y * u.z * (b.at[0] + b.at[1] + b.at[2] + b.at[3] + b.at[4] + b.at[5]);
    o.pos = MIX(pos) + mul(float4(d, 0), viewProj);
    o.prevClip = MIX(prevClip) + mul(float4(d, 0), prevViewProj);
    o.uv = MIX(uv); o.lmuv = MIX(lmuv); o.light = MIX(light);
    o.viewZ = MIX(viewZ) + dot(d, viewZ.xyz);
    o.wpos = MIX(wpos) + d;
    o.nrm = MIX(nrm);
    o.hd = v[0].hd;
#ifdef GBUFFER
    o.tint = MIX(tint);
    o.kind = v[0].kind;
    const float n = length(o.nrm);
    o.bent = n > 1e-6 ? max(0, -dot(d, o.nrm) / n) : length(d);   // rays meet the original: only what lies under it has to start farther out
#endif
    return o;
}
