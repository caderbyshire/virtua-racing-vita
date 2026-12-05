#!/usr/bin/env bash
# Invoked in a terminal by either platform's file-manager launcher.
set -euo pipefail
umask 077
kit=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
platform=${1:-linux}
cd "$kit"

finish() {
    local status=$?
    if [[ -n ${archive:-} ]]; then rm -f -- "$archive"; fi
    if [[ -n ${stage_output:-} ]]; then rm -rf -- "$stage_output"; fi
    if (( status != 0 )); then
        printf '\nThe build stopped. Read the message above, then open Build for Vita to retry.\n'
        if [[ -n ${log:-} ]]; then printf 'Build log: %s\n' "$log"; fi
    fi
    if [[ $platform == linux && -t 0 ]]; then read -r -p 'Press Enter to close. ' _ || :; fi
    exit "$status"
}
trap finish EXIT

printf 'Virtua Racing Linked | Build for Vita\n\n'
missing=()
for file in vr.zip model1io.zip; do
    [[ -s "roms/$file" ]] || missing+=("$file")
done
if (( ${#missing[@]} )); then
    printf 'Missing: %s\n' "${missing[@]}"
    printf 'Copy your own ZIP files into this folder, leave them zipped, and open Build for Vita again:\n%s/roms\n' "$kit"
    exit 1
fi
[[ $(uname -m) == x86_64 ]] || { echo 'This builder needs a 64-bit Intel or AMD PC.'; exit 1; }
mkdir -p builds
exec 9>builds/.builder.lock
flock -n 9 || { echo 'A build is already running for this kit.'; exit 1; }
log="$kit/builds/build.log"
: > "$log"
exec 3>&1
exec > >(tee -a "$log") 2>&1
printf 'Found both arcade ZIPs. They stay on this PC.\n'

required=(cc c++ make clang clang++ cmake ninja git patch python3 pkg-config curl wget zip unzip bzip2 xz)
need_packages=false
for cmd in "${required[@]}"; do
    command -v "$cmd" >/dev/null || need_packages=true
done
if ! pkg-config --exists freetype2 zlib 2>/dev/null; then need_packages=true; fi
if ! command -v magick >/dev/null && ! command -v convert >/dev/null; then need_packages=true; fi
if "$need_packages"; then
    packages=(clang cmake git patch curl wget zip unzip bzip2)
    if command -v apt-get >/dev/null; then
        packages+=(build-essential ninja-build python3 pkg-config libfreetype6-dev zlib1g-dev imagemagick xz-utils)
        manager=apt-get
    elif command -v pacman >/dev/null; then
        packages+=(base-devel ninja python pkgconf freetype2 zlib imagemagick xz)
        manager=pacman
    else
        echo 'Automatic setup supports Ubuntu, Debian, Arch and Omarchy. See BUILDING.md for manual setup.'
        exit 1
    fi
    printf 'Your PC needs build tools from %s. Install these packages?\n%s\n' "$manager" "${packages[*]}"
    read -r -p 'Install and continue? [y/N] ' answer
    [[ $answer == [Yy] || $answer == [Yy][Ee][Ss] ]] || { echo 'Setup cancelled.'; exit 1; }
    admin=()
    if (( EUID != 0 )); then admin=(sudo); fi
    if [[ $manager == apt-get ]]; then
        "${admin[@]}" apt-get update
        "${admin[@]}" apt-get install -y "${packages[@]}"
    else
        "${admin[@]}" pacman -S --needed --noconfirm "${packages[@]}"
    fi
fi

# Upstream makefiles need a Linux filesystem and a path without spaces.
cache="${XDG_CACHE_HOME:-$HOME/.cache}/virtua-racing-vita"
if [[ $cache == *[[:space:]]* || $cache == /mnt/[a-z]/* ]]; then
    cache="${XDG_RUNTIME_DIR:-/tmp}/virtua-racing-vita-$UID"
fi
mkdir -p -m 700 "$cache"
[[ -O $cache && ! -L $cache ]] || { echo 'The build cache must be owned by your user.'; exit 1; }
mkdir -p "$cache/tmp"
export TMPDIR="$cache/tmp"
exec 8>"$cache/installation.lock"
if ! flock -n 8; then
    echo 'Waiting for another builder to finish setting up the compiler.'
    flock 8
fi
export VITASDK=${VITASDK:-"$cache/vitasdk"}
if [[ ! -x $VITASDK/bin/arm-vita-eabi-g++ ]]; then
    if [[ -e $VITASDK ]]; then echo "VitaSDK is incomplete at $VITASDK. See BUILDING.md."; exit 1; fi
    echo 'Downloading the official VitaSDK compiler. First-time setup can take a few minutes.'
    installer="$cache/bootstrap-vitasdk.sh"
    curl --fail --location --retry 3 --silent --show-error -o "$installer" \
        https://raw.githubusercontent.com/vitasdk/vdpm/3e1cef9b2cfea36dba0ce7b03f32ee6c52499e3b/bootstrap-vitasdk.sh
    (cd "$cache" && echo 'd578abb9954962500faae652327c65778da93aecc57179ef62ccc202f495cbc7  bootstrap-vitasdk.sh' | sha256sum --check --status)
    VITASDK_CHANNEL=2026.08 bash "$installer" --install-dir "$VITASDK"
fi
export PATH="$VITASDK/bin:$PATH"
if [[ -z $(find "$VITASDK/arm-vita-eabi" -iname SDL3Config.cmake -print -quit) ]]; then
    echo 'Installing SDL3 for the Vita.'
    "$VITASDK/bin/vdpm" pacman -- --sync --needed --noconfirm sdl3
fi
flock -u 8

echo 'Preparing a private working copy. Your download folder may contain spaces.'
archive=$(mktemp "$cache/inputs.XXXXXXXX")
stage_output=
tar --sort=name --mtime=@0 --owner=0 --group=0 -cf "$archive" native tools reference/*.patch reference/studies \
    release/vita/launch-art.svg release/vita/title-screen.png roms/vr.zip roms/model1io.zip
read -r key _ < <(sha256sum "$archive")
work="$cache/jobs/$key"
mkdir -p "$work"
exec 7>"$work/job.lock"
if ! flock -n 7; then
    echo 'Another window is building this same game. Waiting for its result.'
    flock 7
fi
if [[ ! -e $work/.inputs-ready ]]; then
    tar --no-same-owner --touch -xf "$archive" -C "$work"
    find "$work/tools" -name '*.sh' -exec chmod u+x {} +
    touch "$work/.inputs-ready"
fi
echo 'Building your game. Keep this window open until it says Ready for VitaShell.'
show_progress() {
    local line
    while IFS= read -r line || [[ -n $line ]]; do
        if [[ $line == '[Vita] '* ]]; then
            printf '%s\n' "${line#\[Vita\] }"
        elif [[ $line =~ ^\[([0-9]+)/([0-9]+)\] ]]; then
            printf 'Building the Vita game: %s of %s steps finished.\n' "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}"
        fi
    done
}
if ! (cd "$work" && VR_BUILD_PROGRESS=1 ./tools/build-linked-release.sh) 2>&1 |
    tee -a "$log" | show_progress >&3; then
    printf '\nLast messages from the build:\n' >&3
    tail -n 12 -- "$log" >&3
    exit 1
fi

out="$kit/builds/Vita transfer"
result="$work/builds/Vita transfer"
[[ -s "$result/vr-linked-racing.vpk" ]] || { echo 'The build produced no VPK.'; exit 1; }
if [[ ! -d $out ]] || ! diff -qr -- "$result" "$out" >/dev/null; then
    stage_output=$(mktemp -d "$kit/builds/.vita-transfer.XXXXXXXX")
    cp -R "$result/." "$stage_output/"
    if [[ -e $out ]]; then
        previous=$(mktemp -d "$kit/builds/previous-transfer.XXXXXXXX")
        mv -- "$out" "$previous/"
        if ! mv -- "$stage_output" "$out"; then mv -- "$previous/Vita transfer" "$out"; exit 1; fi
    else
        mv -- "$stage_output" "$out"
    fi
    stage_output=
fi
printf '\nReady for VitaShell!\n%s/vr-linked-racing.vpk\n\nCopy this one VPK to your Vita and select it in VitaShell to install.\n' "$out"
if [[ $platform == linux && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]] && command -v xdg-open >/dev/null; then
    xdg-open "$out" 7>&- 8>&- 9>&- </dev/null >/dev/null 2>&1 &
fi
