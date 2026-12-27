// Phase 3: what the solid passes write when the light is ray-traced (shaders compiled with GBUFFER): the texture's
// colour, the surface's direction and how it takes light, instead of a lit colour. Target 0 holds what shines by itself.
struct POut {
    float4 color : SV_Target0;
    float depth : SV_Target1;
    float2 motion : SV_Target2;
    float4 albedo : SV_Target3;   // a: bits 0-1 kind, bit 2 a room of the level, bits 3-7 shine: 0-31 the material's; in a picture with mirrors (Very High, Ultra) 0-15 that, 16-31 how much polished metal
    float4 normal : SV_Target4;   // a: how far the wind has moved it, in steps of 1, 10, 30, 100 cm, or fine ones (FINE)
    float4 bump : SV_Target5;     // Phase 4C: the direction with the relief; a: 2/3 it has some; 1/3 fine steps, or with step 0: strong wind, 230 cm
};
#define KIND_SOLID 0
#define KIND_LEAF 1        // thin: light comes through
#define KIND_GRASS 2
#define KIND_CHARACTER 3
POut GOut(float3 glow, float3 albedo, float3 n, uint kind, bool room, uint shine, float depth, float2 motion, float bent, float3 bump, bool fine = false) {   // fine: rounded, not moved by wind
    fine = fine && bent <= 12 && bent > 0.3;
    const bool far = bent > 100;           // [Wind] above 1
    const float step_ = fine ? (bent > 5 ? 3 : bent > 2 ? 2 : 1) : far ? 0 : (bent > 30 ? 3 : bent > 10 ? 2 : bent > 0.5 ? 1 : 0);
    POut o;
    o.color = float4(glow, 1);
    o.depth = depth;
    o.motion = motion;
    o.albedo = float4(albedo, (kind + (room ? 4 : 0) + 8 * shine) / 255.0);
    const float len = length(n);
    o.normal = float4((len > 1e-6 ? n / len : float3(0, 1, 0)) * 0.5 + 0.5, step_ / 3.0);
    const bool relief = any(bump != n);
    o.bump = float4(relief ? normalize(bump) * 0.5 + 0.5 : 0, ((relief ? 2 : 0) + (fine || far ? 1 : 0)) / 3.0);
    return o;
}
