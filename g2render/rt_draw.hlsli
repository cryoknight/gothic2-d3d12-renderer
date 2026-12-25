// Phase 3: the ray-traced light for things drawn after the picture is lit: water, glass, fading objects, smoke, spray.
// Shader model 6.5; root parameters: RtDrawParams (rt_scene.h). No chance in here: nothing smooths these afterwards.
#define RT_SPACE space7
// a constant buffer's names are the whole file's, also in a namespace
#define cam rt_cam
#define skyOn rt_skyOn
#define depthToZ rt_depthToZ
#define sunDir rt_sunDir
#define moonDir rt_moonDir
#define fogColor rt_fogColor
#define fogRange rt_fogRange
namespace rt {
#include "rt_light.hlsli"

#include "rt_see.hlsli"
float3 LightOn(float3 pos, float3 n, float z) {
    const Surface s = At(pos, n, z);
    float3 c = ProbeLight(pos, n) + LampsOn(s, false);
    const float sun = saturate(dot(n, sunDir)), moon = saturate(dot(n, moonDir));
    if (sun > 0) c += sunCol * sun * Seen(s, sunDir, sunCol);
    if (moon > 0) c += moonCol * moon * Seen(s, moonDir, moonCol);
    return c;
}
// Smoke, dust and drops take light from all sides
float3 LightIn(float3 pos, float z) {
    const Surface s = At(pos, float3(0, 1, 0), z);
    float3 c = 0.6 * ProbeLight(pos, float3(0, 1, 0)) + 0.4 * ProbeLight(pos, float3(0, -1, 0)) + LampsOn(s, true);
    return c + 0.35 * (sunCol * Seen(s, sunDir, sunCol) + moonCol * Seen(s, moonDir, moonCol));
}
}  // namespace rt
#undef cam
#undef skyOn
#undef depthToZ
#undef sunDir
#undef moonDir
#undef fogColor
#undef fogRange
