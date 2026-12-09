@echo off
rem Builds g2render.exe (64-bit) into build\. Called by build.bat before its own 32-bit environment is set up.
setlocal
set ROOT=%~dp0
call "%~dp0tools\vsenv.bat" x64 || exit /b 1
if not exist "%ROOT%build\r64" mkdir "%ROOT%build\r64"
pushd "%ROOT%build\r64"
cl /nologo /O2 /Zi /MT /EHsc /std:c++17 /W3 /wd4996 /wd4100 /D_CRT_SECURE_NO_WARNINGS /I"%ROOT%src" ^
   "%ROOT%g2render\main.cpp" ^
   /Fe:..\g2render.exe /link /MACHINE:X64 /INCREMENTAL:NO user32.lib
if errorlevel 1 ( popd & exit /b 1 )
popd
