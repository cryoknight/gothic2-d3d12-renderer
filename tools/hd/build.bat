@echo off
rem Makes the high-detail models in system\gothic_d3d12_hd from your own game files. Needs Python 3 with numpy, and Blender 4.2 or newer.
setlocal
set "HERE=%~dp0"
set "TMPTEX=%HERE%..\..\build\hd_textures"
python -c "import numpy" 2>nul || ( echo Python 3 with numpy is needed: install Python, then run: python -m pip install numpy & exit /b 1 )
python "%HERE%pack.py" --check && ( echo The high-detail pack is up to date. & exit /b 0 )
set "BLENDER="
for /f "delims=" %%b in ('where blender 2^>nul') do if not defined BLENDER set "BLENDER=%%b"
for /d %%d in ("%ProgramFiles%\Blender Foundation\Blender *") do if exist "%%d\blender.exe" set "BLENDER=%%d\blender.exe"
if not defined BLENDER ( echo Blender was not found. Install it from blender.org, then run this again. & exit /b 1 )
if not exist "%TMPTEX%" mkdir "%TMPTEX%"
echo Rendering textures...
"%BLENDER%" -b --factory-startup -P "%HERE%textures.py" -- "%TMPTEX%" >"%TMPTEX%\blender.log" 2>&1
findstr /c:"textures done" "%TMPTEX%\blender.log" >nul || ( echo Blender failed, see "%TMPTEX%\blender.log" & exit /b 1 )
echo Building models...
python "%HERE%pack.py" --textures "%TMPTEX%" || exit /b 1
echo Done. Turn on High-Detail Models in the F10 screen.
