#include "hook.h"
#include "common.h"
#include <string.h>

namespace {
struct Hook { uintptr_t target; uint8_t original[16]; size_t len; };
Hook g_hooks[64];
int g_count = 0;

bool WriteCode(uintptr_t at, const uint8_t* bytes, size_t n) {
    DWORD old;
    if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, bytes, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
    return true;
}
}  // namespace

bool InstallJmpHook(uintptr_t target, void* detour, const uint8_t* expected, size_t len, void** trampoline) {
    if (len < 5 || len > sizeof(g_hooks[0].original) || g_count == (int)(sizeof(g_hooks) / sizeof(g_hooks[0]))) {
        Log("hook %08X: bad length %u", (unsigned)target, (unsigned)len);
        return false;
    }
    if (memcmp((const void*)target, expected, len) != 0) {
        const uint8_t* p = (const uint8_t*)target;
        Log("hook %08X: prologue mismatch (found %02X %02X %02X %02X %02X %02X) - not hooked",
            (unsigned)target, p[0], p[1], p[2], p[3], p[4], p[5]);
        return false;
    }
    auto tramp = (uint8_t*)VirtualAlloc(nullptr, len + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return false;
    memcpy(tramp, expected, len);
    tramp[len] = 0xE9;
    *(int32_t*)(tramp + len + 1) = (int32_t)(target + len - (uintptr_t)(tramp + len + 5));

    uint8_t patch[16];
    patch[0] = 0xE9;
    *(int32_t*)(patch + 1) = (int32_t)((uintptr_t)detour - (target + 5));
    for (size_t i = 5; i < len; ++i) patch[i] = 0x90;
    Hook& h = g_hooks[g_count];
    h.target = target; h.len = len; memcpy(h.original, expected, len);
    *trampoline = tramp;   // set before patching: the detour may run as soon as the jmp is written
    if (!WriteCode(target, patch, len)) { *trampoline = nullptr; VirtualFree(tramp, 0, MEM_RELEASE); return false; }
    ++g_count;
    return true;
}

int HookCount() { return g_count; }

void RemoveAllHooks() {
    for (int i = g_count - 1; i >= 0; --i) WriteCode(g_hooks[i].target, g_hooks[i].original, g_hooks[i].len);
    g_count = 0;   // trampolines are leaked on purpose: a thread may still be executing one
}

bool InstallHookSet(const HookSpec* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (s[i].len < 5 || s[i].len > sizeof(g_hooks[0].original) || memcmp((const void*)s[i].target, s[i].prologue, s[i].len)) {
            const uint8_t* p = (const uint8_t*)s[i].target;
            Log("hook set: %s %08X prologue mismatch (found %02X %02X %02X %02X %02X %02X) - none of the %u hooks installed",
                s[i].name, (unsigned)s[i].target, p[0], p[1], p[2], p[3], p[4], p[5], (unsigned)n);
            return false;
        }
    }
    if (g_count + n > sizeof(g_hooks) / sizeof(g_hooks[0])) return false;
    int start = g_count;
    for (size_t i = 0; i < n; ++i) {
        if (!InstallJmpHook(s[i].target, s[i].detour, s[i].prologue, s[i].len, s[i].trampoline)) {
            for (int k = g_count - 1; k >= start; --k) WriteCode(g_hooks[k].target, g_hooks[k].original, g_hooks[k].len);
            g_count = start;
            for (size_t k = 0; k < n; ++k) *s[k].trampoline = nullptr;
            Log("hook set: %s failed to install - rolled back", s[i].name);
            return false;
        }
    }
    return true;
}
