// Phase 4C: the direction of a surface with the bumps of its relief. The relief says how the surface leans along u and v;
// where those point is seen from how place and coordinates change over the screen, also when they are mirrored or stretched.
#define RELIEF 1.8   // by eye, in the game
float3 Bumped(float3 n, float3 p, float2 uv, uint bits) {
    const float3 dx = ddx(p), dy = ddy(p);
    const float2 ux = ddx(uv), uy = ddy(uv);
    if ((bits & 4) == 0) return n;
    const float3 a = cross(dy, n), b = cross(n, dx);
    const float side = dot(dx, a) < 0 ? -1 : 1;
    const float3 u = side * (a * ux.x + b * uy.x), v = side * (a * ux.y + b * uy.y);
    const float most = max(dot(u, u), dot(v, v));
    if (!(most > 1e-20)) return n;
    float2 r = (relief.SampleBias(texSampler, uv, mipBias) * 255 - 128) / 127 * (RELIEF * ((bits >> 27) / 31.0));
    r *= min(1, 0.9 / max(length(r), 1e-4));
    return normalize((u * r.x + v * r.y) / sqrt(most) + n * sqrt(saturate(1 - dot(r, r))));
}
// Baked light knows no direction: how much more or less of the sun (or a room's light) the bump takes than the plain surface.
float BumpShade(float3 n, float3 b, bool room) {
    const float3 l = room ? float3(0.45, 0.80, 0.40) : keyLight.xyz;
    const float w = room ? 0.8 : keyLight.w;
    const float plain = 0.5 + w * max(dot(n, l), 0) + 0.2 * n.y, bump = 0.5 + w * max(dot(b, l), 0) + 0.2 * b.y;
    return clamp(bump / plain, 0.4, 1.7);
}
