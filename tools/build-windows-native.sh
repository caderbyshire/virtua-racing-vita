#!/usr/bin/env bash
set -euo pipefail
kit=$(cygpath -u "$VR_WINDOWS_KIT")
cache=$(cygpath -u "$VR_WINDOWS_DRIVE/")
export PATH="/ucrt64/bin:/usr/bin"
cd "$kit"
mkdir -p builds
log="$kit/builds/build.log"
exec > >(tee "$log") 2>&1
export VITASDK="$cache/vitasdk"
if [[ ! -f "$cache/sdk-complete-v1" ]]; then
    echo 'Extracting the Windows Vita compiler and the Vita SDL3 library.'
    tar -xjf "$cache/vita-windows-20261128.tar.bz2" -C "$cache"
    tar -xJf "$cache/vita-sdl3-3.4.20.tar.xz" -C "$VITASDK" arm-vita-eabi
    "$VITASDK/bin/arm-vita-eabi-g++" --version
    touch "$cache/sdk-complete-v1"
fi
export PATH="$VITASDK/bin:$PATH"
export GIT_CONFIG_COUNT=2 GIT_CONFIG_KEY_0=core.autocrlf GIT_CONFIG_VALUE_0=false
export GIT_CONFIG_KEY_1=core.longpaths GIT_CONFIG_VALUE_1=true
export VR_WINDOWS_NATIVE=1 HOSTCC=clang
# Use the same ROM validation, six cabinet runs and VPK target as the Linux build.
key=$(tar --sort=name --mtime=@0 --owner=0 --group=0 -cf - native tools reference/*.patch reference/studies \
    release/vita/launch-art.svg release/vita/title-screen.png release/vita/prepared-menu roms/vr.zip roms/model1io.zip | sha256sum | cut -c1-24)
work="$cache/jobs/$key"
mkdir -p "$work"
if [[ ! -f "$work/.ready" ]]; then
    tar -cf - native tools reference/*.patch reference/studies release/vita/launch-art.svg release/vita/title-screen.png release/vita/prepared-menu roms/vr.zip roms/model1io.zip | tar -xf - -C "$work"
    touch "$work/.ready"
fi
cd "$work"
echo 'Building your private game. Keep this window open until it says Ready for VitaShell.'
export VR_BUILD_PROGRESS=1
bash tools/build-linked-release.sh
out="$kit/builds/Vita transfer"
mkdir -p "$out"
cp 'builds/Vita transfer/vr-linked-racing.vpk' "$out/vr-linked-racing.vpk.new"
mv -f "$out/vr-linked-racing.vpk.new" "$out/vr-linked-racing.vpk"
echo 'Ready for VitaShell! Copy vr-linked-racing.vpk to your Vita.'
