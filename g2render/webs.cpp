#include "webs.h"
#include <string.h>
#include <algorithm>
#include "hd_pack.h"
namespace g2r {
namespace {
const WebKind kKinds[] = {
    {"HD_WEB", {{0, 0, 1, 0.5f}, {1, 0, 0, 0.5f}}, false},                    // between two walls
    {"HD_WEB", {{0.5f, 0.5f, 0.75f, 1}, {1, 0.5f, 0.75f, 1}}, false},         // from a ceiling
    {"HD_WEB_WHEEL", {{0, 0, 0.5f, 1}, {0, 0, 0.5f, 1}}, true},               // a spider's wheel
    {"HD_WEB_WHEEL", {{0.5f, 0, 1, 1}, {0.5f, 0, 1, 1}}, true}};              // the same in an upper right corner
struct Known { const char* name; uint32_t print; int kind; };                 // print: CRC32 of the 32 x 32 level (pack.py --selftest compares them with the game's files)
const Known kKnown[] = {
    {"DECAL_MISC_SPIDERWEB", 0x13BBA4F1, 0}, {"OWDISPIDERWEB", 0x54425411, 0}, {"DECAL_MISC_SPIDERWEBHANG", 0x96A3F4C2, 1}, {"OWDISPIDERWEBHANG", 0x649588CF, 1},
    {"MODISPIDERSILK04", 0xF3F95A19, 1}, {"MODISPIDERSILK01", 0x405E4380, 2}, {"MODISPIDERSILK02", 0x54FEF1B8, 3}};
}  // namespace
int WebOf(const TexRecord& r, const uint8_t* payload) {
    if (r.name[0]) {
        for (const Known& k : kKnown) if (!_stricmp(k.name, r.name)) return k.kind;
        return -1;
    }
    if ((r.fmt != G2TEX_BC2 && r.fmt != G2TEX_BC3) || r.w != r.h || r.w < 32 || r.w > 1024) return -1;
    size_t at = 0;
    for (uint32_t l = 0; l < r.levels; ++l) {
        const uint32_t w = r.w >> l, blocks = (std::max)(1u, (w + 3) / 4);
        const size_t bytes = (size_t)blocks * blocks * 16;
        if (at + bytes > r.bytes) return -1;
        if (w == 32) {
            const uint32_t print = HdCrc(payload + at, bytes);
            for (const Known& k : kKnown) if (k.print == print) return k.kind;
            return -1;
        }
        at += bytes;
    }
    return -1;
}
const WebKind& WebKindAt(int web) { return kKinds[web]; }
}  // namespace g2r
