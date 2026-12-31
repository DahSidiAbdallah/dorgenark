@echo off
rem Dorgenark: builds the game on this PC from your own disc
rem image. Double-click it, or drop the .iso onto it. The work is done by
rem tools\install\install.ps1, which says more. "Install.bat -Text" keeps
rem to this black window.
setlocal
rem Double-clicked, with nothing dropped on it: the window that does the same.
if "%~1"=="" if exist "%~dp0Install or Update.exe" start "" "%~dp0Install or Update.exe" & exit /b 0
rem The game started at the end closes this window when it closes: then
rem install.ps1 ends with 10, and there is nothing left to read. This file
rem ends with 0 then, as a terminal may keep the window open on other codes.
set "RG_CLOSE_WITH_GAME=1"
set RG_ARGS=%*
if /i "%~1"=="-Text" set "RG_ARGS="
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install\install.ps1" %RG_ARGS%
if %ERRORLEVEL% equ 10 exit /b 0
echo.
pause
