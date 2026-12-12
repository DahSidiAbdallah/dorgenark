@echo off
rem Starts the game with the native VU1 programs off (RG_VU1_NATIVE=0): every
rem 3D program runs on the emulated VU1 as before 2026-11-13. For telling
rem whether the faint flashing on the characters comes from the native path.
rem Hitches are recorded around each slowdown (as Profile-Run.bat does).
cd /d "%~dp0"
set RG_VU1_NATIVE=0
set RG_PROFILE=%~dp0build\run\profile-play.txt
set RG_PROFILE_ON_MARK=1
set RG_PROFILE_BEFORE=5
set RG_PROFILE_SECONDS=10
set RG_PROFILE_AUTO_MS=25
start "" "%~dp0Desert Seeker.exe"
