// Phase 1G: the whole sky in one pass behind everything solid. Colours are in the game's display space (as its
// textures and fog), so that the
// sky goes with the haze: just above the horizon it is a little lighter than the fog, so far land stands out against it.
cbuffer Sky : register(b0) {
    float3 dir0;  float time;        // the ray through the screen centre and its change per unit of x and y (-1..1);
    float3 dirX;  float cloudTime;   // time of day: 0 noon, 0.5 midnight
    float3 dirY;  float rain;
    float3 sunDir;  float unused;
    float3 moonDir; float clouds;    // 0 none, 1 the usual amount
    float3 fog;   float pad;
};
struct VO { float4 pos : SV_Position; float2 ndc : TEXCOORD0; };
VO VSMain(uint id : SV_VertexID) {
    VO o;
    o.ndc = float2(((id << 1) & 2) * 2.0 - 1, 1 - (id & 2) * 2.0);
    o.pos = float4(o.ndc, 1, 1);
    return o;
}

// ---- noise
float Hash(int2 p) {
    uint h = (uint)p.x * 0x8da6b343u ^ (uint)p.y * 0xd8163841u;
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return (float)((h ^ (h >> 15)) & 0xFFFFFFu) / 16777215.0;
}
float3 Hash3(int3 p) {
    const int2 q = int2(p.x + p.z * 1619, p.y + p.z * 31337);
    return float3(Hash(q), Hash(q + int2(7919, 104729)), Hash(q + int2(15485863, 611953)));
}
float Noise(float2 p) {
    const float2 i = floor(p), f = p - i, u = f * f * f * (f * (f * 6 - 15) + 10);
    const int2 c = (int2)i;
    return lerp(lerp(Hash(c), Hash(c + int2(1, 0)), u.x), lerp(Hash(c + int2(0, 1)), Hash(c + int2(1, 1)), u.x), u.y);
}
float Fbm(float2 p, int octaves) {
    float sum = 0, a = 0.5, all = 0;
    for (int k = 0; k < octaves; ++k) {
        sum += a * Noise(p); all += a;
        p = float2(p.x * 1.6 - p.y * 1.2, p.x * 1.2 + p.y * 1.6) + 17.3;   // twice as fine, turned
        a *= 0.5;
    }
    return sum / all;
}

// ---- atmosphere: one scattering in an exponential layer
static const float3 kRayleigh = float3(0.0464, 0.108, 0.265);   // vertical optical depth
static const float kMie = 0.03;
float AirMass(float y) {
    const float deg = degrees(asin(clamp(y, 0, 1)));
    return 1 / (max(sin(radians(deg)), 0) + 0.50572 * pow(max(deg + 6.07995, 0.5), -1.6364));
}
static const float3 kOzone = float3(0.012, 0.034, 0.0015);   // keeps the twilight sky from turning green
float3 SunThrough(float y, float high) { return exp(-((kRayleigh + kMie) * high + kOzone * sqrt(high)) / (max(y, 0) + 0.055)); }   // softer at the horizon than AirMass: no sudden dusk
float3 Atmosphere(float3 d) {
    const float up = max(d.y, 0), mu = dot(d, sunDir);
    const float3 tau = kRayleigh + kMie;
    const float g = 0.78, mie = 0.25 * (1 - g * g) / pow(max(1 + g * g - 2 * g * mu, 1e-3), 1.5);
    const float3 scatter = (kRayleigh * 0.75 * (1 + mu * mu) + kMie * mie) / tau;
    // the air overhead is lit by sunlight that has crossed less of the atmosphere than the air near the horizon
    const float3 sun = SunThrough(sunDir.y, lerp(0.14, 0.9, exp(-4 * up)));
    const float lit = smoothstep(-0.34, 0.14, sunDir.y);
    const float3 light = 2.4 * lit * sun * scatter * (1 - exp(-tau * AirMass(max(up, 0.02))));
    return pow(1 - exp(-light), 0.75) + float3(0.030, 0.030, 0.066) * (1 - lit);
}

// ---- night
float3 Stars(float3 d) {
    const float a = time * 6.2831853, s = sin(a), c = cos(a);
    const float3 q = float3(d.x, d.y * c - d.z * s, d.y * s + d.z * c);   // the sky turns once a day
    const float3 p = q * 110;
    const int3 cell = (int3)floor(p);
    const float3 h = Hash3(cell);
    float3 col = 0;
    if (h.x < 0.045) {
        const float3 at = normalize((float3)cell + 0.3 + 0.4 * Hash3(cell + 911));
        const float size = 0.0011, off = length(at - q) / size;
        const float bright = 0.15 + 0.85 * pow(h.y, 5);
        const float twinkle = 0.85 + 0.15 * sin(cloudTime * (2 + 3 * h.z) + h.z * 90);
        col = bright * twinkle * exp(-off * off) * lerp(float3(1, 0.85, 0.7), float3(0.75, 0.87, 1), h.z);
    }
    const float band = exp(-pow(dot(q, normalize(float3(0.5, 0.3, 0.8))) * 4.5, 2));
    return col + band * 0.035 * smoothstep(0.35, 0.8, Fbm(q.xy * 6 + q.z * 5, 4)) * float3(0.8, 0.85, 1);
}
float3 Moon(float3 d, inout float cover) {
    const float radius = 0.030, mu = dot(d, moonDir);
    float3 col = 0.10 * exp(-(1 - mu) * 220) * float3(0.65, 0.75, 1);
    if (mu > 0.99) {
        const float3 x = normalize(cross(float3(0, 1, 0.01), moonDir)), y = cross(moonDir, x);
        const float2 p = float2(dot(d, x), dot(d, y)) / radius;
        const float r = length(p), disc = 1 - smoothstep(0.97, 1.03, r);
        const float seas = smoothstep(0.42, 0.62, Fbm(p * 1.4 + 3.1, 5)), limb = sqrt(saturate(1 - r * r));
        col += disc * (0.72 - 0.24 * seas + 0.10 * Fbm(p * 7, 3)) * (0.75 + 0.25 * limb) * float3(0.96, 0.97, 1.0);
        cover = max(cover, disc);
    }
    return col;
}

// ---- clouds: a low layer of heaps, and thin streaks high above
float Heaps(float2 p, int octaves) {
    const float2 warp = float2(Noise(p * 1.7 + 5.2), Noise(p * 1.7 + 31.7)) - 0.5;
    const float groups = Noise(p * 0.33 + 40);                          // clear stretches and banks
    const float shape = Fbm(p + warp * 0.35, octaves);
    const float cover = lerp(lerp(0.70, 0.44, groups), 0.14, rain);
    return smoothstep(cover, cover + lerp(0.17, 0.30, rain), shape);
}
float3 Clouds(float3 col, float3 d, float day) {
    const float up = max(d.y, 0);
    const float2 plane = d.xz / (up + 0.12);
    const float2 wind = float2(0.0045, 0.0021) * cloudTime;
    const float3 sun = pow(SunThrough(max(sunDir.y, 0.0), 0.8), 0.7);
    const float edge = smoothstep(0.015, 0.16, d.y) * saturate(clouds);
    const float mu = saturate(dot(d, sunDir)), moonLight = smoothstep(0, 0.3, moonDir.y) * (1 - day);
    const float3 sky = col;
    // streaks
    const float2 s = float2(plane.x * 0.55 + plane.y * 0.25, plane.y * 1.9 - plane.x * 0.8) + wind * 0.6;
    const float streak = smoothstep(0.48, 0.80, Fbm(s + 1.5 * Fbm(s * 0.7 + 9, 3), 6)) * 0.55 * (1 - rain);
    col = lerp(col, max(sky, sky * 0.45 + sun * 0.60 * max(day, 0.8 * smoothstep(-0.16, 0.05, sunDir.y))) + 0.05 * moonLight, streak * edge);
    // heaps, shaded by how much cloud lies between them and the sun
    const float2 p = plane * 1.25 + wind;
    const float density = Heaps(p, 7);
    if (density > 0.003) {
        const float2 to = sunDir.xz / max(length(sunDir), 1e-3) * 0.14;
        const float thick = 0.40 * density + 0.35 * Heaps(p + to, 5) + 0.25 * Heaps(p + to * 2.2, 4);
        const float through = exp(-1.9 * thick);
        const float3 shade = lerp(sky, fog * 1.2, 0.55) * lerp(0.92, 0.80, rain);
        float3 c = shade + sun * day * lerp(0.80, 0.10, rain) * through * (1 + 0.5 * pow(mu, 6));
        c += sun * day * 0.45 * pow(mu, 24) * (1 - density) * (1 - rain);   // silver edges
        c += 0.075 * moonLight * through * float3(0.8, 0.85, 1);
        col = lerp(col, c, density * edge * lerp(0.94, 1, rain));
    }
    return col;
}

float3 SkyColour(float3 d, float disc) {   // disc 0: without the sun itself
    const float day = smoothstep(-0.10, 0.20, sunDir.y);
    const float clear = 1 - rain;
    const float low = smoothstep(-0.22, 0.0, sunDir.y) * (1 - smoothstep(0.05, 0.45, sunDir.y)) * clear;   // dawn, dusk
    float3 col = Atmosphere(d) * lerp(1, float3(1.16, 0.90, 1.04), low);
    col = lerp(col, fog * 1.35, 0.14 * day);                     // the game's muted palette
    col = lerp(col, fog * lerp(1.55, 1.30, saturate(d.y)), 0.9 * rain);
    float cover = 0;
    if (d.y > 0) {
        const float3 moon = Moon(d, cover);
        const float night = 1 - smoothstep(-0.20, 0.02, sunDir.y);
        col += Stars(d) * night * clear * (1 - cover) * smoothstep(0.02, 0.30, d.y);
        col += moon * lerp(0.30, 1, night) * clear;
        const float mu = dot(d, sunDir);
        const float3 through = SunThrough(sunDir.y, 0.6);
        col += through * clear * (6 * disc * smoothstep(0.99988, 0.99993, mu) + 0.55 * exp(-(1 - mu) * 900) + 0.10 * exp(-(1 - mu) * 60)) *
               smoothstep(-0.03, 0.01, sunDir.y);
        if (clouds > 0) col = Clouds(col, d, day);
    }
    // haze: the game's fog colour, lighter where the sky begins, and warm around a low sun
    const float2 flat = d.xz / max(length(d.xz), 1e-3), sunFlat = sunDir.xz / max(length(sunDir.xz), 1e-3);
    const float toSun = pow(saturate(0.5 + 0.5 * dot(flat, sunFlat)), 4);
    float3 haze = fog * lerp(float3(1.38, 1.52, 1.42), 1.3, rain) + 0.02;   // a touch less violet than the fog
    haze += low * toSun * float3(0.42, 0.20, 0.05);
    col = lerp(col, haze, exp(-max(d.y, 0) * lerp(lerp(7, 13, low * toSun), 3.5, rain)));
    return lerp(col, fog, smoothstep(0.0, -0.35, d.y));
}
float4 PSMap(VO i) : SV_Target {   // Phase 1F: the upper half on one small picture, for the water to mirror (water.hlsl SkyAt)
    const float around = i.ndc.x * 3.14159265, high = (0.5 - 0.5 * i.ndc.y) * (0.5 - 0.5 * i.ndc.y) * 1.57079633;
    return float4(max(SkyColour(float3(cos(high) * cos(around), sin(high), cos(high) * sin(around)), 0), 0), 1);
}

float4 PSMain(VO i) : SV_Target {
    float3 col = SkyColour(normalize(dir0 + i.ndc.x * dirX + i.ndc.y * dirY), 1);
    const float noise = frac(52.9829189 * frac(dot(i.pos.xy, float2(0.06711056, 0.00583715))));   // against banding
    return float4(max(col + (noise - 0.5) / 255, 0), 1);
}
