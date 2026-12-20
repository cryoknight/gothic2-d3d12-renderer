// Classic lighting (Phase 1C vobs, 1D models): D3D7 fixed function as the engine sets it, per vertex:
// colour = saturate(ambient + sum(light diffuse * max(0, N.L) * attenuation)), material diffuse = ambient = 1.
// The includer declares, before this file: struct Light, and in its Instance cbuffer `uint4 info` (x ambient
// D3DCOLOR, y light count) and `Light lights[8]`.
float3 ClassicLight(float3 wp, float3 n) {
    const uint a = info.x;
    float3 c = float3((a >> 16) & 255, (a >> 8) & 255, a & 255) / 255.0;
    const uint count = min(info.y, 8u);
    for (uint k = 0; k < count; ++k) {
        const Light l = lights[k];
        float3 toLight;
        float att = 1;
        if ((uint)l.colorType.w == 3) {
            toLight = -l.dir.xyz;
        } else {
            const float3 v = l.posRange.xyz - wp;
            const float d = length(v);
            if (d > l.posRange.w) continue;
            toLight = v;
            const float den = l.att.x + l.att.y * d + l.att.z * d * d;
            att = den > 0 ? 1 / den : 1;
        }
        c += l.colorType.rgb * max(0, dot(n, normalize(toLight))) * att;
    }
    return saturate(c);
}
