// Phase 3: rays into the scene of rt_scene.cpp (shader model 6.5, inline queries). Root signature: RtRoot().
#ifndef RT_SPACE
#define RT_SPACE space0      // rt_draw.hlsli: somewhere else, beside a drawing shader's own
#endif
struct RtGeometry { uint vb, ib, vbByte, ibByte, tex, stride, flags, pad; };   // flags: 1 texels below the reference are holes, 2 built by people (level only)
RaytracingAccelerationStructure rtScene : register(t0, RT_SPACE);
StructuredBuffer<RtGeometry> rtGeometry : register(t1, RT_SPACE);
Texture2D rtTex[] : register(t0, space1);
ByteAddressBuffer rtBuf[] : register(t0, space2);
SamplerState rtWrap : register(s0, RT_SPACE);

struct RtFound {
    float t;            // negative: nothing
    uint mask;          // 1 level, 2 object, 4 character
    uint geometry;      // index into rtGeometry
    uint prim;
    float2 bary;
    bool front;
    float3x4 place;     // object to world
};

uint3 RtTriangle(RtGeometry g, uint prim) { return rtBuf[NonUniformResourceIndex(g.ib)].Load3(g.ibByte + prim * 12); }
float2 RtUv(RtGeometry g, uint3 tri, float2 bary) {
    ByteAddressBuffer b = rtBuf[NonUniformResourceIndex(g.vb)];
    const float2 a = asfloat(b.Load2(g.vbByte + tri.x * g.stride + 24)), c = asfloat(b.Load2(g.vbByte + tri.y * g.stride + 24)),
                 d = asfloat(b.Load2(g.vbByte + tri.z * g.stride + 24));
    return a * (1 - bary.x - bary.y) + c * bary.x + d * bary.y;
}
bool RtSolid(uint geometry, uint prim, float2 bary, float alphaRef) {
    const RtGeometry g = rtGeometry[geometry];
    if (!(g.flags & 1)) return true;
    const float a = rtTex[NonUniformResourceIndex(g.tex)].SampleLevel(rtWrap, RtUv(g, RtTriangle(g, prim), bary), 0).a;
    return a * 255.0 >= alphaRef - 0.5;
}
// The normal of a hit triangle on the side the game shows
float3 RtFacing(RtGeometry g, uint3 tri, RtFound f) {
    ByteAddressBuffer b = rtBuf[NonUniformResourceIndex(g.vb)];
    const float3 p = asfloat(b.Load3(g.vbByte + tri.x * g.stride)), q = asfloat(b.Load3(g.vbByte + tri.y * g.stride)), r = asfloat(b.Load3(g.vbByte + tri.z * g.stride));
    const float3x3 m = (float3x3)f.place;
    const float3 n = cross(mul(m, r - p), mul(m, q - p));
    return n / max(length(n), 1e-20);
}
// The nearest thing (any: the first one found, for shadows). Both sides of a triangle stop a ray.
RtFound RtTrace(RayDesc ray, uint mask, float alphaRef, bool any) {
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(rtScene, any ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE, mask, ray);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
            RtSolid(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), alphaRef))
            q.CommitNonOpaqueTriangleHit();
    RtFound f = (RtFound)0;
    f.t = -1;
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        f.t = q.CommittedRayT();
        f.mask = q.CommittedInstanceContributionToHitGroupIndex();
        f.geometry = q.CommittedInstanceID() + q.CommittedGeometryIndex();
        f.prim = q.CommittedPrimitiveIndex();
        f.bary = q.CommittedTriangleBarycentrics();
        f.front = q.CommittedTriangleFrontFace();
        f.place = q.CommittedObjectToWorld3x4();
    }
    return f;
}
