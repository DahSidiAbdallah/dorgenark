@echo off
rem Starts the game under RenderDoc, for timing the graphics card offline:
rem press F8 while something is slow and that frame is saved, every step the
rem graphics card did for it ("Frame captured (F8)" shows). The files go to
rem build\captures\ (rd_frame*.rdc, 150-300 MB each). Just play, press F8 at
rem the slow moment, then close the window as usual. Your own settings and
rem saves; the log goes to build\last-run.log as always. (RenderDoc can't
rem follow "Desert Seeker.exe" into the game, so this starts the game itself.)
cd /d "%~dp0"
set DQ8_GFX_GPU_TIMES=1
rem The once-a-second stats lines the launcher turns on.
set DQ8_GFX_STATS_EVERY=60
set RD="C:\Program Files\RenderDoc\renderdoccmd.exe"
if not exist %RD% (
  echo RenderDoc is not installed: winget install BaldurKarlsson.RenderDoc
  pause
  exit /b 1
)
%RD% capture -d "%~dp0." -c "%~dp0build\captures\rd" "%~dp0build\game\src\roguegalaxy.exe" "disc\SCUS_974.90" 2> "%~dp0build\last-run.log"
