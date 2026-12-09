#include "g2hook_init.h"
#include "build_id.h"
#include "common.h"
#include "engine_probe.h"
#include "crash_log.h"

void G2HookInitWithChecksum(uint32_t checksum) {
    InstallCrashLog();
    ExeBuild b = IdentifyChecksum(checksum);
    if (b == ExeBuild::Unknown) {
        Log("g2hook: unsupported exe checksum 0x%08X - pass-through", checksum);
        return;
    }
    Log("g2hook: exe checksum 0x%08X build %s", checksum, BuildName(b));
    if (IniInt("Debug", "EngineProbe", 1)) EngineProbeInstall();
}
