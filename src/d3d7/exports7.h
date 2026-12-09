// ddraw.dll exports served by our Direct3D 12 renderer ([Renderer] Mode=d3d12).
#pragma once

// Replaces DirectDrawCreateEx and the four DirectDrawEnumerate* entries of fn[kExportCount] (indices as in
// exports_resolve.cpp) with ours; every other entry keeps forwarding.
void InstallOwnExports(void** fn);
