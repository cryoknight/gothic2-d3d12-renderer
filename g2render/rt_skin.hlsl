// Phase 3: the vertices of a character for the rays, in model space: as models.hlsl moves them. Writes MeshVertex.
cbuffer C : register(b0) { uint count, skinned, firstNode, nodeCount, node, firstMorph, morphCount, outByte; float fatness; };
ByteAddressBuffer verts : register(t0);
StructuredBuffer<float4> nodes : register(t1);
StructuredBuffer<float3> morphPos : register(t2);
RWByteAddressBuffer moved : register(u0);

float3 Node(uint n, float3 p, float w) {
    const uint b = (firstNode + min(n, nodeCount - 1)) * 3;
    const float4 q = float4(p, w);
    return float3(dot(nodes[b], q), dot(nodes[b + 1], q), dot(nodes[b + 2], q));
}
[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x;
    if (i >= count) return;
    float3 p = 0, n = 0;
    float2 uv;
    if (skinned) {   // SkinVertex: 4 local positions, 4 local normals, 4 weights, 4 node bytes, uv
        const uint at = i * 124;
        const float4 w = asfloat(verts.Load4(at + 96));
        const uint b = verts.Load(at + 112);
        uv = asfloat(verts.Load2(at + 116));
        for (uint k = 0; k < 4; ++k) {
            const uint bone = (b >> (8 * k)) & 255;
            p += w[k] * Node(bone, asfloat(verts.Load3(at + k * 12)), 1);
            n += w[k] * Node(bone, asfloat(verts.Load3(at + 48 + k * 12)), 0);
        }
        const float len = length(n);
        n = len > 1e-6 ? n / len : 0;
        p += n * fatness;
    } else {
        const uint at = i * 32;
        p = Node(node, i < morphCount ? morphPos[firstMorph + i] : asfloat(verts.Load3(at)), 1);
        n = Node(node, asfloat(verts.Load3(at + 12)), 0);
        uv = asfloat(verts.Load2(at + 24));
    }
    moved.Store4(outByte + i * 32, asuint(float4(p, n.x)));
    moved.Store4(outByte + i * 32 + 16, asuint(float4(n.yz, uv)));
}
