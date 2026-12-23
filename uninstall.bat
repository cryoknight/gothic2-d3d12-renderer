@echo off
rem Restores GOG's ddraw.dll. The exe (2.6 fix + 4GB) is left as is.
setlocal
set GAME=%~dp0..\system\
tasklist /FI "IMAGENAME eq Gothic2.exe" | %SystemRoot%\System32\find.exe /I "Gothic2.exe" >nul && ( echo Gothic2.exe is running - close it first. & exit /b 1 )
if not exist "%GAME%ddraw.dll.gog-backup" ( echo No ddraw.dll.gog-backup found - nothing to restore. & exit /b 1 )
copy /y "%GAME%ddraw.dll.gog-backup" "%GAME%ddraw.dll" >nul || exit /b 1
if exist "%GAME%ddraw_gog.dll" del "%GAME%ddraw_gog.dll"
if exist "%GAME%g2render.exe" del "%GAME%g2render.exe"
for %%f in (nvngx_dlss nvngx_dlssg amd_fidelityfx_loader_dx12 amd_fidelityfx_upscaler_dx12 amd_fidelityfx_framegeneration_dx12) do if exist "%GAME%%%f.dll" del "%GAME%%%f.dll"
echo Restored GOG's ddraw.dll.
if exist "%GAME%Gothic2.exe.v27-backup" ( echo To go back to the original GOG 2.7 exe: copy "%GAME%Gothic2.exe.v27-backup" "%GAME%Gothic2.exe" ) else ( echo To go back to GOG 2.7: GOG Galaxy - Manage installation - Verify / Repair )
echo ^(OU.BIN/OU.CSL in _work\Data\Scripts\CONTENT\CUTSCENE are copies for the 2.6 exe; harmless to keep.^)
