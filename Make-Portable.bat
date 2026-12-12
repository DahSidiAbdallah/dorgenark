@echo off
rem Dorgenark: copies the built game and your disc's files into
rem Dorgenark-Portable, beside this folder, to play on another PC. The copy
rem holds the game's own files: keep it for yourself.
setlocal
cd /d "%~dp0"
set "RG_PY=%~dp0toolchain\python\python.exe"
if not exist "%RG_PY%" set "RG_PY=python"
"%RG_PY%" setup.py portable --out "%~dp0..\Dorgenark-Portable"
echo.
pause
