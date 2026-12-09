// One-time g2hook start-up: identify the exe, install engine hooks only on 2.6 fix.
#pragma once
#include <stdint.h>

void G2HookInitWithChecksum(uint32_t checksum);
