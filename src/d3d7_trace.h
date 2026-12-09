// [Debug] TraceD3D7=1: records which DirectDraw 7 / Direct3D 7 methods the game calls on GOG's wrapper and
// with which values (FVFs, render states, surface descriptions, lock flags), to size our own D3D7.
// Works by patching the vtables of the objects GOG's wrapper returns: counting thunks for every slot,
// C detours for the few methods whose arguments or results matter. Never changes a result.
#pragma once
#include <stdint.h>

// Patches obj's vtable (once per vtable). names[i] is slot i's method name. Returns false if already wrapped.
bool TraceWrap(void* obj, const char* iface, const char* const* names, int n);
uint32_t TraceCount(const char* iface, const char* method);   // summed over every vtable of that interface
void TraceDump(const char* reason);                              // writes all non-zero counts and value histograms
// Swaps DirectDrawCreate/DirectDrawCreateEx in the forwarding table for tracing versions (fn = g_fn).
void TraceInstallExports(void** fn);
