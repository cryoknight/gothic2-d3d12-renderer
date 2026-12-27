// HLSL for the rd backend, compiled at start-up with d3dcompiler_47. Layout of cbuffer C = struct CB in renderer.cpp.
#pragma once

static const char* kShaderSrc = R"HLSL(
cbuffer C : register(b0) {
    float4 rtSize;            // W, H, 1/W, 1/H
    float4 vpX;               // clip x' = x * vpX.x + w * vpX.y ; y' = y * vpX.z + w * vpX.w (D3D7 viewport, pixel centres)
    float4 vpZ;               // z' = z * vpZ.x + w * vpZ.y
    row_major float4x4 mWorld, mView, mProj, mTex0, mTex1;
    uint4 vsf;                // x flags, y tci0, z tci1, w ttf0 | ttf1 << 16
    uint4 vsf2;               // x numLights, y material sources (dif | amb<<4 | spec<<8 | emis<<12), z fogTable, w fogVertex
    float4 fogP;              // start, end, density
    float4 ambient;
    float4 matDiffuse, matAmbient, matSpecular, matEmissive;   // matSpecular.w = power
    float4 lPos[8];           // xyz world position, w type
    float4 lDir[8];           // xyz world direction, w range
    float4 lDif[8];
    float4 lSpec[8];
    float4 lAmb[8];
    float4 lAtt[8];           // att0, att1, att2, falloff
    float4 lSpot[8];          // cos(theta/2), cos(phi/2)
    uint4 st0;                // colorOp, colorArg1 | colorArg2 << 8, alphaOp, alphaArg1 | alphaArg2 << 8
    uint4 st1;
    uint4 misc;               // x pixel flags (1 fog, 2 specular add, bits 8..11 alpha func), z alphaRef
    float4 tfactor;
    float4 fogColor;
    float4 blitSrc;           // uv rect
    float4 blitDst;           // ndc rect
};
Texture2D T0 : register(t0);
Texture2D T1 : register(t1);
SamplerState S0 : register(s0);
SamplerState S1 : register(s1);

// vsf.x flags
#define VF_WORLD 1
#define VF_LIGHTING 2
#define VF_NORMAL 4
#define VF_DIFFUSE 8
#define VF_SPECULAR 16
#define VF_COLORVERTEX 32
#define VF_RANGEFOG 64
#define VF_SPECULARENABLE 128

struct VI { float4 p : POSITION; float3 n : NORMAL; float4 c0 : COLOR0; float4 c1 : COLOR1; float2 t0 : TEXCOORD0; float2 t1 : TEXCOORD1; };
struct VO { float4 p : SV_Position; float4 c0 : COLOR0; float4 c1 : COLOR1; float2 t0 : TEXCOORD0; float2 t1 : TEXCOORD1; float fog : FOG; };

float FogFactor(uint mode, float d) {
    if (mode == 1) return saturate(exp(-fogP.z * d));
    if (mode == 2) { float x = fogP.z * d; return saturate(exp(-x * x)); }
    if (mode == 3) return saturate((fogP.y - d) / max(fogP.y - fogP.x, 1e-6));
    return 1.0;
}

// D3D7 texture coordinates: a set from the vertex, or camera-space normal / position / reflection vector,
// optionally through the stage's texture matrix (2D input is (u, v, 1, 0); generated input is (x, y, z, 1)).
float2 TexGen(uint tci, uint ttf, row_major float4x4 m, VI i, float3 Pc, float3 Nc) {
    uint mode = tci >> 16;
    float4 v;
    if (mode == 1) v = float4(Nc, 1);
    else if (mode == 2) v = float4(Pc, 1);
    else if (mode == 3) { float3 E = -normalize(Pc); v = float4(2.0 * dot(E, Nc) * Nc - E, 1); }
    else v = float4((tci & 0xFFFF) == 1 ? i.t1 : i.t0, 1, 0);
    uint count = ttf & 0xFF;
    if (count == 0) return v.xy;
    float4 r = mul(v, m);
    if (ttf & 256) { float q = count == 3 ? r.z : count == 4 ? r.w : r.y; r.xy /= (abs(q) > 1e-12 ? q : 1.0); }
    return r.xy;
}

float4 MatSrc(uint src, float4 mat, float4 c0, float4 c1) {
    if (!(vsf.x & VF_COLORVERTEX)) return mat;
    if (src == 1 && (vsf.x & VF_DIFFUSE)) return c0;
    if (src == 2 && (vsf.x & VF_SPECULAR)) return c1;
    return mat;
}

VO VS3D(VI i) {
    VO o;
    float4 c0 = (vsf.x & VF_DIFFUSE) ? i.c0 : float4(1, 1, 1, 1);
    float4 c1 = (vsf.x & VF_SPECULAR) ? i.c1 : float4(0, 0, 0, 1);
    float3 Pc = float3(0, 0, 1), Nc = float3(0, 0, -1);
    if (vsf.x & VF_WORLD) {
        float4 pw = mul(float4(i.p.xyz, 1), mWorld);
        float4 pv = mul(pw, mView);
        float4 c = mul(pv, mProj);
        Pc = pv.xyz;
        if (vsf.x & VF_NORMAL) Nc = normalize(mul(mul(i.n, (float3x3)mWorld), (float3x3)mView));
        o.p = float4(c.x * vpX.x + c.w * vpX.y, c.y * vpX.z + c.w * vpX.w, c.z * vpZ.x + c.w * vpZ.y, c.w);
        if ((vsf.x & VF_LIGHTING) && (vsf.x & VF_NORMAL)) {
            float3 dif = 0, amb = 0, spc = 0;
            uint nl = vsf2.x;
            [loop] for (uint k = 0; k < nl; k++) {
                uint type = (uint)lPos[k].w;
                float3 L;
                float att = 1.0;
                if (type == 3) {
                    L = -normalize(mul(lDir[k].xyz, (float3x3)mView));
                } else {
                    float3 lp = mul(float4(lPos[k].xyz, 1), mView).xyz;
                    float3 d = lp - Pc;
                    float dist = length(d);
                    if (dist > lDir[k].w) continue;
                    L = d / max(dist, 1e-6);
                    att = 1.0 / max(lAtt[k].x + lAtt[k].y * dist + lAtt[k].z * dist * dist, 1e-6);
                    if (type == 2) {
                        float rho = dot(-L, normalize(mul(lDir[k].xyz, (float3x3)mView)));
                        float ct = lSpot[k].x, cp = lSpot[k].y;
                        att *= rho > ct ? 1.0 : rho <= cp ? 0.0 : pow(saturate((rho - cp) / max(ct - cp, 1e-6)), lAtt[k].w);
                    }
                }
                float ndl = saturate(dot(Nc, L));
                amb += lAmb[k].rgb * att;
                dif += lDif[k].rgb * ndl * att;
                if ((vsf.x & VF_SPECULARENABLE) && ndl > 0) {
                    float3 H = normalize(L - normalize(Pc));
                    spc += lSpec[k].rgb * pow(saturate(dot(Nc, H)), max(matSpecular.w, 1e-3)) * att;
                }
            }
            uint ms = vsf2.y;
            float4 md = MatSrc(ms & 15, matDiffuse, i.c0, i.c1);
            float4 ma = MatSrc((ms >> 4) & 15, matAmbient, i.c0, i.c1);
            float4 mspec = MatSrc((ms >> 8) & 15, matSpecular, i.c0, i.c1);
            float4 me = MatSrc((ms >> 12) & 15, matEmissive, i.c0, i.c1);
            float fogA = c1.a;
            c0 = float4(saturate(me.rgb + ma.rgb * (ambient.rgb + amb) + md.rgb * dif), saturate(md.a));
            c1 = float4(saturate(mspec.rgb * spc), fogA);
        }
        float d = (vsf.x & VF_RANGEFOG) ? length(Pc) : Pc.z;
        uint fm = vsf2.z != 0 ? vsf2.z : vsf2.w;
        o.fog = fm != 0 ? FogFactor(fm, d) : c1.a;
    } else {
        float rhw = i.p.w > 1e-12 ? i.p.w : 1.0;
        float w = 1.0 / rhw;
        float x = (i.p.x + 0.5) * rtSize.z * 2.0 - 1.0;
        float y = 1.0 - (i.p.y + 0.5) * rtSize.w * 2.0;
        o.p = float4(x * w, y * w, saturate(i.p.z) * w, w);
        Pc = float3(0, 0, w);
        o.fog = vsf2.z != 0 ? FogFactor(vsf2.z, w) : c1.a;
    }
    o.c0 = c0; o.c1 = c1;
    o.t0 = TexGen(vsf.y, vsf.w & 0xFFFF, mTex0, i, Pc, Nc);
    o.t1 = TexGen(vsf.z, vsf.w >> 16, mTex1, i, Pc, Nc);
    return o;
}

float4 Arg(uint a, float4 diffuse, float4 cur, float4 tex, float4 spec) {
    float4 r;
    switch (a & 0xF) {
        case 0:  r = diffuse; break;   // D3DTA_DIFFUSE
        case 1:  r = cur; break;       // D3DTA_CURRENT
        case 2:  r = tex; break;       // D3DTA_TEXTURE
        case 3:  r = tfactor; break;   // D3DTA_TFACTOR
        case 4:  r = spec; break;      // D3DTA_SPECULAR
        default: r = cur; break;
    }
    if (a & 0x10) r = 1.0 - r;          // D3DTA_COMPLEMENT
    if (a & 0x20) r = r.aaaa;           // D3DTA_ALPHAREPLICATE
    return r;
}

float4 Op(uint op, float4 a1, float4 a2, float4 diffuse, float4 cur, float4 tex) {
    switch (op) {
        case 2:  return a1;                                  // SELECTARG1
        case 3:  return a2;                                  // SELECTARG2
        case 4:  return a1 * a2;                             // MODULATE
        case 5:  return saturate(a1 * a2 * 2.0);
        case 6:  return saturate(a1 * a2 * 4.0);
        case 7:  return saturate(a1 + a2);                   // ADD
        case 8:  return saturate(a1 + a2 - 0.5);             // ADDSIGNED
        case 9:  return saturate((a1 + a2 - 0.5) * 2.0);
        case 10: return saturate(a1 - a2);                   // SUBTRACT
        case 11: return saturate(a1 + a2 - a1 * a2);         // ADDSMOOTH
        case 12: return lerp(a2, a1, diffuse.a);             // BLENDDIFFUSEALPHA
        case 13: return lerp(a2, a1, tex.a);                 // BLENDTEXTUREALPHA
        case 14: return lerp(a2, a1, tfactor.a);             // BLENDFACTORALPHA
        case 15: return saturate(a1 + a2 * (1.0 - tex.a));   // BLENDTEXTUREALPHAPM
        case 16: return lerp(a2, a1, cur.a);                 // BLENDCURRENTALPHA
        case 18: return saturate(a1 + a1.a * a2);            // MODULATEALPHA_ADDCOLOR
        case 19: return saturate(a1 * a2 + a1.a);            // MODULATECOLOR_ADDALPHA
        case 20: return saturate(a1 + (1.0 - a1.a) * a2);    // MODULATEINVALPHA_ADDCOLOR
        case 21: return saturate((1.0 - a1) * a2 + a1.a);    // MODULATEINVCOLOR_ADDALPHA
        case 24: { float d = saturate(dot(a1.rgb - 0.5, a2.rgb - 0.5) * 4.0); return float4(d, d, d, d); }   // DOTPRODUCT3
        default: return cur;
    }
}

bool AlphaPass(uint func, float a, float ref) {
    switch (func) {
        case 1: return false;
        case 2: return a <  ref;
        case 3: return a == ref;
        case 4: return a <= ref;
        case 5: return a >  ref;
        case 6: return a != ref;
        case 7: return a >= ref;
        default: return true;
    }
}

float4 PS3D(VO i) : SV_Target {
    float4 diffuse = i.c0, spec = i.c1;
    float4 cur = diffuse;
    [unroll] for (uint s = 0; s < 2; s++) {
        uint4 st = s == 0 ? st0 : st1;
        if (st.x <= 1) break;                                 // DISABLE ends the cascade
        float4 tex = s == 0 ? T0.Sample(S0, i.t0) : T1.Sample(S1, i.t1);
        float4 c = Op(st.x, Arg(st.y & 0xFF, diffuse, cur, tex, spec), Arg(st.y >> 8, diffuse, cur, tex, spec), diffuse, cur, tex);
        float4 a = st.z <= 1 ? cur : Op(st.z, Arg(st.w & 0xFF, diffuse, cur, tex, spec), Arg(st.w >> 8, diffuse, cur, tex, spec), diffuse, cur, tex);
        cur = float4(c.rgb, a.a);
    }
    uint flags = misc.x;
    uint afunc = (flags >> 8) & 0xF;
    if (afunc != 0 && !AlphaPass(afunc, round(saturate(cur.a) * 255.0), (float)misc.z)) discard;
    if (flags & 2) cur.rgb = saturate(cur.rgb + spec.rgb);
    if (flags & 1) cur.rgb = lerp(fogColor.rgb, cur.rgb, saturate(i.fog));
    return cur;
}

// ---- 2D blit: quad from SV_VertexID, rects in the constant block
struct BO { float4 p : SV_Position; float2 uv : TEXCOORD0; };
BO VSBlit(uint id : SV_VertexID) {
    static const float2 k[6] = { float2(0,0), float2(1,0), float2(0,1), float2(0,1), float2(1,0), float2(1,1) };
    float2 c = k[id];
    BO o;
    o.p = float4(lerp(blitDst.x, blitDst.z, c.x), lerp(blitDst.y, blitDst.w, c.y), 0.0, 1.0);
    o.uv = float2(lerp(blitSrc.x, blitSrc.z, c.x), lerp(blitSrc.y, blitSrc.w, c.y));
    return o;
}
float4 PSBlit(BO i) : SV_Target {
    float4 c = T0.Sample(S0, i.uv);
    if ((misc.x & 1) && c.a < 0.5 / 255.0) discard;   // colour key (keyed texels have alpha 0)
    if (misc.x & 2) return c;                          // premultiplied (g2render's preview atlas)
    return float4(c.rgb, 1.0);
}

// ---- composite: g2render's world (T0 colour, T1 depth) into the scene, writing depth
float4 PSComposite(BO i, out float depth : SV_Depth) : SV_Target {
    int3 p = int3(i.p.xy, 0);
    float4 c = T0.Load(p);
    float d = T1.Load(p).r;
    if (c.a <= 0.0) discard;   // no world here; colour is premultiplied (see-through edges, glass over the sky)
    depth = d >= 1.0 ? 1.0 : clamp(tfactor.x + tfactor.y * d, 0.0, 0.99999994);   // the game's far plane may be nearer
    return c;
}

// ---- present: scene RT -> swap chain through the game's gamma ramp (T1 = 256x1 LUT)
float4 PSPresent(BO i) : SV_Target {
    float3 c = saturate(T0.Sample(S0, i.uv).rgb);
    if (misc.x & 1) {
        int3 idx = (int3)round(c * 255.0);
        c = float3(T1.Load(int3(idx.r, 0, 0)).r, T1.Load(int3(idx.g, 0, 0)).g, T1.Load(int3(idx.b, 0, 0)).b);
    }
    return float4(c, 1.0);
}
)HLSL";
