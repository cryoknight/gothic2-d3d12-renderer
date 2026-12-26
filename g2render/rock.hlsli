// Natural rock with ledges and grain (docs/2026-12-26-rock-design.md): one height function of the place in the world, so nothing shows where
// triangles or pictures meet. It turns the light and darkens hollows; the picture keeps its colours. dots.y: how much of it (High-Detail Models).
float RockHash(int3 c) {
    uint h = (uint)c.x * 73856093u ^ (uint)c.y * 19349663u ^ (uint)c.z * 83492791u;
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return (h >> 8) / 16777216.0;
}
float RockNoise(float3 p) {                                  // smooth, 0..1
    const int3 c = (int3)floor(p);
    const float3 f = p - c, u = f * f * f * (f * (f * 6 - 15) + 10);
    return lerp(lerp(lerp(RockHash(c), RockHash(c + int3(1, 0, 0)), u.x), lerp(RockHash(c + int3(0, 1, 0)), RockHash(c + int3(1, 1, 0)), u.x), u.y),
                lerp(lerp(RockHash(c + int3(0, 0, 1)), RockHash(c + int3(1, 0, 1)), u.x), lerp(RockHash(c + int3(0, 1, 1)), RockHash(c + int3(1, 1, 1)), u.x), u.y), u.z);
}
// A bed of rock bulges out and is cut back under it: 0..1 over one bed; soft: how much of a bed a pixel covers, both its edges are at least as wide
float RockBed(float x, float soft) {
    const float f = frac(x), w = max(0.12, soft);
    return smoothstep(0, w, f) * (1 - 0.55 * f) * (1 - smoothstep(1 - clamp(soft, 0.02, 0.5), 1, f));
}
// Height in cm. foot: size of a pixel there, cm: what is finer fades out. slow: two noises of many metres, the same for the points beside p
float RockHeight(float3 p, float foot, float2 slow) {
    const float mid = RockNoise(p / float3(210, 150, 210) + 17.3);
    const float up = p.y + dot(p.xz, float2(0.11, -0.07)) + 150 * slow.x + 34 * mid;                  // beds lie a little tilted, and waver
    return 16 * (RockBed(up / 130, foot / 130) - 0.7) * lerp(0.35, 1, slow.y) * (1 - smoothstep(20, 60, foot)) +
           5 * (RockBed(up / 37 + 0.6 * slow.x, foot / 37) - 0.7) * (1 - smoothstep(8, 26, foot)) + 14 * (mid - 0.5);
}
// n: the surface, b: its direction with the relief of the picture so far. Returns the new direction; shade: for the picture
float3 Rock(float3 n, float3 b, float3 p, float share, out float shade) {
    const float foot = max(length(ddx(p)), length(ddy(p)));
    shade = 1;
    const float len = length(n);
    if (len < 1e-6) return b;
    n /= len;
    if (share <= 0 || foot > 90) return normalize(b);       // of length 1 here too, or the light jumps where the ledges end
    const float some = share * lerp(0.4, 1, 1 - smoothstep(0.6, 0.85, n.y)) * (1 - smoothstep(45, 90, foot));    // weaker where one can walk: feet stand on the plain ground
    const float3 t = normalize(cross(abs(n.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0), n)), s = cross(n, t);
    const float e = max(1.5, foot);
    const float2 slow = float2(RockNoise(p / 520), smoothstep(0.30, 0.62, RockNoise(p / float3(900, 420, 900) + 5.1)));   // the second: not everywhere the same
    const float h = RockHeight(p, foot, slow);
    float2 lean = float2(RockHeight(p + t * e, foot, slow) - h, RockHeight(p + s * e, foot, slow) - h) / e;
    lean *= some * min(1, 1.3 / max(length(lean), 1e-4));
    shade = lerp(1, clamp(1 + h * 0.016, 0.7, 1.12), some);
    return normalize(b - t * lean.x - s * lean.y);
}

// The game stretches its rock pictures over whole cliffs: close up, one of their points is many cm wide, a blur. There the same picture, laid on
// from three sides at its true size, gives the grain: only its light and dark, so the colours stay. uv: of the picture as the game lays it;
// bits: alphaTest, how far the enlarged picture has come in (detail.hlsli), so that the grain goes as slowly as that comes.
float RockGrain(float3 n, float3 p, float2 uv, float share, uint bits) {
    const float3 dx = ddx(p), dy = ddy(p);
    const float2 ux = ddx(uv), uy = ddy(uv);
    float w, h;
    tex.GetDimensions(w, h);
    if (w <= 1) return 1;                                    // not there yet
    if ((bits >> 27) != 0) { const float less = exp2(((bits & 2) ? 2 : 1) * ((bits >> 27) / 31.0 - 1)); w *= less; h *= less; }
    const float foot = max(length(dx), length(dy));
    const float wide = sqrt(length(cross(dx, dy)) / max(abs(ux.x * uy.y - ux.y * uy.x) * w * h, 1e-9));   // cm that one point of the picture covers, from wherever one looks
    const float some = share * smoothstep(0.7, 2.4, wide) * (1 - smoothstep(3, 9, foot));
    if (!(some > 0.004)) return 1;
    const float size = 260;                                  // cm the picture covers here
    float3 k = pow(abs(n) / max(length(n), 1e-6), 4);
    k /= max(k.x + k.y + k.z, 1e-6);
    const float finer = exp2(mipBias) / size;                // as sharp as the picture itself
    const float3 c = tex.SampleGrad(texSampler, p.zy / size, dx.zy * finer, dy.zy * finer).rgb * k.x + tex.SampleGrad(texSampler, p.xz / size, dx.xz * finer, dy.xz * finer).rgb * k.y +
                     tex.SampleGrad(texSampler, p.xy / size, dx.xy * finer, dy.xy * finer).rgb * k.z;
    const float3 mean = 0.25 * (tex.SampleLevel(texSampler, float2(0.25, 0.25), 20).rgb + tex.SampleLevel(texSampler, float2(0.75, 0.25), 20).rgb +   // the last level can be 4 x 4
                                tex.SampleLevel(texSampler, float2(0.25, 0.75), 20).rgb + tex.SampleLevel(texSampler, float2(0.75, 0.75), 20).rgb), lum = float3(0.3, 0.59, 0.11);
    return lerp(1, clamp(1.08 * pow(max(dot(c, lum), 0.004) / max(dot(mean, lum), 0.02), 0.85), 0.5, 1.6), some);
}
