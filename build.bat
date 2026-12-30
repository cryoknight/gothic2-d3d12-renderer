@echo off
rem Builds g2hook ddraw.dll (32-bit) into build\. "build.bat install" also installs it into ..\system
rem (only while Gothic2.exe is closed); GOG's ddraw.dll is kept as ddraw.dll.gog-backup and loaded as ddraw_gog.dll.
setlocal
set ROOT=%~dp0
set GAME=%ROOT%..\system\
call "%ROOT%build_render.bat" || ( echo g2render.exe build failed & exit /b 1 )
call "%~dp0tools\vsenv.bat" || exit /b 1
python -I "%ROOT%tools\gen_stubs.py" "%WindowsSdkDir%Include\10.0.26100.0\um" "%ROOT%src\d3d7" >nul || exit /b 1
if not exist "%ROOT%build" mkdir "%ROOT%build"
pushd "%ROOT%build"
cl /nologo /MP /O2 /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%src\g2hook.cpp" "%ROOT%src\common.cpp" "%ROOT%src\build_id.cpp" "%ROOT%src\hook.cpp" "%ROOT%src\autotest.cpp" "%ROOT%src\g2hook_init.cpp" "%ROOT%src\engine_probe.cpp" "%ROOT%src\exports_resolve.cpp" "%ROOT%src\crash_log.cpp" "%ROOT%src\frame_profile.cpp" "%ROOT%src\d3d7_trace.cpp" ^
   "%ROOT%src\renderer_mode.cpp" "%ROOT%src\d3d7\exports7.cpp" "%ROOT%src\d3d7\ddraw7.cpp" "%ROOT%src\d3d7\d3d7.cpp" "%ROOT%src\d3d7\fvf.cpp" "%ROOT%src\d3d7\pixfmt.cpp" ^
   "%ROOT%src\d3d7\window.cpp" "%ROOT%src\snapshot.cpp" "%ROOT%src\gog_snapshot.cpp" "%ROOT%src\d3d7\video_scale.cpp" "%ROOT%src\iat.cpp" "%ROOT%src\focus_guard.cpp" "%ROOT%src\draw_origin.cpp" "%ROOT%src\even_run.cpp" "%ROOT%src\camera_trace.cpp" "%ROOT%src\input_trace.cpp" "%ROOT%src\input_hook.cpp" "%ROOT%src\diagonal.cpp" "%ROOT%src\camera_smooth.cpp" "%ROOT%src\world_dump.cpp" "%ROOT%src\world_extract.cpp" "%ROOT%src\world_trees.cpp" "%ROOT%src\water_probe.cpp" "%ROOT%src\model_probe.cpp" "%ROOT%src\texture_feed.cpp" "%ROOT%src\render_link.cpp" "%ROOT%src\world_frame.cpp" "%ROOT%src\settings.cpp" "%ROOT%src\creature_range.cpp" "%ROOT%src\loot_armor.cpp" "%ROOT%src\experience.cpp" "%ROOT%src\settings_screen.cpp" "%ROOT%src\menu_art.cpp" "%ROOT%src\sky_state.cpp" "%ROOT%src\camera_view.cpp" "%ROOT%src\world_light.cpp" "%ROOT%src\vob_probe.cpp" "%ROOT%src\vob_mesh.cpp" "%ROOT%src\model_mesh.cpp" "%ROOT%src\model_frame.cpp" "%ROOT%src\vob_frame.cpp" "%ROOT%src\preview_frame.cpp" "%ROOT%src\effect_frame.cpp" "%ROOT%src\dyn_lights.cpp" "%ROOT%src\ray_vobs.cpp" "%ROOT%src\window_state.cpp" "%ROOT%src\doors.cpp" "%ROOT%src\cauldron.cpp" "%ROOT%src\painted_windows.cpp" "%ROOT%src\probe1e.cpp" "%ROOT%src\rd\renderer.cpp" "%ROOT%src\rd\formats.cpp" ^
   /LD /Fe:ddraw.dll /link /DEF:"%ROOT%ddraw.def" /MACHINE:X86 /LARGEADDRESSAWARE /MAP:ddraw.map user32.lib gdi32.lib dxguid.lib d3d12.lib dxgi.lib
if errorlevel 1 ( popd & exit /b 1 )
popd
if not "%1"=="install" exit /b 0
tasklist /FI "IMAGENAME eq Gothic2.exe" | %SystemRoot%\System32\find.exe /I "Gothic2.exe" >nul && ( echo Gothic2.exe is running - close it first. & exit /b 1 )
python -I "%ROOT%tools\backup.py" once "%GAME%ddraw.dll" "%GAME%ddraw.dll.gog-backup" >nul || exit /b 1
copy /y "%GAME%ddraw.dll.gog-backup" "%GAME%ddraw_gog.dll" >nul || exit /b 1
copy /y "%ROOT%build\ddraw.dll" "%GAME%ddraw.dll" >nul || exit /b 1
copy /y "%ROOT%build\g2render.exe" "%GAME%g2render.exe" >nul || exit /b 1
for %%f in (nvngx_dlss nvngx_dlssg amd_fidelityfx_loader_dx12 amd_fidelityfx_upscaler_dx12 amd_fidelityfx_framegeneration_dx12) do (
  if exist "%ROOT%build\%%f.dll" copy /y "%ROOT%build\%%f.dll" "%GAME%%%f.dll" >nul
)
if not exist "%GAME%gothic_d3d12.ini" (
  > "%GAME%gothic_d3d12.ini" echo [Debug]
  >> "%GAME%gothic_d3d12.ini" echo EngineProbe=1
  >> "%GAME%gothic_d3d12.ini" echo ProbeEveryFrames=300
  >> "%GAME%gothic_d3d12.ini" echo [Renderer]
  >> "%GAME%gothic_d3d12.ini" echo Mode=d3d12
  >> "%GAME%gothic_d3d12.ini" echo VSync=1
)
python -I "%ROOT%tools\exeinfo.py" "%GAME%Gothic2.exe" | %SystemRoot%\System32\find.exe "g2_26fix" >nul || echo WARNING: Gothic2.exe is not 2.6 fix - g2hook will only pass through.
echo Installed g2hook ddraw.dll. Restore GOG's: uninstall.bat
