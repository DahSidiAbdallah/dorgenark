@echo off
rem Dorgenark: the setup step RecompLauncher runs (recomplauncher.json,
rem prepare). tools\install\recomplauncher-setup.ps1 does the work and says more.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0recomplauncher-setup.ps1" %*
exit /b %ERRORLEVEL%
