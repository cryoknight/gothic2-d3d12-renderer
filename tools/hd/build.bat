@echo off
rem Makes the high-detail models and textures in system\gothic_d3d12_hd from your own game files. Needs Python 3 with numpy, and Blender 4.2 or newer.
rem "build.bat quiet" does not wait for a key at the end.
setlocal
set "HERE=%~dp0"
set "TMPTEX=%HERE%..\..\build\hd_textures"
python -c "import numpy" 2>nul || ( echo Python 3 with numpy is needed: install Python, then run: python -m pip install numpy & goto bad )
python "%HERE%pack.py" --check && ( echo The high-detail models are up to date. & goto textures )
set "BLENDER="
for /f "delims=" %%b in ('where blender 2^>nul') do if not defined BLENDER set "BLENDER=%%b"
for /d %%d in ("%ProgramFiles%\Blender Foundation\Blender *") do if exist "%%d\blender.exe" set "BLENDER=%%d\blender.exe"
if not defined BLENDER ( echo Blender was not found: no new detailed models, what you have stays. Install it from blender.org, then run this again. & goto textures )
if not exist "%TMPTEX%" mkdir "%TMPTEX%"
echo Rendering textures...
"%BLENDER%" -b --factory-startup -P "%HERE%textures.py" -- "%TMPTEX%" >"%TMPTEX%\blender.log" 2>&1
findstr /c:"textures done" "%TMPTEX%\blender.log" >nul || ( echo Blender failed, see "%TMPTEX%\blender.log" & goto bad )
echo Building models...
python "%HERE%pack.py" --textures "%TMPTEX%" || goto bad
:textures
rem Enlarged textures: only when both tools are there. It can be stopped and goes on the next time.
set "TOOLS=%HERE%..\..\build\tools"
set "HAVE="
for /f "delims=" %%f in ('where /r "%TOOLS%" realesrgan-ncnn-vulkan.exe 2^>nul') do for /f "delims=" %%g in ('where /r "%TOOLS%" texconv.exe 2^>nul') do set "HAVE=1"
if not defined HAVE ( echo For enlarged textures, unpack Real-ESRGAN ^(ncnn, Vulkan^) and texconv.exe below build\tools, then run this again. & goto end )
echo Enlarging textures. This takes a while...
python "%HERE%enlarge.py" || goto bad
echo Done. Turn on High-Detail Models in the F10 screen.
:end
if not "%~1"=="quiet" pause
exit /b 0
:bad
if not "%~1"=="quiet" pause
exit /b 1
