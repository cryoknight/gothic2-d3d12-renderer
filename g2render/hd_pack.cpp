#include "hd_pack.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <cmath>
#include <string.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include "log.h"

namespace g2r {
namespace {
constexpr uint32_t kMaxFile = 256u << 20;

uint32_t Crc(const uint8_t* p, size_t n) {   // as zlib's
    static const auto table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); t[i] = c; }
        return t;
    }();
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255] ^ c >> 8;
    return ~c;
}
struct Reader {
    const uint8_t* p; size_t left; bool ok = true;
    void Bytes(void* to, uint64_t n) {
        if (n > left) { ok = false; return; }
        if (n) memcpy(to, p, (size_t)n);
        p += n; left -= (size_t)n;
    }
    template <class T> T Get() { T v = {}; Bytes(&v, sizeof(v)); return v; }
    std::string Name() { char n[64] = {}; Bytes(n, sizeof(n)); n[63] = 0; return n; }
    template <class T> void Many(std::vector<T>* v, uint64_t n) {
        if (n > left / sizeof(T)) { ok = false; return; }   // before the memory is asked for
        v->resize((size_t)n);
        Bytes(v->data(), n * sizeof(T));
    }
};
bool Payload(const wchar_t* path, uint32_t magic, std::vector<uint8_t>* pay, std::string* why) {
    why->clear();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"rb") || !f) { *why = "cannot be opened"; return false; }
    uint32_t h[3] = {}, crc = 0;
    if (fread(h, 4, 3, f) != 3 || h[0] != magic) *why = "not a high-detail file";
    else if (h[1] != (magic == kHdMeshMagic ? kHdMeshVersion : kHdTexVersion)) *why = "made for another version";
    else if (h[2] > kMaxFile) *why = "too large";
    else {
        pay->resize(h[2]);
        if (fread(pay->data(), 1, h[2], f) != h[2] || fread(&crc, 4, 1, f) != 1) *why = "cut off";
        else if (Crc(pay->data(), pay->size()) != crc) *why = "damaged";
    }
    fclose(f);
    return why->empty();
}

struct Done { HdModel m; std::vector<HdTexture> tex; };
std::wstring g_folder;
std::mutex g_lock;
std::condition_variable g_wake;
std::map<std::string, bool> g_files;      // name -> asked for
std::deque<std::string> g_queue;
std::deque<Done> g_done;
std::set<std::string> g_texOut;           // only the worker's
std::set<std::string> g_trees;            // models for the level's trees that are not handed out yet
std::thread g_thread;
bool g_stop = false, g_working = false, g_looked = true;   // g_looked: g_trees is complete

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }   // file names of the game: ASCII
bool ForTrees(const std::string& name) {  // from the file's first bytes: three numbers, its name, two more, HdModel::trees
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_folder + L"\\meshes\\" + Wide(name) + L".g2hd").c_str(), L"rb") || !f) return false;
    uint32_t trees = 0;
    const bool ok = !fseek(f, 12 + 64 + 8, SEEK_SET) && fread(&trees, 4, 1, f) == 1;
    fclose(f);
    return ok && trees;
}
void Work() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    {
        std::vector<std::string> names, trees;
        { std::lock_guard<std::mutex> l(g_lock); for (auto& f : g_files) names.push_back(f.first); }
        for (const std::string& n : names) if (ForTrees(n)) trees.push_back(n);
        std::lock_guard<std::mutex> l(g_lock);
        g_trees.insert(trees.begin(), trees.end());
        std::stable_partition(g_queue.begin(), g_queue.end(), [](const std::string& n) { return g_trees.count(n) != 0; });
        g_looked = true;
    }
    for (;;) {
        std::string name;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_wake.wait(l, [] { return g_stop || !g_queue.empty(); });
            if (g_stop) return;
            name = g_queue.front();
            g_queue.pop_front();
            g_working = true;
        }
        Done d;
        std::string why;
        if (HdRead((g_folder + L"\\meshes\\" + Wide(name) + L".g2hd").c_str(), &d.m, &why)) {
            for (const std::string& t : d.m.tex) {
                if (g_texOut.count(t)) continue;
                HdTexture x;
                if (!HdReadTexture((g_folder + L"\\textures\\" + Wide(t) + L".g2t").c_str(), &x, &why) || (t != x.r.name && !(why = "it holds " + std::string(x.r.name)).empty())) { why = "its texture " + t + ": " + why; break; }
                d.tex.push_back(std::move(x));
            }
        }
        std::lock_guard<std::mutex> l(g_lock);
        g_working = false;
        if (!why.empty()) {
            RLog("high detail: %s stays as the game has it: %s", name.c_str(), why.c_str());
            g_files.erase(name);
            g_trees.erase(name);
            continue;
        }
        for (auto& t : d.m.tex) g_texOut.insert(t);
        g_done.push_back(std::move(d));
    }
}
void Ask(std::map<std::string, bool>::iterator it, bool now) {   // g_lock held
    if (it->second) {
        if (!now) return;                 // one that is seen already need not wait for all the others
        auto q = std::find(g_queue.begin(), g_queue.end(), it->first);
        if (q != g_queue.end()) { g_queue.erase(q); g_queue.push_front(it->first); }
        auto d = std::find_if(g_done.begin(), g_done.end(), [&](const Done& x) { return x.m.name == it->first; });
        if (d != g_done.end() && d->tex.empty() && d->m.tex.empty()) { Done x = std::move(*d); g_done.erase(d); g_done.push_front(std::move(x)); }   // textures keep their order: an earlier one may bring this one's
        return;
    }
    it->second = true;
    if (now || (g_looked && g_trees.count(it->first))) g_queue.push_front(it->first); else g_queue.push_back(it->first);
    g_wake.notify_one();
}
}  // namespace

std::string HdPartName(const MeshVertex* v, uint32_t vtx) {
    std::vector<uint8_t> all((size_t)vtx * 20);
    for (uint32_t i = 0; i < vtx; ++i) { memcpy(&all[(size_t)i * 20], v[i].pos, 12); memcpy(&all[(size_t)i * 20 + 12], v[i].uv, 8); }
    char n[16];
    sprintf_s(n, "PART_%08X", Crc(all.data(), all.size()));
    return n;
}
std::string HdFurName(const SkinVertex* v, uint32_t vtx) {
    std::vector<uint32_t> all((size_t)vtx * 3);      // uvs, and the bones: the same armour comes with two ways of counting them
    for (uint32_t i = 0; i < vtx; ++i) {
        memcpy(&all[(size_t)i * 3], v[i].uv, 8);
        for (int k = 0; k < 4; ++k) if (v[i].weight[k] > 0) all[(size_t)i * 3 + 2] += v[i].node[k];
    }
    char n[16];
    sprintf_s(n, "FUR_%08X", Crc((const uint8_t*)all.data(), all.size() * 4));
    return n;
}
uint32_t HdTexId(const char* name) {
    uint32_t h = 2166136261u;             // FNV-1a
    for (; *name; ++name) h = (h ^ (uint8_t)*name) * 16777619u;
    return h << 2 | 2;
}

// The last version is the game's own shape. From points of the first along their normals: is the next surface one that is left, not met?
static float Inside(const HdModel& m) {
    const HdLod &a = m.lods.front(), &b = m.lods.back();
    if (m.lods.size() < 2 || a.v.empty() || b.i.size() > 3 * 4000) return 0;
    constexpr float kMost = 12.5f;
    std::vector<float> deep;
    const size_t step = a.v.size() / 1200 + 1;
    for (size_t i = 0; i < a.v.size(); i += step) {
        const float *p = a.v[i].pos, *n = a.v[i].nrm;
        float best = kMost, found = 0;
        for (size_t k = 0; k + 2 < b.i.size(); k += 3) {
            const MeshVertex &x = b.v[b.i[k]], &y = b.v[b.i[k + 1]], &z = b.v[b.i[k + 2]];
            float e[3], f[3], r[3];
            for (int c = 0; c < 3; ++c) { e[c] = y.pos[c] - x.pos[c]; f[c] = z.pos[c] - x.pos[c]; r[c] = p[c] - x.pos[c]; }
            const float h[3] = {n[1] * f[2] - n[2] * f[1], n[2] * f[0] - n[0] * f[2], n[0] * f[1] - n[1] * f[0]};
            const float det = e[0] * h[0] + e[1] * h[1] + e[2] * h[2];
            if (fabsf(det) < 1e-6f) continue;
            const float u = (r[0] * h[0] + r[1] * h[1] + r[2] * h[2]) / det;
            if (u < 0 || u > 1) continue;
            const float g[3] = {r[1] * e[2] - r[2] * e[1], r[2] * e[0] - r[0] * e[2], r[0] * e[1] - r[1] * e[0]};
            const float w = (n[0] * g[0] + n[1] * g[1] + n[2] * g[2]) / det, t = (f[0] * g[0] + f[1] * g[1] + f[2] * g[2]) / det;
            if (w < 0 || u + w > 1 || t < 0.05f || t >= best) continue;
            best = t;
            found = n[0] * (x.nrm[0] + y.nrm[0] + z.nrm[0]) + n[1] * (x.nrm[1] + y.nrm[1] + z.nrm[1]) + n[2] * (x.nrm[2] + y.nrm[2] + z.nrm[2]) > 0 ? t : 0;
        }
        deep.push_back(found);
    }
    std::sort(deep.begin(), deep.end());
    return deep[deep.size() * 97 / 100];
}

bool HdRead(const wchar_t* path, HdModel* out, std::string* why) {
    std::vector<uint8_t> pay;
    if (!Payload(path, kHdMeshMagic, &pay, why)) return false;
    Reader r = {pay.data(), pay.size()};
    HdModel m;
    m.name = r.Name();
    m.origVtx = r.Get<uint32_t>(); m.origIdx = r.Get<uint32_t>(); m.trees = r.Get<uint32_t>(); m.foliage = r.Get<uint32_t>(); m.foliageTris = r.Get<uint32_t>();
    const uint32_t tris = r.Get<uint32_t>(), lods = r.Get<uint32_t>(), tex = r.Get<uint32_t>();
    bool ok = lods <= 8 && tex <= 64 && m.foliageTris <= tris && m.foliage <= WORLD_CROWN_SUNNY;
    for (uint32_t i = 0; ok && i < tex; ++i) m.tex.push_back(r.Name());
    if (ok) r.Many(&m.orig, (uint64_t)tris * 15);
    for (uint32_t i = 0; ok && r.ok && i < lods; ++i) {
        HdLod l;
        l.until = r.Get<float>();
        const uint32_t v = r.Get<uint32_t>(), n = r.Get<uint32_t>(), s = r.Get<uint32_t>();
        r.Many(&l.v, v); r.Many(&l.i, n); r.Many(&l.subs, s);
        for (uint32_t k : l.i) ok = ok && k < v;
        for (MeshSub& b : l.subs) {
            const uint32_t part = b.texId >= kHdGamePart && b.texId < kHdGamePart + 64 ? b.texId - kHdGamePart + 1 : 0;
            l.game.push_back(part);
            if (part) { b.texId = 0; ok = ok && !m.trees; }   // the level's trees have no model of the game to take it from
            ok = ok && b.texId <= tex && b.firstIndex <= n && b.indexCount <= n - b.firstIndex;
            if (ok && b.texId) b.texId = HdTexId(m.tex[b.texId - 1].c_str());
        }
        m.lods.push_back(std::move(l));
    }
    const uint32_t grows = ok && !lods ? r.Get<uint32_t>() : 0;   // on top of what the game draws
    if (grows == kHdHairMagic) {
        const uint32_t n = r.Get<uint32_t>();
        ok = !m.trees && !tex && !m.name.compare(0, 5, "HAIR_") && n && n <= kHdMostBlades;
        if (ok) r.Many(&m.hair.strands, n);
        for (const HdStrand& s : m.hair.strands) {
            ok = ok && s.at[0] < m.origVtx && s.at[1] < m.origVtx && s.at[2] < m.origVtx && s.share[0] + s.share[1] <= 65536 && std::isfinite(s.rest[0] + s.rest[1] + s.rest[2]);
            for (uint16_t h : {s.tu[0], s.tu[1], s.tu[2], s.tv[0], s.tv[1], s.tv[2], s.uv[0], s.uv[1], s.most, s.bulge}) ok = ok && (h & 0x7C00) != 0x7C00;   // infinite or no number
        }
    } else if (grows == kHdMapsMagic) {
        const uint32_t n = r.Get<uint32_t>();
        ok = !m.trees && !tex && m.name == "HAIR_MAPS" && n && n <= kHdMostFaces;
        for (uint32_t i = 0; ok && r.ok && i < n; ++i) m.hair.faces.push_back(r.Name());
        if (ok) r.Many(&m.hair.maps, (uint64_t)n * kHdFaceMap);
    } else if (ok && !lods) {
        ok = grows == kHdFurMagic && !m.trees && !tex && !m.name.compare(0, 4, "FUR_");   // nothing else may be without a version to draw
        const uint32_t bones = r.Get<uint32_t>(), subs = r.Get<uint32_t>(), blades = r.Get<uint32_t>();
        ok = ok && bones && bones <= 256 && subs && subs <= 64 && blades && blades <= kHdMostBlades;
        if (ok) { r.Many(&m.fur.bones, (uint64_t)bones * 12); r.Many(&m.fur.subs, subs); r.Many(&m.fur.blades, blades); }
        for (const HdFur::Sub& s : m.fur.subs) ok = ok && s.part < 64 && s.first <= blades && s.count <= blades - s.first;
        for (const HdBlade& b : m.fur.blades) ok = ok && b.bone[0] < bones && b.bone[1] < bones && b.bone[2] < bones && b.bone[3] < bones && b.w[0] + b.w[1] + b.w[2] <= 65535 && std::isfinite(b.pos[0] + b.pos[1] + b.pos[2]);
        for (float f : m.fur.bones) ok = ok && std::isfinite(f);
    } else if (ok && r.ok && r.left) {
        const uint32_t what = r.Get<uint32_t>();
        ok = what == kHdBindMagic || what == kHdHingeMagic;
        if (what == kHdHingeMagic) for (HdLod& l : m.lods) {
            const uint32_t n = r.Get<uint32_t>();
            ok = ok && n <= kHdMostDoors;
            if (ok) r.Many(&l.hinges, n);
            for (const HdHinge& h : l.hinges) ok = ok && h.firstSub <= l.subs.size() && h.subs <= l.subs.size() - h.firstSub && std::isfinite(h.x + h.z) && fabsf(h.turn) < 7;
        } else for (HdLod& l : m.lods) {
            if (ok) r.Many(&l.bind, l.v.size());
            for (const HdBind& b : l.bind) {
                int sum = 0;
                for (int k = 0; k < 8; ++k) { sum += b.w[k]; ok = ok && b.at[k] < m.origVtx; }
                ok = ok && abs(sum - 8192) <= 8;
            }
        }
    }
    if (!ok || !r.ok || r.left) { *why = "its contents do not fit together"; return false; }
    bool all = lods != 0;                   // in the game's materials: what it depends on (HdGpu::bits)
    for (const HdLod& l : m.lods) for (uint32_t part : l.game) all = all && part != 0;
    if (all) m.inside = Inside(m);
    *out = std::move(m);
    return true;
}

uint32_t HdCrc(const uint8_t* p, size_t n) { return Crc(p, n); }
bool HdReadTexture(const wchar_t* path, HdTexture* out, std::string* why) {
    std::vector<uint8_t> pay;
    if (!Payload(path, kHdTexMagic, &pay, why)) return false;
    Reader r = {pay.data(), pay.size()};
    HdTexture t;
    t.r = r.Get<TexRecord>();
    t.r.name[63] = 0;
    if (!r.ok || !t.r.w || !t.r.h || !t.r.levels || t.r.bytes != r.left) { *why = "its contents do not fit together"; return false; }
    r.Many(&t.bytes, r.left);
    t.r.id = HdTexId(t.r.name);
    *out = std::move(t);
    return true;
}

void HdOpen(const wchar_t* folder) {
    HdClose();
    g_folder = folder;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_folder + L"\\meshes\\*.g2hd").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string n;
        for (const wchar_t* c = fd.cFileName; *c && *c != L'.'; ++c) n += *c >= L'a' && *c <= L'z' ? (char)(*c - 32) : (char)*c;
        if (n.size() < 64) g_files[n] = false;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (g_files.empty()) return;
    RLog("high detail: %zu models in the pack", g_files.size());
    g_looked = false;
    g_thread = std::thread(Work);
}
bool HdHas(const char* name) { std::lock_guard<std::mutex> l(g_lock); return g_files.count(name) != 0; }
int HdFiles() { std::lock_guard<std::mutex> l(g_lock); return (int)g_files.size(); }
void HdWant(const char* name) {
    std::lock_guard<std::mutex> l(g_lock);
    auto it = g_files.find(name);
    if (it != g_files.end()) Ask(it, true);
}
void HdWantAll() {
    std::lock_guard<std::mutex> l(g_lock);
    for (auto it = g_files.begin(); it != g_files.end(); ++it) Ask(it, false);
}
bool HdTake(HdModel* out, std::vector<HdTexture>* tex) {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_done.empty()) return false;
    *out = std::move(g_done.front().m);
    *tex = std::move(g_done.front().tex);
    g_done.pop_front();
    g_trees.erase(out->name);
    return true;
}
bool HdTreesBusy() { std::lock_guard<std::mutex> l(g_lock); return !g_looked || !g_trees.empty(); }
void HdClose() {
    { std::lock_guard<std::mutex> l(g_lock); g_stop = true; }
    g_wake.notify_all();
    if (g_thread.joinable()) g_thread.join();
    g_stop = g_working = false;
    g_looked = true;
    g_trees.clear();
    g_files.clear(); g_queue.clear(); g_done.clear(); g_texOut.clear();
}
}  // namespace g2r
