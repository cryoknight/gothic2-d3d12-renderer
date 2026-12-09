# Gothic II D3D12 renderer (in progress)

Design: `docs/2026-12-08-gothic2-d3d12-renderer-design.md`. Current phase: 0 (engine probe; the game still renders through GOG's wrapper).

## Install (game closed)
1. Install the community patch **Gothic2_fix-2.6.0.0-rev2** into the game folder.
2. Run `install.bat`. It backs up the GOG 2.7 exe (`system\Gothic2.exe.v27-backup`), applies the 4GB flag,
   verifies the engine addresses, and installs `system\ddraw.dll` (GOG's is kept as `ddraw.dll.gog-backup`
   and loaded as `ddraw_gog.dll`).

Installed files: `system\ddraw.dll`, `system\ddraw_gog.dll`, `system\gothic_d3d12.ini`; log: `system\gothic_d3d12.log`
(overwritten each launch). Save-game backups: `backups\saves-*.zip`.

## Uninstall (game closed)
`uninstall.bat` restores GOG's ddraw.dll. To restore the GOG 2.7 exe, copy `Gothic2.exe.v27-backup` over `Gothic2.exe`.

## Tests
`run_tests.bat` (Python tool tests + C++ tests).
