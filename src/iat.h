// Import-table patching for functions Gothic2.exe imports by name (Bink, user32 focus calls).
#pragma once
#include "common.h"

// Replaces mod's import of dll!name (dll matched case-insensitively) with fn; *orig receives the previous entry.
// False, with nothing changed, if mod does not import that function by name.
bool PatchImport(HMODULE mod, const char* dll, const char* name, void* fn, void** orig);
