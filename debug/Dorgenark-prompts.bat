@echo off
rem Rogue Galaxy keeping the small pictures the transporter's screens draw
rem (Save, Teleport, Exchange Points, Item Storage) in build\prompt-samples,
rem each once, named by its content (texels_palette_WxH.png, as
rem src\prompt_regions.cpp knows a region). For finding a PlayStation button
rem the game draws from a picture of its own, such as Exchange Points'
rem "Press X button", so it can be drawn as the player's buttons. Only above
rem 1x: at 1x nothing is asked. Open every page of the screen, then close the
rem game; the folder opens by itself. The pictures come from the game's disc,
rem so they stay on this machine (build\ is not in the repository).
setlocal
rem The repository's folder, above this one.
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
rem Last run's pictures go, so the folder holds only this run's.
if exist "%ROOT%\build\prompt-samples\*.png" del /q "%ROOT%\build\prompt-samples\*.png"
set RG_PROMPT_SAMPLES=1
rem 20: the transporter's menu (TransporterMenuModeUpdate). Remove the line
rem to keep every screen's (800 pictures at most).
set RG_PROMPT_SAMPLE_MODE=20
call "%ROOT%\debug\Dorgenark.bat" %*
if exist "%ROOT%\build\prompt-samples" start "" "%ROOT%\build\prompt-samples"
