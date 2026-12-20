@echo off
rem Replays the scene recordings on this PC (tools\scene-replay\replay.py) and copies the results,
rem which are small (a report, a timeline and pictures), into "Replays to send" next to this file,
rem as folders that Drive can show without unzipping.
rem For when the recordings themselves are too big to send. Needs Python; the first run installs
rem numpy and Pillow for it (python -m pip install numpy pillow).
setlocal
cd /d "%~dp0"
if not exist "build\recordings" (
    echo No recordings yet: make some with Record-Scene.bat first.
    pause
    exit /b 1
)
python -c "import numpy, PIL" 2>nul || python -m pip install --user numpy pillow
if errorlevel 1 (
    echo Python, numpy or Pillow is missing: install Python from python.org, then run this again.
    pause
    exit /b 1
)
for /d %%R in ("build\recordings\rec-*") do (
    if not exist "%%R\replay\report.txt" (
        echo Replaying %%~nxR ^(this can take a few minutes^)...
        python tools\scene-replay\replay.py "%%R"
    )
)
if not exist "Replays to send" mkdir "Replays to send"
for /d %%R in ("build\recordings\rec-*") do (
    if exist "%%R\replay\report.txt" xcopy /e /i /q /y "%%R\replay" "Replays to send\%%~nxR" >nul
)
start "" "Replays to send"
echo Done: drag the folders in "Replays to send" into the Drive folder, as they are ^(not zipped^).
pause
