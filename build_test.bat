@echo off
rem Builds and prepares the unit tests: build\test_g2hook.exe, plus build\fwd\ (our ddraw.dll + GOG's as ddraw_gog.dll).
setlocal
set ROOT=%~dp0
call "%ROOT%build.bat" || exit /b 1
call "%~dp0tools\vsenv.bat" || exit /b 1
pushd "%ROOT%build"
if not exist fwd mkdir fwd
copy /y ddraw.dll fwd\ddraw.dll >nul || ( popd & exit /b 1 )
copy /y "%ROOT%..\system\ddraw.dll.gog-backup" fwd\ddraw_gog.dll >nul || ( popd & exit /b 1 )
cl /nologo /MP /Od /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%tests\test_g2hook.cpp" "%ROOT%src\common.cpp" "%ROOT%src\build_id.cpp" "%ROOT%src\hook.cpp" "%ROOT%src\autotest.cpp" "%ROOT%src\g2hook_init.cpp" "%ROOT%src\engine_probe.cpp" "%ROOT%src\exports_resolve.cpp" "%ROOT%src\crash_log.cpp" "%ROOT%src\frame_profile.cpp" "%ROOT%src\d3d7_trace.cpp" "%ROOT%src\renderer_mode.cpp" "%ROOT%src\draw_origin.cpp" "%ROOT%src\camera_trace.cpp" "%ROOT%src\input_trace.cpp" "%ROOT%src\input_hook.cpp" "%ROOT%src\diagonal.cpp" "%ROOT%src\camera_smooth.cpp" "%ROOT%src\world_dump.cpp" "%ROOT%src\world_extract.cpp" "%ROOT%src\world_trees.cpp" "%ROOT%src\water_probe.cpp" "%ROOT%src\model_probe.cpp" "%ROOT%src\texture_feed.cpp" "%ROOT%src\render_link.cpp" "%ROOT%src\camera_view.cpp" "%ROOT%src\world_light.cpp" "%ROOT%src\vob_probe.cpp" "%ROOT%src\vob_mesh.cpp" "%ROOT%src\model_mesh.cpp" "%ROOT%src\model_frame.cpp" "%ROOT%src\vob_frame.cpp" "%ROOT%src\preview_frame.cpp" "%ROOT%src\effect_frame.cpp" "%ROOT%src\dyn_lights.cpp" "%ROOT%src\ray_vobs.cpp" "%ROOT%src\window_state.cpp" "%ROOT%src\cauldron.cpp" "%ROOT%src\painted_windows.cpp" "%ROOT%src\probe1e.cpp" "%ROOT%src\world_frame.cpp" "%ROOT%src\settings.cpp" "%ROOT%src\creature_range.cpp" "%ROOT%src\loot_armor.cpp" "%ROOT%src\experience.cpp" "%ROOT%src\settings_screen.cpp" "%ROOT%src\menu_art.cpp" "%ROOT%src\sky_state.cpp" "%ROOT%src\rd\renderer.cpp" "%ROOT%src\rd\formats.cpp" ^
   /Fe:test_g2hook.exe /link /MACHINE:X86 /INCREMENTAL:NO user32.lib gdi32.lib d3d12.lib dxgi.lib dxguid.lib
if errorlevel 1 ( popd & exit /b 1 )
cl /nologo /MP /Od /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%tests\test_rd.cpp" "%ROOT%src\common.cpp" "%ROOT%src\hook.cpp" "%ROOT%src\world_dump.cpp" "%ROOT%src\world_extract.cpp" "%ROOT%src\world_trees.cpp" "%ROOT%src\water_probe.cpp" "%ROOT%src\model_probe.cpp" "%ROOT%src\texture_feed.cpp" "%ROOT%src\render_link.cpp" "%ROOT%src\world_frame.cpp" "%ROOT%src\settings.cpp" "%ROOT%src\creature_range.cpp" "%ROOT%src\loot_armor.cpp" "%ROOT%src\experience.cpp" "%ROOT%src\settings_screen.cpp" "%ROOT%src\menu_art.cpp" "%ROOT%src\sky_state.cpp" "%ROOT%src\camera_view.cpp" "%ROOT%src\world_light.cpp" "%ROOT%src\vob_probe.cpp" "%ROOT%src\vob_mesh.cpp" "%ROOT%src\model_mesh.cpp" "%ROOT%src\model_frame.cpp" "%ROOT%src\vob_frame.cpp" "%ROOT%src\preview_frame.cpp" "%ROOT%src\effect_frame.cpp" "%ROOT%src\dyn_lights.cpp" "%ROOT%src\ray_vobs.cpp" "%ROOT%src\window_state.cpp" "%ROOT%src\cauldron.cpp" "%ROOT%src\painted_windows.cpp" "%ROOT%src\probe1e.cpp" "%ROOT%src\frame_profile.cpp" "%ROOT%src\rd\renderer.cpp" "%ROOT%src\rd\formats.cpp" ^
   /Fe:test_rd.exe /link /MACHINE:X86 /INCREMENTAL:NO user32.lib gdi32.lib d3d12.lib dxgi.lib dxguid.lib
if errorlevel 1 ( popd & exit /b 1 )
cl /nologo /MP /Od /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%tests\test_d3d7.cpp" "%ROOT%src\common.cpp" "%ROOT%src\autotest.cpp" "%ROOT%src\d3d7\ddraw7.cpp" "%ROOT%src\d3d7\pixfmt.cpp" "%ROOT%src\d3d7\d3d7.cpp" "%ROOT%src\d3d7\fvf.cpp" "%ROOT%src\d3d7\exports7.cpp" "%ROOT%src\d3d7\window.cpp" "%ROOT%src\snapshot.cpp" "%ROOT%src\gog_snapshot.cpp" "%ROOT%src\d3d7\video_scale.cpp" "%ROOT%src\iat.cpp" "%ROOT%src\focus_guard.cpp" "%ROOT%src\draw_origin.cpp" "%ROOT%src\camera_trace.cpp" "%ROOT%src\input_trace.cpp" "%ROOT%src\input_hook.cpp" "%ROOT%src\diagonal.cpp" "%ROOT%src\camera_smooth.cpp" "%ROOT%src\world_dump.cpp" "%ROOT%src\world_extract.cpp" "%ROOT%src\world_trees.cpp" "%ROOT%src\water_probe.cpp" "%ROOT%src\model_probe.cpp" "%ROOT%src\texture_feed.cpp" "%ROOT%src\render_link.cpp" "%ROOT%src\world_frame.cpp" "%ROOT%src\settings.cpp" "%ROOT%src\creature_range.cpp" "%ROOT%src\loot_armor.cpp" "%ROOT%src\experience.cpp" "%ROOT%src\settings_screen.cpp" "%ROOT%src\menu_art.cpp" "%ROOT%src\sky_state.cpp" "%ROOT%src\camera_view.cpp" "%ROOT%src\world_light.cpp" "%ROOT%src\vob_probe.cpp" "%ROOT%src\vob_mesh.cpp" "%ROOT%src\model_mesh.cpp" "%ROOT%src\model_frame.cpp" "%ROOT%src\vob_frame.cpp" "%ROOT%src\preview_frame.cpp" "%ROOT%src\effect_frame.cpp" "%ROOT%src\dyn_lights.cpp" "%ROOT%src\ray_vobs.cpp" "%ROOT%src\window_state.cpp" "%ROOT%src\cauldron.cpp" "%ROOT%src\painted_windows.cpp" "%ROOT%src\probe1e.cpp" "%ROOT%src\crash_log.cpp" "%ROOT%src\frame_profile.cpp" "%ROOT%src\hook.cpp" "%ROOT%src\rd\renderer.cpp" "%ROOT%src\rd\formats.cpp" ^
   /Fe:test_d3d7.exe /link /MACHINE:X86 /INCREMENTAL:NO user32.lib gdi32.lib d3d12.lib dxgi.lib dxguid.lib
if errorlevel 1 ( popd & exit /b 1 )
cl /nologo /MP /Od /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%tests\test_ipc.cpp" "%ROOT%src\common.cpp" "%ROOT%src\render_link.cpp" ^
   /Fe:test_ipc.exe /link /MACHINE:X86 /INCREMENTAL:NO user32.lib
if errorlevel 1 ( popd & exit /b 1 )
popd
