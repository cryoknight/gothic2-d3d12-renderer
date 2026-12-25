// Phase 3: bounced light, kept in three nested grids of probes around the camera. A probe holds the light arriving
// from every direction (8x8 octahedral tile) and how far it can see (16x16 tile), both with a border of one texel.
// A probe belongs to a cell of the world and keeps its tile while the grid moves with the camera.
Texture2D<float4> probeLight : register(t4, space3);   // rgb: light on a surface facing that way; a: 0 inside something solid
Texture2D<float4> probeSight : register(t5, space3);   // distance and its square (in grid steps), z: updates so far
Texture2D<float4> probeRays : register(t6, space3);    // x: ray, y: probe; a: distance, negative from behind a wall
RWTexture2D<float4> outRays : register(u1, space1);
RWTexture2D<float4> outProbeLight : register(u2, space1);
RWTexture2D<float4> outProbeSight : register(u3, space1);

static const int3 kProbes = int3(24, 12, 24);
static const uint kProbeRays = 96;
static const float2 kLightAtlas = float2(24 * 12 * 8, 24 * 3 * 8), kSightAtlas = kLightAtlas * 2;

static const float3 kProbeShift = float3(0.37, 0.43, 0.31);   // walls like round numbers: a probe within one would see both sides
float3 ProbeAt(int3 cell, float step) { return (cell + kProbeShift) * step; }
int3 Wrap(int3 a) { return ((a % kProbes) + kProbes) % kProbes; }
uint2 ProbeTile(int3 cell, uint level) { const int3 i = Wrap(cell); return uint2(i.x + i.y * kProbes.x, i.z + level * kProbes.z); }
float2 OctOf(float3 d) {
    d /= abs(d.x) + abs(d.y) + abs(d.z);
    const float2 s = float2(d.x >= 0 ? 1 : -1, d.z >= 0 ? 1 : -1);
    return d.y >= 0 ? d.xz : (1 - abs(d.zx)) * s;
}
float3 OctDir(float2 o) {
    float3 d = float3(o.x, 1 - abs(o.x) - abs(o.y), o.y);
    if (d.y < 0) d.xz = (1 - abs(d.zx)) * float2(d.x >= 0 ? 1 : -1, d.z >= 0 ? 1 : -1);
    return normalize(d);
}
float4 Tile(Texture2D<float4> atlas, float2 atlasSize, uint2 tile, float edge, float3 d) {
    return atlas.SampleLevel(rtWrap, (tile * edge + 1 + (OctOf(d) * 0.5 + 0.5) * (edge - 2)) / atlasSize, 0);
}
// The light one grid knows for a surface: none when its probes do not see the place; a: 0 when it has no probes there
float4 GridLight(float3 pos, float3 n, uint level) {
    const float step = probeStep[level];
    const float3 at = pos + n * min(step * 0.2, 60), g = at / step - kProbeShift;
    const int3 base = (int3)floor(g);
    const float3 f = g - base;
    float3 sum = 0;
    float all = 0, blind = 0, most = 0;  // blind: the weight they would have with nothing in between
    for (uint i = 0; i < 8; ++i) {
        const int3 o = int3(i & 1, (i >> 1) & 1, i >> 2), cell = base + o;
        const float3 tri = lerp(1 - f, f, (float3)o), to = ProbeAt(cell, step) - at;
        const float r = length(to);
        const float3 d = to / max(r, 1e-3);
        const uint2 tile = ProbeTile(cell, level);
        const float3 sight = Tile(probeSight, kSightAtlas, tile, 16, -d).xyz;
        const float facing = dot(normalize(ProbeAt(cell, step) - pos), n) * 0.5 + 0.5, far = r / step;
        float seen = 1;
        if (far > sight.x) {
            const float var = abs(sight.x * sight.x - sight.y), over = far - sight.x;
            seen = var / (var + over * over);
            seen = max(seen * seen * seen - 0.02, 0);
        }
        const float4 l = Tile(probeLight, kLightAtlas, tile, 8, n);
        const float free = (facing * facing + 0.1) * max(tri.x * tri.y * tri.z, 1e-4), w = free * seen * l.a;
        blind += free * l.a;
        most += free;
        sum += l.rgb * w;
        all += w;
    }
    return float4(all > 1e-8 ? sum / all * smoothstep(0.01, 0.06, all / blind) : 0, smoothstep(0.02, 0.15, blind / most));
}
float3 ProbeLight(float3 pos, float3 n) {
    float3 sum = 0;
    float rest = 1, beyond = 1;
    if (!probeNow[2].w) return 0;                                      // a new place: nothing is known yet, open or not
    for (uint level = 0; level < 3 && rest > 0.001; ++level) {
        if (!probeNow[level].w) continue;
        const float3 g = pos / probeStep[level] - kProbeShift - probeNow[level].xyz;
        const float3 edge = min(g, kProbes - 1 - g);
        const float w = saturate(min(edge.x, min(edge.y, edge.z)) / 2);   // fades into the coarser grid
        if (w <= 0) continue;
        const float4 l = GridLight(pos, n, level);
        sum += rest * w * l.a * l.rgb;
        rest *= 1 - w * l.a;
        beyond *= 1 - w;
    }
    return sum + beyond * skyCol * (0.55 + 0.35 * n.y);   // farther than the last grid: open country
}
// Bounced light on what a ray has met: a leaf takes it from both sides
float3 AroundOf(Surface s) { return s.kind == KIND_LEAF ? 0.6 * ProbeLight(s.pos, s.n) + 0.4 * ProbeLight(s.pos, -s.n) : ProbeLight(s.pos, s.n); }
// Light of the sky from a direction
float3 SkyFrom(float3 d) {
    const float3 dome = skyCol * lerp(1.15, 0.85, saturate(d.y)) + skyGlow * pow(saturate(dot(d, sunDir) * 0.5 + 0.5), 5);
    return d.y > -0.05 ? dome : skyCol * 0.25;                       // below the edge of the world
}
