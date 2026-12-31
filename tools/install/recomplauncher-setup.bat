@echo off
rem Dorgenark: the setup step RecompLauncher runs (recomplauncher.json,
rem prepare). tools\install\recomplauncher-setup.ps1 does the work and says more.
rem Wine and Proton have a PowerShell that does nothing and says all went well:
rem without this the step ended with no game and no word why (issue 52).
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "exit 37"
if not "%ERRORLEVEL%"=="37" (
  echo Building the game needs Windows' own PowerShell, which Wine and Proton do not have.
  echo Linux has an installer of its own: in the game's folder, run  sh install.sh
  exit /b 1
)
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0recomplauncher-setup.ps1" %*
exit /b %ERRORLEVEL%
