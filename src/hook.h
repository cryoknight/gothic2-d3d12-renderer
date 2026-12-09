// Inline jmp hooks with verified prologues.
#pragma once
#include <stdint.h>
#include <stddef.h>

// Hooks `target`: checks its first `len` bytes equal `expectedPrologue` (len >= 5, whole position-independent
// instructions, see tools/verify_addresses.py), copies them into an executable trampoline followed by
// `jmp target+len`, then patches target with `jmp detour` (+ NOPs). *trampoline receives the trampoline
// (call it to run the original). Returns false and changes nothing on mismatch.
bool InstallJmpHook(uintptr_t target, void* detour, const uint8_t* expectedPrologue, size_t len, void** trampoline);
int HookCount();
// Restores every hooked prologue.
void RemoveAllHooks();

// A set of hooks installed together: all of them or none (prologues are all checked before any is written).
struct HookSpec { uintptr_t target; void* detour; const uint8_t* prologue; size_t len; void** trampoline; const char* name; };
bool InstallHookSet(const HookSpec* specs, size_t n);
