@echo off
rem Starts the game with scene recording on, for finding what the effects get wrong.
rem Double-click it. In the game, press Home to start a recording and Home again to stop it
rem (it stops by itself after 15 seconds). Record as many as you like, then close the game:
rem each recording is zipped into "Recordings to send" next to this file, and that folder opens.
rem A recording holds what the game drew for those seconds (shapes, textures, camera, light),
rem no saves and no game files. Recording makes the game slower while it runs; that is normal.
setlocal
cd /d "%~dp0"
set RG_RECORD=1
call "%~dp0debug\Dorgenark.bat" %*

if not exist "build\recordings" (
    echo No recording was made: press Home in the game to start one.
    pause
    exit /b 0
)
echo Zipping the recordings...
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
  "$out = Join-Path '%~dp0' 'Recordings to send'; New-Item -ItemType Directory -Force -Path $out | Out-Null;" ^
  "Get-ChildItem -Directory 'build\recordings' -Filter 'rec-*' | ForEach-Object {" ^
  "  $zip = Join-Path $out ($_.Name + '.zip');" ^
  "  if (-not (Test-Path $zip)) { Compress-Archive -Path $_.FullName -DestinationPath $zip; Write-Host ('Saved ' + $zip) } };" ^
  "Invoke-Item $out"
echo Done: drag the new .zip files from "Recordings to send" into the Drive folder.
pause
