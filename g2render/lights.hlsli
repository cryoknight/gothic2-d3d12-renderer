// Phase 1H: the light of lamps, fires and spells on the level (lights.h: BuildLightGrid's words).
ByteAddressBuffer lightGrid : register(t4);
static const uint kLightCells = 64, kLightAt = 4 + kLightCells * kLightCells, kLightListAt = kLightAt + 512 * 8;

float3 PointLights(float3 wp, float3 n) {
    const uint4 head = lightGrid.Load4(0);
    if (head.w == 0) return 0;
    const int2 cell = (int2)floor((wp.xz - asfloat(head.xy)) / asfloat(head.z));
    if (any(cell < 0) || any(cell >= (int)kLightCells)) return 0;
    const uint c = lightGrid.Load((4 + cell.y * kLightCells + cell.x) * 4);
    float3 sum = 0;
    for (uint i = 0; i < (c & 255); ++i) {
        const uint at = (kLightAt + lightGrid.Load((kLightListAt + (c >> 8) + i) * 4) * 8) * 4;
        const float4 pr = asfloat(lightGrid.Load4(at));
        const float3 to = pr.xyz - wp;
        const float d = length(to);
        if (d >= pr.w) continue;
        sum += asfloat(lightGrid.Load3(at + 16)) * (1 - d / pr.w) * saturate(dot(n, to) / max(d, 1e-3));
    }
    return sum;
}
