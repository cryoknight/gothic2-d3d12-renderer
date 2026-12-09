// Resolves the 14 forwarded ddraw exports: GOG's wrapper first, the system ddraw.dll per missing export, and a
// stub returning DDERR_GENERIC (with the export's stdcall argument size) when neither has it.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

const int kExportCount = 14;
extern const char* const kExportNames[kExportCount];
extern const int kExportArgBytes[kExportCount];

// target/sys may be null. Fills out[kExportCount]; never leaves an entry null.
void ResolveExports(HMODULE target, HMODULE sys, void** out);

// Runs an init function once. Other threads wait for it; a call from the init thread itself (re-entry, e.g.
// GOG's wrapper calling our exports while we load it) returns at once instead of deadlocking.
class ReentrantOnce {
public:
    void Run(void (*fn)());
private:
    static BOOL CALLBACK Cb(PINIT_ONCE, PVOID ctx, PVOID*);
    INIT_ONCE once_ = INIT_ONCE_STATIC_INIT;
    volatile DWORD initThread_ = 0;
    void (*fn_)() = nullptr;
};
// Fills out[kExportCount] with the DDERR_GENERIC stubs (what every export does before resolution).
void FailExports(void** out);
