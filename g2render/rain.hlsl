// Phase 1G: rain. Drops fall in a box that moves with the camera but are fixed to the world; the rain map (the level
// seen from above) says where a roof or the ground stops them. No buffers: everything comes from the vertex number.
cbuffer Rain : register(b0) {
    row_major float4x4 viewProj;   // for the rain map: the view from above
    float3 cam;    float time;
    float3 colour; float amount;
    float2 mapAt;  float mapHalf; float mapTop;
    float mapRange; float mapSize; float pixel; float pad;   // pixel: size of a pixel at distance 1
};
Texture2D<float> above : register(t0);
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; float alpha : TEXCOORD1; };
static const float3 kBox = float3(2200, 1500, 2200);   // cm

float4 VSMap(float3 pos : POSITION) : SV_Position { return mul(float4(pos, 1), viewProj); }

float3 Hash3(uint n) {
    uint3 h = n * uint3(0x8da6b343u, 0xd8163841u, 0xcb1ab31fu) + uint3(0x9e3779b9u, 0x7f4a7c15u, 0x94d049bbu);
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return float3((h ^ (h >> 15)) & 0xFFFFFFu) / 16777216.0;
}
float TopAt(float2 xz) {
    const float2 q = (xz - mapAt) / mapHalf;
    if (any(abs(q) >= 1)) return 1e9;   // off the map: no rain rather than rain indoors
    return mapTop - above.Load(int3(int2(float2(q.x, -q.y) * 0.5 * mapSize + 0.5 * mapSize), 0)) * mapRange;
}
static const float2 kCorner[6] = {float2(-1, 0), float2(1, 0), float2(-1, 1), float2(-1, 1), float2(1, 0), float2(1, 1)};

VO VSDrop(uint v : SV_VertexID, uint i : SV_InstanceID) {
    VO o = (VO)0;
    o.pos = float4(2, 2, 2, 1);   // clipped away
    const float3 h = Hash3(i);
    const float3 fall = float3(90, -1100, 50) * (0.85 + 0.3 * frac(h.x * 57));
    const float3 at = cam + (frac(h + (fall * time - cam) / kBox) - 0.5) * kBox;
    const float dist = length(at - cam);
    const float seen = smoothstep(50, 160, dist) * (1 - smoothstep(780, 1080, dist));
    if (seen <= 0 || at.y < TopAt(at.xz)) return o;
    const float3 along = normalize(fall), side = normalize(cross(along, at - cam));
    const float width = max(0.30, dist * pixel * 0.55);
    const float2 c = kCorner[v];
    o.pos = mul(float4(at - along * 42 * c.y + side * width * c.x, 1), viewProj);
    o.uv = c;
    o.alpha = 0.60 * seen * sqrt(0.30 / width);
    return o;
}
VO VSSplash(uint v : SV_VertexID, uint i : SV_InstanceID) {
    VO o = (VO)0;
    o.pos = float4(2, 2, 2, 1);
    const float t = time / 0.30 + Hash3(i).y, age = frac(t);
    const float3 h = Hash3(i * 7919u + (uint)t * 104729u + 77u);
    float3 at = cam + (frac(h - cam / kBox) - 0.5) * kBox;
    at.y = TopAt(at.xz);
    const float dist = length(at - cam);
    if (dist > 1000 || dist < 60) return o;
    const float3 side = normalize(cross(float3(0, 1, 0), at - cam));
    const float2 c = kCorner[v];
    o.pos = mul(float4(at + side * c.x * (1.5 + 5 * age) + float3(0, c.y * 5 * sin(3.14 * min(age * 1.2, 1)) + 0.5, 0), 1), viewProj);
    o.uv = c;
    o.alpha = -0.38 * (1 - age) * (1 - smoothstep(500, 1000, dist));   // negative: a splash
    return o;
}
float4 PSMain(VO i) : SV_Target {
    float a;
    if (i.alpha > 0) a = i.alpha * (1 - i.uv.x * i.uv.x) * smoothstep(0, 0.25, i.uv.y) * (1 - 0.7 * i.uv.y);
    else a = -i.alpha * smoothstep(0.35, 0.0, abs(i.uv.y - i.uv.x * i.uv.x));   // a small crown of water
    return float4(colour, a);
}
