// Phase 4D: triangles whose edges are bent (shape.h), divided as finely as that takes on the screen. Each edge is a curve with
// two control points; both triangles at an edge get the same, so they stay together. Used with every object and character.
#ifdef SKIN
#include "models.hlsl"
#else
#include "vobs.hlsl"
#endif
// GIVEN: per triangle 6 x 3 floats in its own frame (ToFrame); else its soft edges; SKIN: SkinTri
ByteAddressBuffer bends : register(t8);
struct Bend {
    float edge[3] : SV_TessFactor;
    float inside : SV_InsideTessFactor;
    float3 at[6] : BEND;                  // edges 0-1, 1-2, 2-0: how far the points at 1/3 and 2/3 move, world
};
float3 PlaceOf(VOut v) { return camera.xyz - v.toEye; }
#ifdef SKIN
float3 RimOf(uint id, uint k) {
    const uint2 r = bends.Load2(id * 52 + 4 + k * 8);
    const float3 d = float3((int)(r.x << 16) >> 16, (int)r.x >> 16, (int)(r.y << 16) >> 16) / 256.0;
    return any(d != 0) ? mul(NodeXform(r.y >> 16, d, 0) * (shape.y > 0 ? shape.y : 1), (float3x3)world) : 0;
}
#endif
Bend Bent(InputPatch<VOut, 3> v, uint id : SV_PrimitiveID) {
    Bend o;
    const float share = ((alphaTest >> 3) & 31) / 31.0;
    const float3 p[3] = {PlaceOf(v[0]), PlaceOf(v[1]), PlaceOf(v[2])};
#ifdef GIVEN
    const float3 a = p[1] - p[0], n0 = cross(a, p[2] - p[0]);
    const float size = length(a), area = length(n0);
    const float3 n = area > 1e-9 ? n0 / area * size : 0, b = size > 1e-6 ? cross(n, a) / size : 0;
#else
#ifdef SKIN
    const uint soft = bends.Load(id * 52);
#else
    const uint soft = bends.Load(id * 4);
#endif
#endif
    const float zoom = length(float3(viewProj[0][1], viewProj[1][1], viewProj[2][1])) * motionViewport.w * 0.5;
    float f[3];
    [unroll] for (uint e = 0; e < 3; ++e) {
        const uint k = (e + 1) % 3;
        float3 c0, c1;
#ifdef GIVEN
        const float3 l0 = asfloat(bends.Load3(id * 72 + e * 24)), l1 = asfloat(bends.Load3(id * 72 + e * 24 + 12));
        c0 = a * l0.x + b * l0.y + n * l0.z;
        c1 = a * l1.x + b * l1.y + n * l1.z;
#else
        const float3 along = p[k] - p[e];
        const float most = length(along) * 0.2;
        c0 = v[e].nrm * (-dot(along, v[e].nrm) / 3);
        c1 = v[k].nrm * (dot(along, v[k].nrm) / 3);
        c0 *= min(1, most / max(length(c0), 1e-6)); c1 *= min(1, most / max(length(c1), 1e-6));
        if ((soft >> e & 1) == 0) c0 = c1 = 0;
#ifdef SKIN
        if ((soft >> e & 1) == 0) { c0 = RimOf(id, e * 2); c1 = RimOf(id, e * 2 + 1); }
#endif
#endif
        c0 *= share; c1 *= share;
        o.at[e * 2] = c0; o.at[e * 2 + 1] = c1;
        // pieces so many that none is a quarter of a pixel off the curve
        f[e] = clamp(sqrt(max(length(c0), length(c1)) * 0.75 * zoom / max(min(v[e].pos.w, v[k].pos.w), 1) * 4), 1, 12);
    }
    o.edge[0] = f[1]; o.edge[1] = f[2]; o.edge[2] = f[0];   // the edge across from each corner
    o.inside = max(f[0], max(f[1], f[2]));
    return o;
}
[domain("tri")] [partitioning("fractional_odd")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("Bent")]
VOut HSMain(InputPatch<VOut, 3> v, uint i : SV_OutputControlPointID) { return v[i]; }

[domain("tri")]
VOut DSMain(Bend b, float3 u : SV_DomainLocation, const OutputPatch<VOut, 3> v) {
    VOut o;
#define MIX(what) (v[0].what * u.x + v[1].what * u.y + v[2].what * u.z)
    const float3 d = 3 * u.x * u.y * (b.at[0] * u.x + b.at[1] * u.y) + 3 * u.y * u.z * (b.at[2] * u.y + b.at[3] * u.z) +
                     3 * u.z * u.x * (b.at[4] * u.z + b.at[5] * u.x) + 1.5 * u.x * u.y * u.z * (b.at[0] + b.at[1] + b.at[2] + b.at[3] + b.at[4] + b.at[5]);
    o.pos = MIX(pos) + mul(float4(d, 0), viewProj);
    o.prevClip = MIX(prevClip) + mul(float4(d, 0), prevViewProj);
    o.uv = MIX(uv); o.light = MIX(light); o.back = MIX(back);
    o.nrm = MIX(nrm);
    o.toEye = MIX(toEye) - d;
    o.viewZ = MIX(viewZ) + dot(d, viewZ.xyz);
    const float n = length(o.nrm), seen = dot(o.nrm, o.toEye) < 0 ? -1 : 1;   // cloth is seen from both sides
    // rays meet the original: what moved behind it, as seen, starts so much further out; in front of it is clear
    o.bent = MIX(bent) + (n > 1e-6 ? max(0, -seen * dot(d, o.nrm) / n) : length(d));
    return o;
}
