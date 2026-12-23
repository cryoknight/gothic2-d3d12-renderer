@echo off
rem Runs every test (see tests\run_all.py).
python -I "%~dp0tests\run_all.py" || exit /b 1
