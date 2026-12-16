@echo off
rem Dorgenark: brings this folder to the newest release and
rem rebuilds what changed. Double-click it, or drop a downloaded
rem Dorgenark-<version>.zip onto it. The work is done by
rem tools\install\update.ps1, which says more.
rem
rem The update may replace this file while it runs. Windows reads a line whole
rem before it starts, and the last one ends the script itself, so nothing is
rem read from the new file. Keep it one line.
set "RG_UPDATE=%~dp0tools\install\update.ps1"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%RG_UPDATE%" -Root "%~dp0." %* & echo. & pause & exit /b
