# Windows PowerShell 5.1 on Windows 10/11. All tools are installed for this user.
$ErrorActionPreference = 'Stop'
$kit = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
$cache = Join-Path $env:LOCALAPPDATA 'Virtua Racing Linked\build-tools-v1'
$drive = $null
$lock = $null
function Get-VerifiedFile($name, $url, $hash) {
    $path = Join-Path $cache $name
    if (Test-Path -LiteralPath $path) {
        if ((Get-FileHash -LiteralPath $path).Hash -eq $hash) { return $path }
    }
    Write-Host "Downloading $name ..."
    $temporary = "$path.download"
    & "$env:SystemRoot\System32\curl.exe" --fail --location --retry 3 --silent --show-error --output $temporary $url
    if ($LASTEXITCODE -ne 0) { throw "Could not download $name. Check the internet connection and retry." }
    if ((Get-FileHash -LiteralPath $temporary).Hash -ne $hash) { throw "$name failed its download integrity check." }
    Move-Item -LiteralPath $temporary -Destination $path -Force
    return $path
}
try {
    if (($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') -and ($env:PROCESSOR_ARCHITEW6432 -ne 'AMD64')) {
        throw 'The Windows builder requires a 64-bit Intel or AMD PC.'
    }
    foreach ($rom in 'vr.zip','model1io.zip') {
        if (!(Test-Path -LiteralPath (Join-Path $kit "roms\$rom") -PathType Leaf)) { throw "Place $rom in the roms folder and open Build for Vita again." }
    }
    [IO.Directory]::CreateDirectory($cache) | Out-Null
    try { $lock = [IO.File]::Open((Join-Path $cache 'builder.lock'), 'OpenOrCreate','ReadWrite','None') }
    catch [IO.IOException] { throw 'Another builder window is already open. Let it finish before retrying.' }
    # Give make and the Vita assembler a short, space-free Windows path for this build.
    foreach ($letter in 90..68) {
        $candidate = ([char]$letter).ToString() + ':'
        if ([IO.Directory]::GetLogicalDrives() -contains ($candidate + '\')) { continue }
        & subst.exe $candidate $cache | Out-Null
        if ($LASTEXITCODE -eq 0) { $drive = $candidate; break }
    }
    if (!$drive) { throw 'Windows has no spare drive letter for the temporary build directory.' }

    $bash = "$drive\msys64\usr\bin\bash.exe"
    $toolsReady = Join-Path $cache 'msys-installed-v1'
    if (!(Test-Path -LiteralPath $bash) -or !(Test-Path -LiteralPath $toolsReady)) {
        Write-Host 'Setting up the Windows build tools. This first build needs an internet connection.'
        if (!(Test-Path -LiteralPath $bash)) {
            $base = Get-VerifiedFile 'msys2-20261120.exe' 'https://github.com/msys2/msys2-installer/releases/download/2026-11-20/msys2-base-x86_64-20261120.sfx.exe' '4f6dadfdb2c9be5fc1938e30b635cb72bb4344c35e8b6fd225bc3250fcab5897'
            $stage = "$drive\base-$([guid]::NewGuid().ToString('N'))"
            try {
                $unpack = Start-Process -FilePath $base -ArgumentList @('-y',("-o" + $stage)) -Wait -PassThru -NoNewWindow
                if ($unpack.ExitCode -ne 0 -or !(Test-Path -LiteralPath "$stage\msys64\usr\bin\bash.exe")) { throw 'Could not extract the Windows build tools.' }
                Move-Item -LiteralPath "$stage\msys64" -Destination "$drive\msys64"
            } finally {
                if (Test-Path -LiteralPath $stage) { Remove-Item -Recurse -Force -LiteralPath $stage }
            }
        }
        $env:MSYSTEM = 'UCRT64'
        & $bash -lc 'pacman -Sy --needed --noconfirm make diffutils patch git mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-clang mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja'
        if ($LASTEXITCODE -ne 0) { throw 'Could not install the Windows build tools. Open Build for Vita again to retry.' }
        [IO.File]::WriteAllText($toolsReady, '1')
    }
    $sdk = Get-VerifiedFile 'vita-windows-20261128.tar.bz2' 'https://github.com/vitasdk/autobuilds/releases/download/sdk-snapshot-20261128.981.1/vitasdk-x86_64-w64-mingw32-2026-11-28_14-37-52.tar.bz2' 'c37a8964e2268200c7f15337ed98ca5544db55b5856256501783baf0fcb02944'
    $sdl = Get-VerifiedFile 'vita-sdl3-3.4.20.tar.xz' 'https://github.com/vitasdk/vitasdk-autobuild/releases/download/packages-snapshot-20261128.84.1/sdl3-3.4.20-1-vita.pkg.tar.xz' 'cd053871e1959b2b7f8c41f2c76aabe652922ec72d91b0c28265f96d567f7799'
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:VR_WINDOWS_KIT = $kit
    $env:VR_WINDOWS_DRIVE = $drive
    Set-Location -LiteralPath $kit
    & $bash -lc 'exec bash ./tools/build-windows-native.sh'
    if ($LASTEXITCODE -ne 0) { throw 'Windows could not finish the build. See builds\build.log in the kit for build errors.' }
    if (!(Test-Path -LiteralPath (Join-Path $kit 'builds\Vita transfer\vr-linked-racing.vpk') -PathType Leaf)) { throw 'The build finished without producing a VPK.' }
}
catch { [Console]::Error.WriteLine($_.Exception.Message); exit 1 }
finally {
    if ($drive) { & subst.exe $drive /d | Out-Null }
    if ($lock) { $lock.Dispose() }
}
