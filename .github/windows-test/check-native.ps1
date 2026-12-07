$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$kit = Join-Path $env:RUNNER_TEMP "Player's Vita kit (native Windows)"
New-Item -ItemType Directory -Force $kit | Out-Null
git -C $root archive --format=zip -o "$env:RUNNER_TEMP/source.zip" HEAD
Expand-Archive -LiteralPath "$env:RUNNER_TEMP/source.zip" -DestinationPath $kit
Copy-Item -LiteralPath "$kit/Build for Vita (Windows).cmd" -Destination "$kit/Build for Vita.cmd"
# A valid ZIP containing a dummy EEPROM gets through ZIP handling to real ROM identity checks.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$fake = Join-Path $env:RUNNER_TEMP 'test-input'
[IO.Directory]::CreateDirectory($fake) | Out-Null
[IO.File]::WriteAllBytes((Join-Path $fake '93c45.bin'), (New-Object byte[] 128))
[IO.Compression.ZipFile]::CreateFromDirectory($fake, "$kit/roms/vr.zip")
Copy-Item -LiteralPath "$kit/roms/vr.zip" -Destination "$kit/roms/model1io.zip"
Set-Location -LiteralPath $kit
cmd /d /c 'call "Build for Vita.cmd" <nul'
if ($LASTEXITCODE -ne 1) { throw 'Expected the player launcher to reject the dummy ZIPs' }
$cache = Join-Path $env:LOCALAPPDATA 'Virtua Racing Linked/build-tools-v1'
if (!(Test-Path "$kit/builds/build.log")) { throw 'The native builder did not start.' }
if ((Get-Content -Raw -LiteralPath "$kit/builds/build.log") -notmatch 'missing|CRC|KeyError|does not contain|not found in|no item named') { throw 'The build stopped before rejecting the synthetic ROM set.' }
& subst.exe Y: $cache
if ($LASTEXITCODE -ne 0) { throw 'Cannot map the CI tool directory.' }
try {
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:VR_WINDOWS_KIT = $kit
    & 'Y:\msys64\usr\bin\bash.exe' -lc 'bash .github/windows-test/toolchain.sh'
    if ($LASTEXITCODE -ne 0) { throw 'Native host or Vita cross-compiler test failed' }
} finally { & subst.exe Y: /d }
