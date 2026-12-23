#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <unordered_map>
#include <vector>
#include "world_dump.h"
#include "common.h"

// Layout (2.6 fix; zCPolygon from reference/GothicMemoryLocations2_6_fix.h, zCVertex/zCVertFeature/zCLightMap
// from the ZenGin layout, confirmed by the Task 1 session dump).
namespace {
constexpr size_t Poly_Vertices = 0x00, Poly_Material = 0x18, Poly_Lightmap = 0x1C, Poly_Features = 0x2C, Poly_NumVerts = 0x30;
constexpr size_t Feat_Normal = 0x00, Feat_LightStat = 0x0C, Feat_TexU = 0x14, Feat_TexV = 0x18;
constexpr size_t Lm_Origin = 0x24, Lm_Up = 0x30, Lm_Right = 0x3C, Lm_Texture = 0x48;
constexpr size_t Tree_PolyArray = 0x10, Tree_NumPolys = 0x24;
constexpr size_t Obj_Name = 0x10, Mat_Texture = 0x34, Mat_Color = 0x38, Mat_Flags = 0x70, Mat_AlphaFunc = 0x74;

template <class T> T At(const void* base, size_t off) { T v; memcpy(&v, (const uint8_t*)base + off, sizeof(T)); return v; }

struct MatRec { uint32_t ptr, tex, color, alphaFunc, flags; char name[64], texName[64]; };
bool ReadMat(uintptr_t m, MatRec* r) {
    memset(r, 0, sizeof(*r));
    r->ptr = (uint32_t)m;
    if (!m) return true;
    __try {
        r->tex = At<uint32_t>((void*)m, Mat_Texture);
        r->color = At<uint32_t>((void*)m, Mat_Color);
        r->flags = At<uint32_t>((void*)m, Mat_Flags);
        r->alphaFunc = At<uint8_t>((void*)m, Mat_AlphaFunc);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    ReadZString((const uint8_t*)m + Obj_Name, r->name, sizeof(r->name));
    if (r->tex) ReadZString((const uint8_t*)(uintptr_t)r->tex + Obj_Name, r->texName, sizeof(r->texName));
    return true;
}
bool ReadTree(const void* tree, uintptr_t* list, int* n) {
    __try {
        *list = At<uintptr_t>(tree, Tree_PolyArray);
        *n = At<int>(tree, Tree_NumPolys);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadPtr(uintptr_t list, int i, uintptr_t* out) {
    __try { *out = ((const uintptr_t*)list)[i]; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool HexOf(const void* p, size_t n, char* out) {   // out: 3*n+1
    __try {
        for (size_t i = 0; i < n; ++i) sprintf(out + 3 * i, "%02X ", ((const uint8_t*)p)[i]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { strcpy(out, "(unreadable)"); return false; }
}
}  // namespace

bool ReadWorldPoly(const void* poly, WorldPoly* out) {
    __try {
        const uint8_t* p = (const uint8_t*)poly;
        uint8_t n = At<uint8_t>(p, Poly_NumVerts);
        if (n < 1 || n > kMaxPolyVerts) return false;
        out->n = n;
        auto verts = At<const uint8_t* const*>(p, Poly_Vertices);
        auto feats = At<const uint8_t* const*>(p, Poly_Features);
        for (int i = 0; i < n; ++i) {
            memcpy(out->pos[i], verts[i], 12);
            const uint8_t* f = feats[i];
            memcpy(out->nrm[i], f + Feat_Normal, 12);
            out->lightStat[i] = At<uint32_t>(f, Feat_LightStat);
            out->feature[i] = (uintptr_t)f;
            out->uv[i][0] = At<float>(f, Feat_TexU);
            out->uv[i][1] = At<float>(f, Feat_TexV);
        }
        out->material = At<uintptr_t>(p, Poly_Material);
        out->lightmap = At<uintptr_t>(p, Poly_Lightmap);
        out->lmTexture = 0;
        memset(out->lmOrigin, 0, sizeof(float) * 9);
        if (out->lightmap) {
            const uint8_t* lm = (const uint8_t*)out->lightmap;
            memcpy(out->lmOrigin, lm + Lm_Origin, 12);
            memcpy(out->lmUp, lm + Lm_Up, 12);
            memcpy(out->lmRight, lm + Lm_Right, 12);
            out->lmTexture = At<uintptr_t>(lm, Lm_Texture);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool ReadZString(const void* zs, char* buf, size_t cap) {
    if (!cap) return false;
    buf[0] = 0;
    __try {
        const char* s = At<const char*>(zs, 0x08);
        uint32_t len = At<uint32_t>(zs, 0x0C);
        if (!s) return false;
        if (len > cap - 1) len = (uint32_t)(cap - 1);
        memcpy(buf, s, len);
        buf[len] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { buf[0] = 0; return false; }
}

void ReadObjectName(const void* object, char (&out)[64]) {
    out[0] = 0;
    if (!object || !ReadZString((const uint8_t*)object + Obj_Name, out, sizeof(out))) return;
    if (char* dot = strrchr(out, '.')) *dot = 0;
    for (char* c = out; *c; ++c) if (*c >= 'a' && *c <= 'z') *c -= 32;
}

uint32_t DumpWorld(const void* tree, const wchar_t* path) {
    uintptr_t list = 0;
    int n = 0;
    if (!ReadTree(tree, &list, &n) || !list || n <= 0) { Log("world dump: no polygons (tree %p)", tree); return 0; }
    std::vector<uint8_t> polys;
    std::unordered_map<uintptr_t, uint32_t> matIndex;
    std::vector<uintptr_t> mats;
    uint32_t written = 0, bad = 0;
    auto put = [&](const void* d, size_t sz) { polys.insert(polys.end(), (const uint8_t*)d, (const uint8_t*)d + sz); };
    WorldPoly wp;
    for (int i = 0; i < n; ++i) {
        uintptr_t pp = 0;
        if (!ReadPtr(list, i, &pp) || !pp || !ReadWorldPoly((const void*)pp, &wp)) { ++bad; continue; }
        if (written < 4) {
            char hex[3 * 0x60 + 1];
            HexOf((const void*)pp, 0x40, hex); Log("world dump: poly %u raw %s", written, hex);
            if (wp.lightmap) { HexOf((const void*)wp.lightmap, 0x60, hex); Log("world dump: poly %u lightmap raw %s", written, hex); }
        }
        auto it = matIndex.find(wp.material);
        uint32_t mi;
        if (it == matIndex.end()) { mi = (uint32_t)mats.size(); matIndex[wp.material] = mi; mats.push_back(wp.material); }
        else mi = it->second;
        uint32_t hdr[3] = {mi, wp.n, (uint32_t)wp.lightmap};
        put(hdr, sizeof(hdr));
        put(wp.lmOrigin, 12); put(wp.lmUp, 12); put(wp.lmRight, 12);
        uint32_t lt = (uint32_t)wp.lmTexture; put(&lt, 4);
        for (int v = 0; v < wp.n; ++v) { put(wp.pos[v], 12); put(wp.nrm[v], 12); put(wp.uv[v], 8); put(&wp.lightStat[v], 4); }
        ++written;
    }
    FILE* f = _wfopen(path, L"wb");
    if (!f) { Log("world dump: cannot write file"); return 0; }
    uint32_t head[4] = {0, 1, written, (uint32_t)mats.size()};
    memcpy(head, "G2WD", 4);
    fwrite(head, 1, sizeof(head), f);
    fwrite(polys.data(), 1, polys.size(), f);
    for (uintptr_t m : mats) {
        MatRec r;
        ReadMat(m, &r);
        fwrite(&r, 1, sizeof(r), f);
    }
    fclose(f);
    Log("world dump: %u polygons (%u unreadable), %u materials", written, bad, (unsigned)mats.size());
    return written;
}
