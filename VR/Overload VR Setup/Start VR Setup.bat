@echo off
cd /d "%~dp0"
if not exist "files\setup.ps1" (
  echo Unzip the whole "Overload VR Setup" folder first, then start this again.
  pause
  exit /b 1
)
start "" powershell.exe -NoProfile -ExecutionPolicy Bypass -STA -WindowStyle Hidden -File "files\setup.ps1"
