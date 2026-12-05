@echo off
setlocal EnableExtensions
title VR Race Room
pushd "%~dp0" || goto :failed
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" goto :arch
if /i "%PROCESSOR_ARCHITEW6432%"=="ARM64" goto :arch
set "VR_ROOM_HOME=%LOCALAPPDATA%\VR Race Room\temurin-17.0.21.1-2"
if exist "%VR_ROOM_HOME%\bin\javaw.exe" goto :launch
echo First launch: downloading the Java runtime for this room (42 MiB).
powershell.exe -NoProfile -Command ^
 "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; $root=Split-Path $env:VR_ROOM_HOME; $stage=Join-Path $root ([guid]::NewGuid().ToString()); [IO.Directory]::CreateDirectory($stage) | Out-Null; try {" ^
 "$zip=Join-Path $stage 'java.zip'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -UseBasicParsing -OutFile $zip -Uri 'https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%%2B2/OpenJDK17U-jre_x64_windows_hotspot_17.0.21.1_2.zip';" ^
 "if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne '739d8f2fd286dc2736d55cc8c9260980baefd275ad48cda242335bb0f08e0795') { throw 'Runtime checksum mismatch. Open Race Room again to retry.' };" ^
 "Expand-Archive -LiteralPath $zip -DestinationPath $stage; $jre=Get-ChildItem -LiteralPath $stage -Directory | Where-Object {Test-Path (Join-Path $_.FullName 'bin\javaw.exe')} | Select-Object -First 1; if (!$jre) { throw 'Java runtime missing from archive.' }; try {[IO.Directory]::Move($jre.FullName,$env:VR_ROOM_HOME)} catch {if (!(Test-Path (Join-Path $env:VR_ROOM_HOME 'bin\javaw.exe'))) {throw}} } finally {Remove-Item -LiteralPath $stage -Recurse -Force}"
if errorlevel 1 goto :failed
:launch
start "" "%VR_ROOM_HOME%\bin\javaw.exe" -jar "%~dp0vr-race-room.jar"
exit /b 0
:arch
echo This download requires a 64-bit Intel or AMD PC.
:failed
echo Race Room could not start. Read the message above and open it again to retry.
pause
exit /b 1
