#include "hd_textures.h"
#include <windows.h>
#include <string.h>
#include <wrl/client.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "device.h"
#include "hd_pack.h"
#include "log.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
struct Part {                                            // one texture, ready to be copied
    ComPtr<ID3D12Resource> res, up;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp[16];
    UINT levels = 0, width = 0;
    uint64_t bytes = 0;
};
struct HdTex {
    std::string name;
    bool inPack = false, failed = false, asked = false;
    bool wanted = false, leaving = false;                // drawn this frame without being here; making room: fades, then goes
    float away = 0;                                      // from the camera, where it was last drawn
    uint64_t fileBytes = 0, lastUse = 0, bytes = 0;
    ComPtr<ID3D12Resource> color, relief;
    UINT slot = 0, width = 0;
    float share = 0;
};
namespace {
constexpr uint64_t kMost = 4ull << 30, kCopyPerFrame = 16ull << 20;
constexpr uint32_t kFramesInFlight = 3, kUnusedFrames = 300;
constexpr float kFade = 0.5f, kKeepWhenOff = 5;
constexpr size_t kAskedAtOnce = 16;                      // so that what comes near later does not wait for all the rest
struct Done { HdTex* t; Part color, relief; std::string why; };
std::map<std::string, HdTex> g_all;                      // never erased: others keep pointers
std::vector<HdTex*> g_there, g_wanted;
std::vector<ComPtr<ID3D12Resource>> g_old[kFramesInFlight];
std::wstring g_folder;
std::mutex g_lock;
std::condition_variable g_wake;
std::deque<HdTex*> g_queue;
std::deque<Done> g_done;
std::thread g_thread;
bool g_stop = false, g_on = false, g_fullSaid = false;
uint64_t g_bytes = 0, g_expected = 0, g_limitSet = 0, g_limit = kMost, g_frame = 0;
float g_off = 0;
UINT g_working = 0;
int g_files = 0, g_complaints = 0;

bool Make(const HdTexture& t, Part* o) {
    const TexRecord& r = t.r;
    const bool block = r.fmt == G2TEX_BC5 || r.fmt == G2TEX_BC7;
    const DXGI_FORMAT f = r.fmt == G2TEX_BC5 ? DXGI_FORMAT_BC5_UNORM : r.fmt == G2TEX_BC7 ? DXGI_FORMAT_BC7_UNORM : r.fmt == G2TEX_BGRA8 ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_UNKNOWN;
    if (f == DXGI_FORMAT_UNKNOWN || r.w > 16384 || r.h > 16384 || r.levels > 15 || (block && ((r.w | r.h) & 3))) return false;
    uint32_t most = 1;
    while ((r.w | r.h) >> most) ++most;
    if (r.levels > most) return false;
    uint64_t want = 0;
    for (uint32_t l = 0; l < r.levels; ++l) {
        const uint64_t w = (std::max)(1u, r.w >> l), h = (std::max)(1u, r.h >> l);
        want += block ? (w + 3) / 4 * ((h + 3) / 4) * 16 : w * h * 4;
    }
    if (want != t.bytes.size()) return false;
    D3D12_RESOURCE_DESC d = {};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = r.w; d.Height = r.h; d.DepthOrArraySize = 1; d.MipLevels = (UINT16)r.levels;
    d.Format = f; d.SampleDesc.Count = 1;
    UINT rows[16]; UINT64 rowBytes[16], total = 0;
    Device()->GetCopyableFootprints(&d, 0, r.levels, 0, o->fp, rows, rowBytes, &total);
    const D3D12_HEAP_PROPERTIES vram = {D3D12_HEAP_TYPE_DEFAULT}, up = {D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC b = {};
    b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; b.Width = total; b.Height = b.DepthOrArraySize = b.MipLevels = 1; b.SampleDesc.Count = 1; b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(Device()->CreateCommittedResource(&vram, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&o->res))) ||
        FAILED(Device()->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&o->up)))) return false;
    uint8_t* p = nullptr;
    if (FAILED(o->up->Map(0, nullptr, (void**)&p))) return false;
    const uint8_t* s = t.bytes.data();
    for (uint32_t l = 0; l < r.levels; ++l)
        for (UINT y = 0; y < rows[l]; ++y, s += rowBytes[l]) memcpy(p + o->fp[l].Offset + (size_t)y * o->fp[l].Footprint.RowPitch, s, (size_t)rowBytes[l]);
    o->up->Unmap(0, nullptr);
    o->levels = r.levels; o->width = r.w; o->bytes = total;
    return true;
}
void Work() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        Done d = {};
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_wake.wait(l, [] { return g_stop || (!g_queue.empty() && g_done.size() < 8); });
            if (g_stop) return;
            d.t = g_queue.front();
            g_queue.pop_front();
            ++g_working;
        }
        const std::string& n = d.t->name;
        const std::wstring base = g_folder + L"\\textures\\" + std::wstring(n.begin(), n.end());
        HdTexture x;
        if (HdReadTexture((base + L".g2t").c_str(), &x, &d.why)) {
            if (n != x.r.name) d.why = "it holds " + std::string(x.r.name);
            else if (!Make(x, &d.color)) d.why = "refused";
        }
        if (d.why.empty() && GetFileAttributesW((base + L"#R.g2t").c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::string why;                             // without its relief it is still an enlarged picture
            if (!HdReadTexture((base + L"#R.g2t").c_str(), &x, &why) || n + "#R" != x.r.name || !Make(x, &d.relief)) d.relief = {};
        }
        std::lock_guard<std::mutex> l(g_lock);
        --g_working;
        g_done.push_back(std::move(d));
    }
}
void Drop(HdTex* t, UINT frame) {
    g_old[frame].push_back(std::move(t->color)); g_old[frame].push_back(std::move(t->relief));
    t->color.Reset(); t->relief.Reset();
    g_bytes -= t->bytes; t->bytes = 0; t->share = 0; t->asked = t->leaving = false;
}
// Room for what is wanted, nearest first; what was not seen for longest, or is much farther away, goes for it.
void Share() {
    uint64_t leaving = 0;
    for (const HdTex* t : g_there) if (t->leaving) leaving += t->bytes;
    auto out = [&](float nearer) {                       // false: nothing is less important than something so far away
        HdTex* w = nullptr;
        auto rank = [](const HdTex* t) { return t->lastUse + kUnusedFrames < g_frame ? 1e12f + (float)(g_frame - t->lastUse) : t->away; };
        for (HdTex* t : g_there) if (!t->leaving && (!w || rank(t) > rank(w))) w = t;
        if (!w || rank(w) <= nearer * 1.5f + 1000) return false;
        w->leaving = true; leaving += w->bytes;
        return true;
    };
    std::sort(g_wanted.begin(), g_wanted.end(), [](const HdTex* a, const HdTex* b) { return a->away < b->away; });
    size_t waiting;
    { std::lock_guard<std::mutex> l(g_lock); waiting = g_queue.size(); }
    for (HdTex* t : g_wanted) {
        t->wanted = false;
        if (!g_on || waiting >= kAskedAtOnce) continue;
        bool room = true;
        while (room && g_bytes + g_expected + t->fileBytes > g_limit + leaving) room = out(t->away);
        if (g_bytes + g_expected + t->fileBytes > g_limit) {   // not yet, or not at all: nothing farther gets it instead
            if (!room && !g_fullSaid) { RLog("high detail: %llu MB of textures are the most here - farther ones stay as the game has them", (unsigned long long)(g_limit >> 20)); g_fullSaid = true; }
            waiting = kAskedAtOnce;
            continue;
        }
        t->asked = true;
        g_expected += t->fileBytes;
        ++waiting;
        { std::lock_guard<std::mutex> l(g_lock); g_queue.push_back(t); }
        g_wake.notify_one();
    }
    g_wanted.clear();
    // less room than before; a little over is left alone, or it would come and go
    while (g_bytes > g_limit + g_limit / 16 + leaving && out(-1000)) {}
}
void Copy(ID3D12GraphicsCommandList* cl, Part& p, UINT frame) {
    for (UINT l = 0; l < p.levels; ++l) {
        D3D12_TEXTURE_COPY_LOCATION s = {p.up.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, t = {p.res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        s.PlacedFootprint = p.fp[l]; t.SubresourceIndex = l;
        cl->CopyTextureRegion(&t, 0, 0, 0, &s, nullptr);
    }
    D3D12_RESOURCE_BARRIER b = {};
    b.Transition = {p.res.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    cl->ResourceBarrier(1, &b);
    g_old[frame].push_back(p.up);
}
void Measure() {                                         // the game and the other parts come first
    uint64_t used, budget, other;
    if (g_limitSet) { g_limit = g_limitSet; return; }
    if (!VideoMemory(&used, &budget, &other)) return;
    const int64_t free = (int64_t)budget - (int64_t)used - (512ll << 20);
    g_limit = (uint64_t)(std::max)((int64_t)0, (std::min)((int64_t)kMost, (int64_t)g_bytes + free));
}
}  // namespace

void HdTexOpen(const wchar_t* folder) {
    HdTexClose();
    g_folder = folder;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_folder + L"\\textures\\*.g2t").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string n;
        for (const wchar_t* c = fd.cFileName; *c; ++c) n += *c >= L'a' && *c <= L'z' ? (char)(*c - 32) : (char)*c;
        if (n.size() < 5 || n.size() > 67 || n.compare(n.size() - 4, 4, ".G2T")) continue;   // "x.g2t.new" matches too
        n.resize(n.size() - 4);
        const bool relief = n.size() > 2 && !n.compare(n.size() - 2, 2, "#R");
        if (relief) n.resize(n.size() - 2);
        HdTex& t = g_all[n];
        t.name = n;
        t.fileBytes += fd.nFileSizeLow;
        if (!relief) { t.inPack = true; ++g_files; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (!g_files) return;
    RLog("high detail: %d textures in the pack", g_files);
    g_thread = std::thread(Work);
}
int HdTexFiles() { return g_files; }
HdTex* HdTexFor(const char* name) {
    if (!name[0]) return nullptr;
    std::string n = name;
    for (char& c : n) if (c >= 'a' && c <= 'z') c -= 32;
    HdTex& t = g_all[n];
    if (t.name.empty()) t.name = n;                      // the other thread may be reading it
    return &t;
}
HdTexDraw HdTexUse(HdTex* t, uint32_t originalWidth, float away) {
    if (!t || !t->inPack) return {0, 0};
    t->away = t->lastUse == g_frame ? (std::min)(t->away, away) : away;
    t->lastUse = g_frame;
    if (t->color) {
        const uint32_t s = (uint32_t)(t->share * 31 + 0.5f);
        if (!s) return {0, 0};
        return {t->slot, s << kTexShareAt | (t->width >= originalWidth * 4 ? kTexFour : 0) | (t->relief ? kTexRelief : 0)};
    }
    if (g_on && !t->asked && !t->failed && !t->wanted) { t->wanted = true; g_wanted.push_back(t); }
    return {0, 0};
}
void HdTexFrame(ID3D12GraphicsCommandList* cl, bool on, float dt, const HdTexHeap& heap) {
    // Counted here, not by the caller's slot: 3 calls later the frame that may have used something is long done
    const UINT frame = (UINT)(++g_frame % kFramesInFlight);
    g_old[frame].clear();
    g_on = on;
    if (!g_files) return;
    if (g_limitSet || !g_wanted.empty() || g_frame % 10 == 1) Measure();
    Share();
    g_off = on ? 0 : g_off + (std::max)(0.0f, dt);
    const float step = dt > 0 ? dt / kFade : 0;
    for (size_t i = 0; i < g_there.size();) {
        HdTex* t = g_there[i];
        t->share = on && !t->leaving ? (std::min)(1.0f, t->share + step) : (std::max)(0.0f, t->share - step);
        if (t->share > 0 || (on ? !t->leaving : g_off < kKeepWhenOff)) { ++i; continue; }
        Drop(t, frame);
        g_there[i] = g_there.back(); g_there.pop_back();
    }
    if (!on) {                                           // what nobody has begun to read is not needed now
        std::lock_guard<std::mutex> l(g_lock);
        for (HdTex* t : g_queue) { t->asked = false; g_expected -= t->fileBytes; }
        g_queue.clear();
    }
    for (uint64_t copied = 0; copied < kCopyPerFrame;) {
        Done d;
        {
            std::lock_guard<std::mutex> l(g_lock);
            if (g_done.empty()) break;
            d = std::move(g_done.front());
            g_done.pop_front();
        }
        g_wake.notify_one();
        HdTex* t = d.t;
        g_expected -= t->fileBytes;
        if (d.why.empty() && !t->slot && !(t->slot = heap.pair())) d.why = "no slot is left";
        if (!d.why.empty()) {
            t->failed = true;
            if (++g_complaints <= 20) RLog("high detail: texture %s stays as the game has it: %s", t->name.c_str(), d.why.c_str());
            continue;
        }
        Copy(cl, d.color, frame);
        Device()->CreateShaderResourceView(d.color.res.Get(), nullptr, heap.at(t->slot));
        if (d.relief.res) Copy(cl, d.relief, frame);
        D3D12_SHADER_RESOURCE_VIEW_DESC none = {DXGI_FORMAT_R8G8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
        none.Texture2D.MipLevels = 1;
        Device()->CreateShaderResourceView(d.relief.res.Get(), d.relief.res ? nullptr : &none, heap.at(t->slot + 1));
        t->color = d.color.res; t->relief = d.relief.res; t->width = d.color.width;
        t->bytes = d.color.bytes + d.relief.bytes;
        t->share = 0;
        g_bytes += t->bytes;
        copied += t->bytes;
        g_there.push_back(t);
    }
}
void HdTexLimit(uint64_t bytes) { g_limitSet = bytes; g_fullSaid = false; g_limit = bytes ? bytes : kMost; }
void HdTexStats(uint32_t* there, uint64_t* bytes, bool* busy) {
    std::lock_guard<std::mutex> l(g_lock);
    *there = (uint32_t)g_there.size(); *bytes = g_bytes; *busy = g_working || !g_queue.empty() || !g_done.empty();
}
void HdTexClose() {
    { std::lock_guard<std::mutex> l(g_lock); g_stop = true; }
    g_wake.notify_all();
    if (g_thread.joinable()) g_thread.join();
    g_stop = false; g_working = 0;
    g_queue.clear(); g_done.clear(); g_there.clear(); g_wanted.clear(); g_off = 0;
    for (auto& o : g_old) o.clear();
    for (auto& kv : g_all) { HdTex& t = kv.second; const UINT slot = t.slot; const std::string n = t.name; t = {}; t.slot = slot; t.name = n; }
    g_bytes = g_expected = 0; g_files = g_complaints = 0; g_fullSaid = false;
}
void HdTexForgetSlots() { for (auto& kv : g_all) kv.second.slot = 0; }
}  // namespace g2r
