$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$kit = Join-Path $env:RUNNER_TEMP "First player's kit (with spaces)"
New-Item -ItemType Directory -Force "$kit/roms", "$kit/classes" | Out-Null
Copy-Item -LiteralPath "$root/Build for Vita (Windows).cmd" -Destination "$kit/Build for Vita.cmd"
Copy-Item -LiteralPath "$root/native/race-room/desktop/Open Race Room.cmd" -Destination $kit
Set-Location -LiteralPath $kit

# Exercise cmd.exe's real quoting, exit status and missing-file instructions.
$message = cmd.exe /d /c 'call "Build for Vita.cmd" <nul' | Out-String
if ($LASTEXITCODE -ne 1 -or $message -notmatch 'vr.zip and model1io.zip') {
    throw "Missing-ROM guidance failed: $message"
}

$java = @(Get-ChildItem "$root/native/race-room/java/vr/room/*.java", "$root/native/race-room/desktop/vr/room/*.java" | ForEach-Object FullName)
& javac --release 8 -d classes $java
if ($LASTEXITCODE) { throw 'Race Room did not compile' }
& jar cfe vr-race-room.jar vr.room.DesktopMain -C classes .
if ($LASTEXITCODE) { throw 'Race Room JAR packaging failed' }
$env:LOCALAPPDATA = Join-Path $kit 'Local App Data'
cmd.exe /d /c 'call "Open Race Room.cmd" <nul'
if ($LASTEXITCODE) { throw 'Windows Race Room first launch failed' }
$runtime = Join-Path $env:LOCALAPPDATA 'VR Race Room/temurin-17.0.21.1-2/bin/javaw.exe'
$end = (Get-Date).AddSeconds(40)
do {
    $gui = Get-Process javaw -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -eq (Resolve-Path $runtime).Path -and $_.MainWindowTitle -eq 'VR Race Room'
    }
    if ($gui) { break }
    Start-Sleep -Milliseconds 500
} while ((Get-Date) -lt $end)
if (!$gui) { throw 'The packaged Java runtime did not open the Race Room window.' }
$gui | Stop-Process
Write-Host 'Verified Windows missing-ROM prompt, cold Java setup and Race Room window.'
