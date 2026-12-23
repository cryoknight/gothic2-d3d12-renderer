// Phase 4C: the enlarged picture of a texture (hd_textures.h: bits 1, 2 and 27-31 of alphaTest). While it comes in or goes,
// its finer levels are held back: with only the coarser ones it looks as the game's own.
Texture2D<float2> relief : register(t5);
float4 SampleDetail(float2 uv, float bias, uint bits) {
    const uint s = bits >> 27;
    if (s != 0 && s < 31) bias = max(bias, (bits & 2 ? 2 : 1) * (1 - s / 31.0) - tex.CalculateLevelOfDetailUnclamped(texSampler, uv));
    return tex.SampleBias(texSampler, uv, bias);
}
