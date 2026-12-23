// g2hook shared helpers: log, ini, module directory.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

// Directory of the module containing this code (ddraw.dll in the game; the exe in tests), with trailing '\'.
const wchar_t* ModuleDir();
// Appends one line to <ModuleDir>\gothic_d3d12.log (truncated on first use per process), prefixed with [ms].
void Log(const char* fmt, ...);
#define LOG_ONCE(...) do { static bool _o = false; if (!_o) { _o = true; Log(__VA_ARGS__); } } while (0)
// Reads an integer from <ModuleDir>\gothic_d3d12.ini.
int IniInt(const char* section, const char* key, int def);
bool IniWrite(const char* section, const char* key, const char* value);   // one key; the rest of the file stays as it is
// Milliseconds from the high-resolution counter (GetTickCount moves in ~15.6 ms steps: too coarse for deadlines).
double NowMs();
// Reads a string from <ModuleDir>\gothic_d3d12.ini (def when missing); always NUL-terminated.
void IniStr(const char* section, const char* key, const char* def, char* out, unsigned outSize);
// A COM method we do not implement was called: logs "unimplemented <what>" once per name (any thread).
void Unimpl(const char* what);
uint32_t UnimplCount();   // distinct names logged so far
// Logs the formatted line only the first time that exact text is seen (any thread; at most 512 lines). True if logged.
bool LogDistinct(const char* fmt, ...);
// True when the foreground window belongs to this process.
bool ForegroundIsOurs();
