@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Virtua Racing Linked - Build for Vita
pushd "%~dp0" || exit /b 1
if not exist "roms\vr.zip" goto :roms
if not exist "roms\model1io.zip" goto :roms
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\build-for-windows.ps1"
if not "%errorlevel%"=="0" goto :failed
start "" explorer.exe "builds\Vita transfer"
echo Your Vita transfer folder is ready.
pause
exit /b 0
:roms
echo Put your own vr.zip and model1io.zip inside the roms folder. Leave them zipped.
start "" explorer.exe "roms"
:failed
echo The build did not finish. Read the message above, then open Build for Vita again.
pause
exit /b 1
