#include "build_id.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

ExeBuild IdentifyChecksum(uint32_t checksum) {
    switch (checksum) {
    case 0x008A3E89: return ExeBuild::G2_26Fix;
    case 0x008A3EA9: return ExeBuild::G2_26Fix4GB;
    default: return ExeBuild::Unknown;
    }
}

uint32_t LoadedExeChecksum() {
    auto base = (const uint8_t*)GetModuleHandleW(nullptr);
    auto dos = (const IMAGE_DOS_HEADER*)base;
    auto nt = (const IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
    return nt->OptionalHeader.CheckSum;
}

const char* BuildName(ExeBuild b) {
    switch (b) {
    case ExeBuild::G2_26Fix: return "g2_26fix";
    case ExeBuild::G2_26Fix4GB: return "g2_26fix_4gb";
    default: return "unknown";
    }
}
