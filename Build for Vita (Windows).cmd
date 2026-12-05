@echo off
setlocal EnableExtensions DisableDelayedExpansion
title Virtua Racing Linked - Build for Vita
pushd "%~dp0" || goto :failed
if not exist "roms\vr.zip" goto :roms
if not exist "roms\model1io.zip" goto :roms
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" goto :arch
if /i "%PROCESSOR_ARCHITEW6432%"=="ARM64" goto :arch
set "distro="
for %%D in (Ubuntu Ubuntu-24.04 Ubuntu-22.04 Debian) do (
    if not defined distro (
        wsl.exe -d %%D --exec /bin/true >nul 2>&1
        if not errorlevel 1 set "distro=%%D"
    )
)
if not defined distro goto :setup
wsl.exe -d "%distro%" --exec /bin/bash -c "uname -r | grep -Eiq 'wsl2|microsoft-standard'"
if errorlevel 1 goto :version
wsl.exe -d "%distro%" --exec /bin/bash ./tools/build-for-vita.sh windows
if errorlevel 1 goto :failed
if not exist "builds\Vita transfer\vr-linked-racing.vpk" goto :failed
start "" explorer.exe "builds\Vita transfer"
echo Your Vita transfer folder is ready.
pause
exit /b 0

:setup
echo This first build needs Ubuntu for Windows (WSL 2).
echo Windows may ask for administrator approval, a restart, and an Ubuntu username.
choice /c YN /m "Install Ubuntu for Windows now"
if errorlevel 2 exit /b 1
powershell.exe -NoProfile -Command "$ErrorActionPreference='Stop'; $p=Start-Process -FilePath 'wsl.exe' -ArgumentList '--install','-d','Ubuntu' -Verb RunAs -Wait -PassThru; exit $p.ExitCode"
if errorlevel 1 goto :setupcheck
echo Finish the Ubuntu setup, restart if prompted, then double-click Build for Vita again.
pause
exit /b 0
:setupcheck
echo If Windows requested a restart, restart and open Build for Vita again.
echo For a WSL installation error, see the Windows section of BUILDING.md.
goto :failed
:version
echo This Ubuntu or Debian installation uses WSL 1. To convert it, run in PowerShell:
echo wsl --set-version %distro% 2
goto :failed
:arch
echo This kit requires a 64-bit Intel or AMD PC.
goto :failed
:roms
echo Put your own vr.zip and model1io.zip inside the roms folder. Leave them zipped.
start "" explorer.exe "roms"
:failed
echo The build did not finish. Read the message above, then open Build for Vita again.
pause
exit /b 1
