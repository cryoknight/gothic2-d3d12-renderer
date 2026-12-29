@echo off
rem Builds g2render.exe (64-bit) and build\test_g2render.exe into build\. Called by build.bat before its own 32-bit
rem environment is set up. Shaders are compiled with fxc into build\r64\*.h.
setlocal enabledelayedexpansion
set ROOT=%~dp0
call "%~dp0tools\vsenv.bat" x64 || exit /b 1
if not exist "%ROOT%build\r64" mkdir "%ROOT%build\r64"
pushd "%ROOT%build\r64"
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh world_vs.h /Vn g_worldVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh world_ps.h /Vn g_worldPS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSClutter /O3 /Fh clutter_vs.h /Vn g_clutterVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFir /O3 /Fh fir_vs.h /Vn g_firVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh post_vs.h /Vn g_postVS "%ROOT%g2render\post.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh post_ps.h /Vn g_postPS "%ROOT%g2render\post.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSAverage /O3 /Fh average_ps.h /Vn g_averagePS "%ROOT%g2render\post.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh motion_vs.h /Vn g_motionVS "%ROOT%g2render\motion.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh motion_ps.h /Vn g_motionPS "%ROOT%g2render\motion.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh sky_vs.h /Vn g_skyVS "%ROOT%g2render\sky.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh sky_ps.h /Vn g_skyPS "%ROOT%g2render\sky.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMap /O3 /Fh rain_map_vs.h /Vn g_rainMapVS "%ROOT%g2render\rain.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSDrop /O3 /Fh rain_drop_vs.h /Vn g_rainDropVS "%ROOT%g2render\rain.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSSplash /O3 /Fh rain_splash_vs.h /Vn g_rainSplashVS "%ROOT%g2render\rain.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh rain_ps.h /Vn g_rainPS "%ROOT%g2render\rain.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh vobs_vs.h /Vn g_vobVS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh vobs_ps.h /Vn g_vobPS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /O3 /Fh land_hs.h /Vn g_landHS "%ROOT%g2render\land.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ds_5_0 /E DSMain /O3 /Fh land_ds.h /Vn g_landDS "%ROOT%g2render\land.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /DGBUFFER /O3 /Fh land_g_hs.h /Vn g_landGHS "%ROOT%g2render\land.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ds_5_0 /E DSMain /DGBUFFER /O3 /Fh land_g_ds.h /Vn g_landGDS "%ROOT%g2render\land.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /DGBUFFER /DLAND /O3 /Fh land_g_ps.h /Vn g_landGPS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /DGIVEN /O3 /Fh shape_given_hs.h /Vn g_shapeGivenHS "%ROOT%g2render\shape.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /O3 /Fh shape_soft_hs.h /Vn g_shapeSoftHS "%ROOT%g2render\shape.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /DSKIN /O3 /Fh shape_skin_hs.h /Vn g_shapeSkinHS "%ROOT%g2render\shape.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ds_5_0 /E DSMain /O3 /Fh shape_ds.h /Vn g_shapeDS "%ROOT%g2render\shape.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSSkin /O3 /Fh models_skin_vs.h /Vn g_skinVS "%ROOT%g2render\models.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFur /O3 /Fh models_fur_vs.h /Vn g_furVS "%ROOT%g2render\models.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSHair /O3 /Fh models_hair_vs.h /Vn g_hairVS "%ROOT%g2render\models.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSRigid /O3 /Fh models_rigid_vs.h /Vn g_rigidVS "%ROOT%g2render\models.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSBound /O3 /Fh models_bound_vs.h /Vn g_boundVS "%ROOT%g2render\models.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh effects_vs.h /Vn g_effectsVS "%ROOT%g2render\effects.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh effects_ps.h /Vn g_effectsPS "%ROOT%g2render\effects.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh glow_vs.h /Vn g_glowVS "%ROOT%g2render\glow.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSDown /O3 /Fh glow_down_ps.h /Vn g_glowDownPS "%ROOT%g2render\glow.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSUp /O3 /Fh glow_up_ps.h /Vn g_glowUpPS "%ROOT%g2render\glow.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /O3 /Fh water_vs.h /Vn g_waterVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T hs_5_0 /E HSMain /O3 /Fh water_hs.h /Vn g_waterHS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ds_5_0 /E DSMain /O3 /Fh water_ds.h /Vn g_waterDS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /O3 /Fh water_ps.h /Vn g_waterPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSSpray /O3 /Fh spray_vs.h /Vn g_sprayVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSSpray /O3 /Fh spray_ps.h /Vn g_sprayPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSUnder /O3 /Fh under_ps.h /Vn g_underPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSUnder /O3 /Fh under_vs.h /Vn g_underVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFall /O3 /Fh fall_vs.h /Vn g_fallVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMist /O3 /Fh mist_vs.h /Vn g_mistVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSFall /O3 /Fh fall_ps.h /Vn g_fallPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMist /O3 /Fh mist_ps.h /Vn g_mistPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMap /O3 /Fh sky_map_ps.h /Vn g_skyMapPS "%ROOT%g2render\sky.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSMain /DGBUFFER /O3 /Fh world_g_vs.h /Vn g_worldGVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /DGBUFFER /O3 /Fh world_g_ps.h /Vn g_worldGPS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFloor /O3 /Fh floor_vs.h /Vn g_floorVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSFloor /O3 /Fh floor_ps.h /Vn g_floorPS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFloor /DGBUFFER /O3 /Fh floor_g_vs.h /Vn g_floorGVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSFloor /DGBUFFER /O3 /Fh floor_g_ps.h /Vn g_floorGPS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFly /O3 /Fh fly_vs.h /Vn g_flyVS "%ROOT%g2render\flies.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSFly /O3 /Fh fly_ps.h /Vn g_flyPS "%ROOT%g2render\flies.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSClutter /DGBUFFER /O3 /Fh clutter_g_vs.h /Vn g_clutterGVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T vs_5_0 /E VSFir /DGBUFFER /O3 /Fh fir_g_vs.h /Vn g_firGVS "%ROOT%g2render\world.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /DGBUFFER /O3 /Fh vobs_g_ps.h /Vn g_vobGPS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
fxc /nologo /T ps_5_0 /E PSMain /DGBUFFER /DKIND=3 /O3 /Fh models_g_ps.h /Vn g_modelGPS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSDirect /O3 /Fh rt_direct_cs.h /Vn g_rtDirectCS "%ROOT%g2render\rt_light.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSScreen /O3 /Fh rt_screen_vs.h /Vn g_rtScreenVS "%ROOT%g2render\rt_light.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSCompose /O3 /Fh rt_compose_ps.h /Vn g_rtComposePS "%ROOT%g2render\rt_light.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSAir /O3 /Fh air_cs.h /Vn g_airCS "%ROOT%g2render\air.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSAirSum /O3 /Fh air_sum_cs.h /Vn g_airSumCS "%ROOT%g2render\air.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSAir /O3 /Fh air_ps.h /Vn g_airPS "%ROOT%g2render\air.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSProbeRays /O3 /Fh rt_probe_rays_cs.h /Vn g_rtProbeRaysCS "%ROOT%g2render\rt_probes.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSProbeLight /O3 /Fh rt_probe_light_cs.h /Vn g_rtProbeLightCS "%ROOT%g2render\rt_probes.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSProbeSight /O3 /Fh rt_probe_sight_cs.h /Vn g_rtProbeSightCS "%ROOT%g2render\rt_probes.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSTime /O3 /Fh rt_time_cs.h /Vn g_rtTimeCS "%ROOT%g2render\rt_denoise.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSSpace /O3 /Fh rt_space_cs.h /Vn g_rtSpaceCS "%ROOT%g2render\rt_denoise.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSMain /DRAYS /O3 /Fh effects_r_vs.h /Vn g_effectsRVS "%ROOT%g2render\effects.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSMain /DRAYS /O3 /Fh effects_r_ps.h /Vn g_effectsRPS "%ROOT%g2render\effects.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSMain /DRAYS /O3 /Fh vobs_r_vs.h /Vn g_vobRVS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSMain /DRAYS /O3 /Fh vobs_r_ps.h /Vn g_vobRPS "%ROOT%g2render\vobs.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSMain /DRAYS /O3 /Fh water_r_vs.h /Vn g_waterRVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T hs_6_5 /E HSMain /DRAYS /O3 /Fh water_r_hs.h /Vn g_waterRHS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ds_6_5 /E DSMain /DRAYS /O3 /Fh water_r_ds.h /Vn g_waterRDS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSMain /DRAYS /O3 /Fh water_r_ps.h /Vn g_waterRPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSSpray /DRAYS /O3 /Fh spray_r_vs.h /Vn g_sprayRVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSSpray /DRAYS /O3 /Fh spray_r_ps.h /Vn g_sprayRPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSUnder /DRAYS /O3 /Fh under_r_ps.h /Vn g_underRPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSUnder /DRAYS /O3 /Fh under_r_vs.h /Vn g_underRVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSFall /DRAYS /O3 /Fh fall_r_vs.h /Vn g_fallRVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T vs_6_5 /E VSMist /DRAYS /O3 /Fh mist_r_vs.h /Vn g_mistRVS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSFall /DRAYS /O3 /Fh fall_r_ps.h /Vn g_fallRPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T ps_6_5 /E PSMist /DRAYS /O3 /Fh mist_r_ps.h /Vn g_mistRPS "%ROOT%g2render\water.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSMain /O3 /Fh rt_debug_cs.h /Vn g_rtDebugCS "%ROOT%g2render\rt_debug.hlsl" >nul || ( popd & exit /b 1 )
dxc /nologo /T cs_6_5 /E CSMain /O3 /Fh rt_skin_cs.h /Vn g_rtSkinCS "%ROOT%g2render\rt_skin.hlsl" >nul || ( popd & exit /b 1 )
set SRC="%ROOT%g2render\device.cpp" "%ROOT%g2render\hd_pack.cpp" "%ROOT%g2render\hd_textures.cpp" "%ROOT%g2render\webs.cpp" "%ROOT%g2render\tree_match.cpp" "%ROOT%g2render\openings.cpp" "%ROOT%g2render\land.cpp" "%ROOT%g2render\towers.cpp" "%ROOT%g2render\shape.cpp" "%ROOT%g2render\world.cpp" "%ROOT%g2render\models.cpp" "%ROOT%g2render\rt_scene.cpp" "%ROOT%g2render\rt_light.cpp" "%ROOT%g2render\rt_probes.cpp" "%ROOT%g2render\rt_denoise.cpp" "%ROOT%g2render\air.cpp" "%ROOT%g2render\clutter.cpp" "%ROOT%g2render\floor.cpp" "%ROOT%g2render\flies.cpp" "%ROOT%g2render\rain.cpp" "%ROOT%g2render\effects.cpp" "%ROOT%g2render\lights.cpp" "%ROOT%g2render\water.cpp" "%ROOT%g2render\falls.cpp" "%ROOT%g2render\motion.cpp" "%ROOT%g2render\upscale.cpp" "%ROOT%g2render\framegen.cpp" "%ROOT%g2render\log.cpp"
set LIBS=user32.lib advapi32.lib d3d12.lib dxgi.lib dxguid.lib
rem DLSS and FSR: built in when their headers are in third_party\ (README: Upscaling), left out otherwise
set UP=
if exist "%ROOT%third_party\dlss\lib\nvsdk_ngx_s.lib" (
  set UP=/I"%ROOT%third_party\dlss\include"
  set LIBS=!LIBS! "%ROOT%third_party\dlss\lib\nvsdk_ngx_s.lib"
  copy /y "%ROOT%third_party\dlss\bin\*.dll" .. >nul
) else set UP=/DG2_NO_NGX
if exist "%ROOT%third_party\ffx\upscale\include\ffx_upscale.h" (
  set UP=!UP! /I"%ROOT%third_party\ffx\api\include" /I"%ROOT%third_party\ffx\upscale\include" /I"%ROOT%third_party\ffx\framegeneration\include"
  copy /y "%ROOT%third_party\ffx\bin\*.dll" .. >nul
) else set UP=!UP! /DG2_NO_FFX
cl /nologo /MP /O2 /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" /I"%ROOT%build\r64" /I"%ROOT%g2render" %UP% ^
   "%ROOT%g2render\main.cpp" %SRC% /Fe:..\g2render.exe /link /MACHINE:X64 /INCREMENTAL:NO %LIBS%
if errorlevel 1 ( popd & exit /b 1 )
cl /nologo /MP /Od /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" /I"%ROOT%build\r64" /I"%ROOT%g2render" %UP% ^
   "%ROOT%tests\test_g2render.cpp" %SRC% /Fe:..\test_g2render.exe /link /MACHINE:X64 /INCREMENTAL:NO %LIBS%
if errorlevel 1 ( popd & exit /b 1 )
popd
