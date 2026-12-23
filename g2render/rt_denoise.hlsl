// Phase 3: the noisy light smoothed: over time where the same place was seen a frame ago, then over the neighbours on the
// same surface. How far apart two lights may be to be mixed follows from how noisy they are: a sharp shadow stays sharp.
#define DENOISE
#include "rt_light.hlsli"
Texture2D<float4> oldLight : register(t4, space3);     // a: how many frames it holds
Texture2D<float2> oldMoments : register(t5, space3);
Texture2D<float4> oldPlace : register(t6, space3);     // normal, 1 + kind long; distance in m (0: nothing). CSSpace: of this frame
Texture2D<float2> motion : register(t7, space3);       // motion.h
RWTexture2D<float2> outMoments : register(u1, space1);
RWTexture2D<float4> outPlace : register(u2, space1);
RWTexture2D<float4> outFirst : register(u3, space1);   // a: variance of the mean

static const float kFrames = 32;

// Not the eye's brightness: lamps are chosen by that, so it would not show the noise in their colours
float Bright(float3 c) { return dot(c, float3(0.4, 0.2, 0.4)); }
bool SameWay(float3 a, float3 b, uint kind) { return kind == KIND_GRASS || dot(a, b) > (kind == KIND_LEAF ? 0.3 : 0.8); }

[numthreads(8, 8, 1)]
void CSTime(uint3 id : SV_DispatchThreadID) {
    const int2 px = id.xy;
    if (any(id.xy >= size)) return;
    const Surface s = Load(px);
    if (!s.any) { outLight[px] = 0; outMoments[px] = 0; outPlace[px] = 0; outFirst[px] = 0; return; }
    const float3 now = gLight[px].rgb;
    const float lum = Bright(now);

    // what the places around show now: older light far from that is no longer true
    float3 m = 0, mm = 0;
    float l1 = 0, l2 = 0, n = 0;
    [loop] for (int y = -3; y <= 3; ++y)
        [loop] for (int x = -3; x <= 3; ++x) {
            const int2 q = px + int2(x, y);
            if (any(q < 0) || any(q >= (int2)size)) continue;
            const float4 t = gLight[q];
            if (t.a == 0) continue;
            const float3 c = t.rgb;
            const float l = Bright(c);
            m += c; mm += c * c; l1 += l; l2 += l * l; n += 1;
        }
    m /= n; mm /= n; l1 /= n; l2 /= n;
    const float3 dev = sqrt(max(mm - m * m, 0));

    float4 was = 0;
    float2 wasMoments = 0;
    float sum = 0;
    const float2 mv = motion[px];
    if (historyOn && mv.x < 50000) {
        const float2 at = px + mv;                                        // texel centres are whole numbers here
        const int2 b = (int2)floor(at);
        const float2 f = at - b;
        const float z = dot(float4(s.pos, 1), prevViewZ);
        const float slack = s.kind == KIND_CHARACTER ? 0.08 * z + 5 : (0.01 * z + 2) / max(abs(dot(s.n, normalize(s.pos - cam))), 0.1);
        for (int i = 0; i < 4; ++i) {
            const int2 o = int2(i & 1, i >> 1), q = b + o;
            if (any(q < 0) || any(q >= (int2)size)) continue;
            const float w = (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y);
            const float4 g = oldPlace[q];
            if (w <= 0 || g.w <= 0 || abs(g.w * 100 - z) > slack || !SameWay(normalize(g.xyz), s.n, s.kind)) continue;
            was += oldLight[q] * w; wasMoments += oldMoments[q] * w; sum += w;
        }
    }
    float frames = 0;
    if (sum > 0.05) {
        was /= sum; wasMoments /= sum;
        const float3 kept = clamp(was.rgb, m - dev - 0.002, m + dev + 0.002);
        const float gone = Bright(abs(kept - was.rgb)) / (Bright(was.rgb) + 0.01);
        frames = lerp(was.a, min(was.a, 6), smoothstep(0.05, 0.4, gone));
        was.rgb = kept;
    }
    frames = min(frames + 1, kFrames);
    const float a = 1 / frames;
    const float3 c = lerp(was.rgb, now, a);
    const float2 mo = lerp(wasMoments, float2(lum, lum * lum), a);
    // few frames: the neighbours tell how noisy it is
    const float var = frames < 6 ? max(l2 - l1 * l1, 0) : max(mo.y - mo.x * mo.x, 0);
    outLight[px] = float4(c, frames);
    outMoments[px] = mo;
    outPlace[px] = float4(s.n * (1 + s.kind), s.z * 0.01);
    outFirst[px] = float4(c, var * a);
}

// One of 4 passes over ever wider neighbours. gLight: rgb, variance.
[numthreads(8, 8, 1)]
void CSSpace(uint3 id : SV_DispatchThreadID) {
    const int2 px = id.xy;
    if (any(id.xy >= size)) return;
    const float4 here = oldPlace[px];
    if (here.w <= 0) { outLight[px] = 0; return; }
    const float len = length(here.xyz), z = here.w * 100;
    const float3 normal = here.xyz / len, at = RayDir(px + 0.5) * z;
    const uint kind = (uint)(len + 0.5) - 1;
    const bool loose = kind == KIND_GRASS || kind == KIND_LEAF;
    const float4 mid = gLight[px];
    const float far = 4 * sqrt(mid.a) + 0.001 + 0.01 * Bright(mid.rgb), l = Bright(mid.rgb);
    const float thick = 0.5 + 0.004 * z * passStep;                  // cm off the surface's plane
    static const float k[3] = {0.375, 0.25, 0.0625};
    float4 sum = float4(mid.rgb, mid.a * k[0] * k[0]) * k[0] * k[0];   // variances add with the weight squared
    float w = k[0] * k[0];
    [loop] for (int y = -2; y <= 2; ++y)
        [loop] for (int x = -2; x <= 2; ++x) {
            if (!x && !y) continue;
            const int2 q = px + int2(x, y) * (int)passStep;
            if (any(q < 0) || any(q >= (int2)size)) continue;
            const float4 t = oldPlace[q];
            if (t.w <= 0 || abs(length(t.xyz) - len) > 0.5) continue;
            const float4 c = gLight[q];
            const float off = loose ? abs(t.w * 100 - z) * 0.1 : abs(dot(RayDir(q + 0.5) * t.w * 100 - at, normal));
            float e = k[abs(x)] * k[abs(y)] * exp(-abs(Bright(c.rgb) - l) / far - off / thick);
            if (!loose) e *= pow(saturate(dot(t.xyz, normal) / len), 32);
            sum.rgb += c.rgb * e; sum.a += c.a * e * e; w += e;
        }
    outLight[px] = float4(sum.rgb / w, sum.a / (w * w));
}
