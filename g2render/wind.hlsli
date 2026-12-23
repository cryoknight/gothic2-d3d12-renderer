// g2render wind (Phase 1E): see wind.h (the CPU mirror the tests check). Offsets are in world units along the world's
// wind direction; vobs.hlsl turns them into object space before the world matrix.
static const float kWindAmp = 100.0;
static const float3 kWindDir = float3(0.928477, 0.0, 0.371391);

float WindSway(float time, float phase) {
    const float gust = 0.6 + 0.4 * sin(time * 0.37 + phase * 0.5);
    return gust * (0.65 * sin(time * 1.3 + phase) + 0.35 * sin(time * 3.1 + 1.7 * phase));
}
float3 WindBend(float y, float minY, float maxY, float wind, float phase, float time) {
    const float h = saturate((y - minY) / max(maxY - minY, 1.0));
    const float side = kWindAmp * wind * h * h * WindSway(time, phase);
    return float3(kWindDir.x * side, -0.15 * abs(side), kWindDir.z * side);
}
float3 WindOffset(float3 objPos, float minY, float maxY, float wind, float3 vobWorldPos, float time) {
    return WindBend(objPos.y, minY, maxY, wind, dot(vobWorldPos.xz, float2(0.0021, 0.0017)), time);
}
// The normal of the bent surface: the bend grows with height (d side / dy), so tilt the normal against it.
float3 WindNormal(float3 n, float3 objPos, float minY, float maxY, float wind, float3 vobWorldPos, float time) {
    const float range = max(maxY - minY, 1.0);
    const float h = saturate((objPos.y - minY) / range);
    const float phase = dot(vobWorldPos.xz, float2(0.0021, 0.0017));
    const float slope = kWindAmp * wind * 2.0 * h / range * WindSway(time, phase);
    return normalize(n - float3(0, slope, 0) * dot(kWindDir, n));
}
