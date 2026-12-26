// Fireflies (flies.h): one quad each, a small bright body in a faint glow. No textures.
cbuffer Flies : register(b0) {
    row_major float4x4 viewProj;
    float3 cam; float time;
    float strength; float pixel; float2 pad;      // pixel: size of a pixel at distance 1
};
struct Instance { float3 pos; float yaw; float scale; uint nrm, color; float rank; };
StructuredBuffer<Instance> flies : register(t0);
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; nointerpolation float2 light : TEXCOORD1; };   // of the body, of the glow
static const float2 kCorner[6] = {float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1)};
static const float kGlow = 20;                    // cm

// The clock starts again after 4096 s: every speed is a whole number of turns in that time, or all of them would jump then
float Turn(float speed) { return time * (max(1, round(speed * (4096 / 6.2831853))) * (6.2831853 / 4096)); }

VO VSFly(uint v : SV_VertexID, uint id : SV_InstanceID) {
    const Instance f = flies[id];
    VO o = (VO)0;
    o.pos = float4(2, 2, 2, 1);
    const float a = f.yaw, b = frac(f.yaw * 13.7) * 6.283, own = 0.7 + 0.5 * f.scale;
    const float3 way = float3(sin(Turn(own * 0.61) + a) + 0.5 * sin(Turn(own * 1.37) + b), 0.55 * sin(Turn(own * 0.83) + b) + 0.25 * sin(Turn(own * 1.9) + a), cos(Turn(own * 0.53) + b) + 0.5 * sin(Turn(own * 1.21) + a));
    const float3 at = f.pos + float3(0, 80 + 70 * frac(f.yaw * 5.1), 0) + way * float3(70, 40, 70);
    const float dist = length(at - cam);
    const float on = smoothstep(0.1, 0.8, sin(Turn(0.8 + 0.6 * frac(f.yaw * 3.3)) + b * 3)) * strength * smoothstep(60, 160, dist) * (1 - smoothstep(3200, 4400, dist));
    if (on <= 0.004) return o;
    const float3 view = (at - cam) / dist, right = normalize(cross(float3(0, 1, 0.001), view)), up = cross(view, right);
    const float body = max(1.5, dist * pixel * 1.4);   // never thinner than a pixel, then fainter
    const float size = max(kGlow, body * 1.5);
    o.uv = kCorner[v];
    o.pos = mul(float4(at + (right * o.uv.x + up * o.uv.y) * size, 1), viewProj);
    o.light = float2(on * pow(1.5 / body, 0.8), size / body);
    return o;
}
struct PO { float4 color : SV_Target0; float4 reactive : SV_Target1; };
PO PSFly(VO i) {
    const float r = length(i.uv);
    const float core = 1 - smoothstep(0.4, 1.0, r * i.light.y), halo = pow(saturate(1 - r), 3) * 0.22;
    PO o;
    o.color = float4(float3(1.0, 0.86, 0.30) * i.light.x * (5.0 * core + halo), 0);
    o.reactive = float4(saturate(core * i.light.x), 0, 0, saturate(core));
    return o;
}
