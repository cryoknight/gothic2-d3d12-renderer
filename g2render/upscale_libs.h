// What upscale.cpp has loaded, for framegen.cpp.
#pragma once
#include <windows.h>
#ifndef G2_NO_NGX
#include "nvsdk_ngx_helpers.h"
#endif
namespace g2r {
#ifndef G2_NO_NGX
NVSDK_NGX_Parameter* NgxParameters();      // null: no DLSS here
#endif
HMODULE FfxLoader();                       // null: not installed
}  // namespace g2r
