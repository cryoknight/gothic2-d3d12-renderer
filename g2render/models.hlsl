// g2render models (Phase 1D): soft skins skinned on the GPU from the frame's node matrices, rigid node meshes and
// morph (head) meshes; Classic lighting as vobs (classic.hlsli). The pixel shader is vobs.hlsl's PSMain.
// Node matrices: model space, engine 3x4 (p' = M * (p, 1)), 3 float4 rows each; world: row vector * matrix.
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    float4 viewZ;
    float4 fogColor;
    float2 fogRange;
    uint alphaTest;
    uint drawNode;       // rigid and morph draws: the node they hang on
};
struct Light {
    float4 colorType;
    float4 posRange;
    float4 dir;
    float4 att;
};
cbuffer Instance : register(b1) {
    row_major float4x4 world;   // model space -> world
    uint4 info;                 // x ambient, y light count, z alpha reference
    Light lights[8];
    uint4 model;                // x first node, y first morph position, z morph positions this frame (0: use the mesh's), w node count
    float4 shape;               // x fatness, y scale
    float4 camera;              // world position, for reflections
    row_major float4x4 prevWorld;   // Phase 2: a frame ago
    uint4 prevModel;            // x first node, y first morph position, z morph positions (as model, of that frame)
};
StructuredBuffer<float4> nodes : register(t2);
StructuredBuffer<float3> morphPos : register(t3);
#include "classic.hlsli"
#include "motion.hlsli"
#define FATNESS_SCALE 1.0   // g2r::kFatnessScale

struct VOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 light : COLOR;
    float viewZ : TEXCOORD2;
    float3 toEye : TEXCOORD3;
    float3 nrm : TEXCOORD4;
    float3 back : COLOR1;       // the light on the other side, for leaf cards
    float4 prevClip : PREVCLIP; // Phase 2
    float bent : BENT;          // vobs.hlsl's
};

float3 NodeOf(uint first, uint n, float3 p, float w) {
    const uint b = (first + min(n, model.w - 1)) * 3;   // root SRV: never read past this model's nodes
    const float4 q = float4(p, w);
    return float3(dot(nodes[b], q), dot(nodes[b + 1], q), dot(nodes[b + 2], q));
}

float3 NodeXform(uint n, float3 p, float w) { return NodeOf(model.x, n, p, w); }

VOut Finish(float3 mp, float3 mn, float2 uv, float3 was) {
    VOut o;
    const float s = shape.y > 0 ? shape.y : 1;
    const float4 wp = mul(float4(mp * s, 1), world);
    float3 n = mul(mn, (float3x3)world);
    const float len = length(n);
    n = len > 1e-6 ? n / len : float3(0, 1, 0);
    o.light = ClassicLight(wp.xyz, n);
    o.back = (alphaTest & 1) ? ClassicLight(wp.xyz, -n) : o.light;
    o.pos = mul(wp, viewProj);
    o.prevClip = mul(mul(float4(was * s, 1), prevWorld), prevViewProj);
    o.bent = 0;
    o.uv = uv;
    o.viewZ = dot(wp, viewZ);
    o.toEye = camera.xyz - wp.xyz;
    o.nrm = n;
    return o;
}

struct SkinIn {
    float3 l0 : LOCAL0; float3 l1 : LOCAL1; float3 l2 : LOCAL2; float3 l3 : LOCAL3;
    float3 n0 : LNRM0; float3 n1 : LNRM1; float3 n2 : LNRM2; float3 n3 : LNRM3;
    float4 w : WEIGHT;
    uint4 b : BONES;
    float2 uv : TEXCOORD0;
};
VOut VSSkin(SkinIn i) {
    float3 p = i.w.x * NodeXform(i.b.x, i.l0, 1) + i.w.y * NodeXform(i.b.y, i.l1, 1) +
               i.w.z * NodeXform(i.b.z, i.l2, 1) + i.w.w * NodeXform(i.b.w, i.l3, 1);
    float3 n = i.w.x * NodeXform(i.b.x, i.n0, 0) + i.w.y * NodeXform(i.b.y, i.n1, 0) +
               i.w.z * NodeXform(i.b.z, i.n2, 0) + i.w.w * NodeXform(i.b.w, i.n3, 0);
    const float len = length(n);
    n = len > 1e-6 ? n / len : float3(0, 0, 0);
    p += n * shape.x * FATNESS_SCALE;
    const float3 was = i.w.x * NodeOf(prevModel.x, i.b.x, i.l0, 1) + i.w.y * NodeOf(prevModel.x, i.b.y, i.l1, 1) +
                       i.w.z * NodeOf(prevModel.x, i.b.z, i.l2, 1) + i.w.w * NodeOf(prevModel.x, i.b.w, i.l3, 1) + n * shape.x * FATNESS_SCALE;
    return Finish(p, n, i.uv, was);
}

// Phase 4F: a detailed model that follows the game's points (HdBind)
struct BoundIn {
    float3 pos : POSITION;      // at rest: a frame without positions
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    uint4 at0 : BINDA; uint4 at1 : BINDB;
    float4 w0 : SHAREA; float4 w1 : SHAREB;   // snorm: 32767/8192 is 1
    float3 rest : REST;
};
float3 Follow(BoundIn i, uint first, uint n) {
    float3 p = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
        p += i.w0[k] * morphPos[first + min(i.at0[k], n - 1)] + i.w1[k] * morphPos[first + min(i.at1[k], n - 1)];
    return i.rest + p * (32767.0 / 8192);
}
VOut VSBound(BoundIn i) {
    const float3 p = model.z ? Follow(i, model.y, model.z) : i.pos;
    const float3 q = prevModel.z ? Follow(i, prevModel.y, prevModel.z) : p;
    return Finish(NodeXform(drawNode, p, 1), NodeXform(drawNode, i.nrm, 0), i.uv, NodeOf(prevModel.x, drawNode, q, 1));
}

// Fur (hd_pack.h: HdBlade): five corners a blade, three triangles; drawNode: the share of the blades that is drawn, their length (16 bits each)
ByteAddressBuffer fur : register(t8);
#define FUR_BONES 256
struct Blade { float3 root, up, along; };
Blade Grown(uint first, uint4 bone, float4 w, float3 p, float3 n, float3 d) {
    Blade b = (Blade)0;
    [unroll] for (uint k = 0; k < 4; ++k) {
        const uint at = bone[k] * 48;
        const float4 x = asfloat(fur.Load4(at)), y = asfloat(fur.Load4(at + 16)), z = asfloat(fur.Load4(at + 32));
        const float4 q = float4(p, 1);
        b.root += w[k] * NodeOf(first, bone[k], float3(dot(x, q), dot(y, q), dot(z, q)), 1);
        b.up += w[k] * NodeOf(first, bone[k], float3(dot(x.xyz, n), dot(y.xyz, n), dot(z.xyz, n)), 0);
        b.along += w[k] * NodeOf(first, bone[k], float3(dot(x.xyz, d), dot(y.xyz, d), dot(z.xyz, d)), 0);
    }
    b.up = normalize(b.up + 1e-6);
    b.along = normalize(b.along - b.up * dot(b.along, b.up) + 1e-6);
    return b;
}
float3 Corner(Blade b, uint k, float len, float wide) {
    const float3 side = cross(b.up, b.along);
    const float s = k & 1 ? 0.5 : -0.5;
    const float3 root = b.root + b.up * (shape.x * FATNESS_SCALE - 0.15);
    if (k < 2) return root + side * (s * wide);
    if (k < 4) return root + b.along * (0.42 * len) + b.up * (0.24 * len) + side * (s * 0.72 * wide);
    return root + b.along * (0.95 * len) + b.up * (0.22 * len);
}
int2 Signed(uint v) { return int2(v << 16, v) >> 16; }
VOut VSFur(uint id : SV_VertexID) {
    const uint at = FUR_BONES * 48 + id / 5 * 48, k = id % 5;
    const float3 p = asfloat(fur.Load3(at));
    const uint4 a = fur.Load4(at + 12);              // normal, direction
    const uint4 c = fur.Load4(at + 28);              // shares and rank, bones, uv
    const float3 n = float3(Signed(a.x), Signed(a.y).x) / 32767.0, d = float3(Signed(a.y).y, Signed(a.z)) / 32767.0;
    float4 w = float4(a.w & 65535, a.w >> 16, c.x & 65535, 0) / 65535.0;
    w.w = saturate(1 - w.x - w.y - w.z);
    const float rank = (c.x >> 16) / 65535.0;
    const uint4 bone = uint4(c.y & 255, c.y >> 8 & 255, c.y >> 16 & 255, c.y >> 24);
    const uint run = fur.Load(at + 44);
    const float2 uv = f16tof32(uint2(c.z & 65535, c.z >> 16)) + (k < 2 ? 0 : k < 4 ? 0.45 : 1) * f16tof32(uint2(run & 65535, run >> 16)), size = f16tof32(uint2(c.w & 65535, c.w >> 16));
    const float share = (drawNode & 65535) / 65535.0, grown = saturate((share * 1.125 - rank) * 8);   // the last ones to be drawn are short
    const float len = size.x * grown * ((drawNode >> 16) / 65535.0), wide = size.y * min(1 / max(share, 0.01), 5) * min(1, grown * 2);
    const Blade now = Grown(model.x, bone, w, p, n, d), was = Grown(prevModel.x, bone, w, p, n, d);
    const float lean = frac(rank * 91.7) * 0.7 - 0.35;   // no two shine alike
    return Finish(Corner(now, k, len, wide), normalize(now.up + 0.35 * now.along + lean * cross(now.up, now.along)), uv, Corner(was, k, len, wide));
}

// Hair (hd_pack.h: HdStrand), five corners a strand like a blade of fur. Where and how it grows says the map of the head's picture.
// drawNode: the head's node (8 bits), the strands' length, the share of them that is drawn (12 bits each)
cbuffer Face : register(b2) { uint4 face[4096]; };   // 128 x 128: length, the painted line's angle, how sure that is, beard
float3 OnHead(uint first, uint count, uint3 at, float3 w, float3 rest, float3 up) {
    if (!count) return rest + up;
    const uint n = count - 1;
    return w.x * morphPos[first + min(at.x, n)] + w.y * morphPos[first + min(at.y, n)] + w.z * morphPos[first + min(at.z, n)] + up;
}
float3 Lying(float3 v, float3 n) { v -= n * dot(v, n); return v / (length(v) + 1e-6); }
VOut VSHair(uint id : SV_VertexID) {
    const uint a = id / 5 * 52, k = id % 5, node = drawNode & 255;
    const float3 rest = asfloat(fur.Load3(a));
    const uint4 p = fur.Load4(a + 12), q = fur.Load4(a + 28);
    const uint2 r = fur.Load2(a + 44);
    const float3 n = float3(Signed(p.z).y, Signed(p.w)) / 32767.0;
    const float2 uv = f16tof32(uint2(q.w & 65535, q.w >> 16));
    const float3 tu = f16tof32(uint3(q.x & 65535, q.x >> 16, q.y & 65535)), tv = f16tof32(uint3(q.y >> 16, q.z & 65535, q.z >> 16));
    const float most = f16tof32(r.x & 65535), rank = (r.x >> 16) / 65535.0, bulge = f16tof32(r.y & 65535);
    float3 w = float3(p.y >> 16, p.z & 65535, 0) / 65535.0;
    w.z = saturate(1 - w.x - w.y);
    const uint2 spot = min(uint2(saturate(uv) * 128), 127);
    const uint cell = spot.y * 128 + spot.x, word = face[cell / 4][cell % 4];
    const float4 t = float4(word & 255, word >> 8 & 255, word >> 16 & 255, word >> 24) / 255.0;
    const float3 c = frac(rank * float3(91.7, 417.3, 1733.1));

    float turn, turned;
    sincos(t.y * 3.14159265, turn, turned);
    float3 d = Lying(tu * turned + tv * turn, n);           // along the painted line, the way it is combed: x is up, z to the front
    const float3 comb = Lying(t.w > 0.5 ? float3(-1, 0.35 * sign(rest.y), 0) : float3(-0.8, 0, -0.8), n);
    if (dot(d, comb) < 0) d = -d;
    d = Lying(d * t.z + comb * (1 - t.z) + (c - 0.5) * 0.4, n);
    const float3 side = cross(n, d);
    const float share = (drawNode >> 20) / 4095.0, grown = saturate((share * 1.125 - rank) * 8) * step(0.1 * (1 + c.x), t.x);
    const float len = min(5.5 * (0.35 + 0.65 * t.x) * min(t.x * 1.6, 1) * (0.55 + 0.55 * c.y), most) * grown * ((drawNode >> 8 & 4095) / 4095.0);
    const float wide = len > 0 ? 0.32 * (0.7 + 0.6 * c.z) * (t.w > 0.5 ? 0.8 : 1) * min(1 / max(share, 0.01), 5) * min(1, grown * 2) : 0;
    const float s = k & 1 ? 0.5 : -0.5;
    float3 up = n * (bulge + c.x * 0.4 - 0.1);
    if (k < 2) up += side * (s * wide);
    else if (k < 4) up += d * (0.42 * len) + n * (0.10 * len) + side * (s * 0.72 * wide);
    else up += d * (0.95 * len) + n * (0.02 * len);
    const uint3 at = uint3(p.x & 65535, p.x >> 16, p.y & 65535);
    const float3 now = OnHead(model.y, model.z, at, w, rest, up), was = prevModel.z ? OnHead(prevModel.y, prevModel.z, at, w, rest, up) : now;
    return Finish(NodeXform(node, now, 1), NodeXform(node, normalize(n + 0.35 * d + (c.x * 0.7 - 0.35) * side), 0), uv, NodeOf(prevModel.x, node, was, 1));
}

struct RigidIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    uint vid : SV_VertexID;
};
VOut VSRigid(RigidIn i) {
    const float3 p = model.z > i.vid ? morphPos[model.y + i.vid] : i.pos;
    const float3 q = prevModel.z > i.vid ? morphPos[prevModel.y + i.vid] : p;
    return Finish(NodeXform(drawNode, p, 1), NodeXform(drawNode, i.nrm, 0), i.uv, NodeOf(prevModel.x, drawNode, q, 1));
}
