@echo off
rem Installs g2hook into ..\system: checks the exe is 2.6 fix, applies the 4GB flag, verifies the hooked
rem engine addresses against this exe, rebuilds with the verified prologues and copies the DLL.
setlocal
set ROOT=%~dp0
set GAME=%ROOT%..\system\
tasklist /FI "IMAGENAME eq Gothic2.exe" | %SystemRoot%\System32\find.exe /I "Gothic2.exe" >nul && ( echo Gothic2.exe is running - close it first. & exit /b 1 )
python -I "%ROOT%tools\backup.py" once "%GAME%Gothic2.exe" "%GAME%Gothic2.exe.v27-backup" >nul || exit /b 1
for /f "tokens=1 delims= " %%b in ('python -I "%ROOT%tools\exeinfo.py" "%GAME%Gothic2.exe"') do set BUILD=%%b
if "%BUILD%"=="build=g2_26fix" (
  python -I "%ROOT%tools\laa.py" on "%GAME%Gothic2.exe" || exit /b 1
) else if not "%BUILD%"=="build=g2_26fix_4gb" (
  echo Gothic2.exe is not the 2.6 fix build ^(%BUILD%^). Install Gothic2_fix-2.6.0.0-rev2 first, then run install.bat again.
  exit /b 1
)
rem GOG 2.7 renamed the dialogue library to Ou.dat/Ou.lsc; the 2.6 exe only reads OU.BIN/OU.CSL (same format).
rem Without these copies NPC dialogue has no subtitles and no speech.
set OU=%ROOT%..\_work\Data\Scripts\CONTENT\CUTSCENE\
if exist "%OU%Ou.dat" if not exist "%OU%OU.BIN" copy /y "%OU%Ou.dat" "%OU%OU.BIN" >nul
if exist "%OU%Ou.lsc" if not exist "%OU%OU.CSL" copy /y "%OU%Ou.lsc" "%OU%OU.CSL" >nul
python -I "%ROOT%tools\verify_addresses.py" "%GAME%Gothic2.exe" "%ROOT%src\g2_addresses.h" "%ROOT%src\g2_prologues.h" || exit /b 1
call "%ROOT%build.bat" install || exit /b 1
