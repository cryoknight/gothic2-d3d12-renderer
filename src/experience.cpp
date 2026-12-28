#include "experience.h"
#include "common.h"
#include "g2_addresses.h"
#include <string.h>

namespace {
constexpr uint8_t kNumber = 64, kVariable = 65, kStore = 9, kMultiply = 21, kJump = 75, kNothing = 45;   // as in tools/daedalus.py
constexpr char kFunction[] = "B_GIVEPLAYERXP";
int g_times = 5;
bool g_installed = false, g_refused = false, g_dirty = true;
int g_function = -1;
uint32_t g_at = 0;                                           // where it begins in the code
uint8_t g_stub[kXpStub];

uint8_t* Put(uint8_t* p, uint8_t op) { *p = op; return p + 1; }
uint8_t* Put(uint8_t* p, uint8_t op, uint32_t v) { *p = op; memcpy(p + 1, &v, 4); return p + 5; }
void Write(uint8_t* to, uint32_t at, uint32_t param, int n) {
    Put(Put(Put(Put(Put(Put(to, kVariable, param), kStore), kNumber, (uint32_t)n), kVariable, param), kMultiply), kJump, at + 6);
}

struct Scripts { uint8_t* code; size_t size; uint8_t** symbols; int count; };
bool Read(Scripts* s) {
    const uint8_t* const parser = (const uint8_t*)g2::Var_Parser;
    s->code = *(uint8_t**)(parser + g2::Parser_Code);
    s->size = *(uint32_t*)(parser + g2::Parser_CodeSize);
    s->symbols = *(uint8_t***)(parser + g2::Parser_Symbols);
    s->count = *(int*)(parser + g2::Parser_SymbolCount);
    return s->code && s->size && s->symbols && s->count > 1;
}
// 1: every reward goes through the stub now; 0: these scripts are not the known ones; -1: they cannot be read, as while they load
int Apply(const Scripts& s) {
    __try {
        for (int i = 0; i + 1 < s.count; ++i) {
            const uint8_t* const symbol = s.symbols[i];
            if (!symbol) return -1;
            const char* const name = *(const char**)(symbol + g2::Symbol_Name);
            if (!name || strcmp(name, kFunction)) continue;
            const uint32_t kind = *(uint32_t*)(symbol + g2::Symbol_Kind);
            if ((kind & 0xFFF) != 1 || (kind >> 12 & 15) != 5) return 0;    // a function with one parameter, the next symbol
            g_function = i;
            g_at = *(uint32_t*)(symbol + g2::Symbol_Content);
            return XpHook(s.code, s.size, *(uint32_t*)(symbol + g2::Symbol_Content), (uint32_t)i + 1, g_stub, g_times);
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}  // namespace

bool XpHook(uint8_t* code, size_t size, uint32_t at, uint32_t param, uint8_t* stub, int n) {
    if (!code || size < 6 || at > size - 6) return false;
    uint8_t known[kXpStub];
    Write(known, at, param, 1);
    const uint32_t mine = (uint32_t)((uintptr_t)stub - (uintptr_t)code);     // the engine adds it to where the code begins, and looks at no bounds
    if (code[at] == kJump) {
        uint32_t to;
        memcpy(&to, code + at + 1, 4);
        if (to != mine) {                                                    // patched on disk? The number at 7 may be any
            if (size < kXpStub || to > size - kXpStub || memcmp(code + to, known, 7) || memcmp(code + to + 11, known + 11, kXpStub - 11)) return false;
        }
    } else if (memcmp(code + at, known, 6)) return false;
    Write(stub, at, param, n);
    *Put(code + at, kJump, mine) = kNothing;
    return true;
}

bool XpHooked(const uint8_t* code, size_t size, uint32_t at, const uint8_t* stub) {
    uint32_t to;
    if (!code || size < 6 || at > size - 6 || code[at] != kJump) return false;
    memcpy(&to, code + at + 1, 4);
    return to == (uint32_t)((uintptr_t)stub - (uintptr_t)code);
}

int ExperienceTimes() { return g_times; }
void ExperienceSet(int times) {
    times = times < 1 ? 1 : times > 10 ? 10 : times;
    if (times != g_times) g_dirty = true;
    g_times = times;
}
int ExperienceFunction() { return g_function; }
bool ExperienceWorks() { return g_installed && !g_refused; }

void ExperienceInstall() {
    g_installed = !memcmp((const void*)g2::Parser_JumpCase, g2::Parser_JumpCase_head, sizeof(g2::Parser_JumpCase_head)) &&
                  !memcmp((const void*)g2::Parser_SetPosition, g2::Parser_SetPosition_head, sizeof(g2::Parser_SetPosition_head));
    if (!g_installed) Log("experience: OFF, the game's script code is not the known one");
}

void ExperienceOnFrame() {
    static Scripts was = {};
    static uint64_t tried = 0;
    Scripts now;
    if (!g_installed || !Read(&now)) return;
    if (!memcmp(&now, &was, sizeof(now)) && !g_dirty && (g_refused || XpHooked(now.code, now.size, g_at, g_stub))) return;
    if (GetTickCount64() - tried < 200) return;                              // they may be loading
    tried = GetTickCount64();
    const int r = Apply(now);
    if (r < 0) return;
    g_dirty = false;
    was = now;
    g_refused = !r;
    if (r) Log("experience: times %d", g_times);
    else Log("experience: OFF, these scripts have another %s", kFunction);
}
