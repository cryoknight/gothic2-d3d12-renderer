@echo off
rem Sets up the 32-bit MSVC environment (SDK 10.0.26100.0) from the newest Visual Studio with C++ tools.
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
if not exist "%VSWHERE%" ( echo vswhere.exe not found - install Visual Studio with C++ tools. & exit /b 1 )
set VSDIR=
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR ( echo No Visual Studio with C++ tools found. & exit /b 1 )
set VSARCH=%1
if "%VSARCH%"=="" set VSARCH=x86
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" %VSARCH% 10.0.26100.0 >nul 2>nul || ( echo vcvarsall failed in %VSDIR% & exit /b 1 )
exit /b 0
