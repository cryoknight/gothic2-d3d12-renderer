@echo off
rem Runs every test: Python tool tests, then builds and runs the C++ tests.
setlocal
set ROOT=%~dp0
python -I "%ROOT%tests\test_tools.py" || exit /b 1
call "%ROOT%build_test.bat" >nul || ( echo BUILD FAILED & exit /b 1 )
"%ROOT%build\test_g2hook.exe" || exit /b 1
"%ROOT%build\test_rd.exe" || exit /b 1
"%ROOT%build\test_d3d7.exe" || exit /b 1
"%ROOT%build\test_ipc.exe" || exit /b 1
"%ROOT%build\test_g2render.exe" || exit /b 1
