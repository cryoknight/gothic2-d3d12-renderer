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
