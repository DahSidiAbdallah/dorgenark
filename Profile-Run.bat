@echo off
rem Starts the game as usual, but records where its threads spend their time
rem around each slowdown, for finding what makes the heavy scenes slow.
rem A hitch saves the 5 seconds before it and the 10 after by itself; F9 does
rem the same whenever a moment feels slow. The files go to build\run\
rem (profile-play.txt, numbered). Just play, then close the window as usual.
cd /d "%~dp0"
set RG_PROFILE=%~dp0build\run\profile-play.txt
set RG_PROFILE_ON_MARK=1
set RG_PROFILE_BEFORE=5
set RG_PROFILE_SECONDS=10
set RG_PROFILE_AUTO_MS=25
start "" "%~dp0Desert Seeker.exe"
