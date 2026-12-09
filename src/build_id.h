// Identifies the running Gothic2.exe by its PE header checksum.
#pragma once
#include <stdint.h>

enum class ExeBuild { Unknown, G2_26Fix, G2_26Fix4GB };

ExeBuild IdentifyChecksum(uint32_t checksum);
uint32_t LoadedExeChecksum();   // OptionalHeader.CheckSum of the process exe as mapped
inline ExeBuild IdentifyLoadedExe() { return IdentifyChecksum(LoadedExeChecksum()); }
const char* BuildName(ExeBuild b);
