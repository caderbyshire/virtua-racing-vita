#!/bin/sh
# Build the optional timing bubbles beside a prepared 00.96 source tree.
set -eu
project=$(dirname "$(dirname "$(realpath "$0")")")
release=$(realpath "${2:-$project}")
output=$(realpath -m "${1:-$project/builds/vita-latency-study}")
rom_build="$release/builds/vita-enhanced-00.96"
reference="$release/reference/model1-recomps"
export VITASDK=${VITASDK:-"$project/.toolchains/vitasdk"}
export PATH="$VITASDK/bin:$PATH"

if [ ! -f "$rom_build/generated/vr-tgp.inc" ] || [ ! -f "$reference/build/vr/maincpu.bin" ]; then
    echo "Build the 00.96 source tree once with your arcade inputs before running this script." >&2
    exit 1
fi
mkdir -p "$(dirname "$output")"
if ! mkdir "$output"; then
    echo "For an existing study checkout, use cmake --build on its build directory." >&2
    exit 1
fi
source_dir="$output/source"
checkout="$source_dir/reference/model1-recomps"
mkdir -p "$checkout" "$output/build"
cp -a --reflink=auto "$release/native" "$release/tools" "$source_dir/"
cp -a --reflink=auto "$reference/src" "$reference/third_party" "$checkout/"
share_tree() {
    if [ "${VR_WINDOWS_NATIVE:-0}" = 1 ]; then
        cp -R "$1" "$2"
    else
        ln -s "$1" "$2"
    fi
}
share_tree "$reference/assets" "$checkout/assets"
share_tree "$reference/tools" "$checkout/tools"
# Pin the desktop LAN fingerprint to the prepared 00.96 checkout. A copied
# source tree has no git metadata for the upstream Makefile to discover.
sed -nE 's/^#define (M1_VERSION|M1_DATE|M1_COMMIT) "(.*)"$/\1 ?= \2/p' "$reference/build/obj/version.h" > "$checkout/Makefile"
cat "$reference/Makefile" >> "$checkout/Makefile"
mkdir -p "$checkout/build/obj"
cp "$reference/build/obj/version.h" "$checkout/build/obj/"
share_tree "$reference/build/vr" "$checkout/build/vr"
cp -a --reflink=auto "$reference/build/musashi" "$checkout/build/"
if [ -d "$reference/build/gen" ]; then
    cp -a --reflink=auto "$reference/build/gen" "$checkout/build/"
fi
cp -a --reflink=auto "$rom_build/generated" "$rom_build/93c45.bin" "$output/build/"
patch --batch --fuzz=0 -d "$source_dir" -p1 < "$project/reference/studies/vita-latency.patch"
if [ "${VR_LINKED_FIELD:-0}" = 1 ]; then
    patch --batch --fuzz=0 -d "$source_dir" -p1 < "$project/reference/studies/vita-remote-playout.patch"
    patch --batch --fuzz=0 -d "$source_dir" -p1 < "$project/reference/studies/vita-linked-field.patch"
    if [ "${VR_PLAYABLE_ONLY:-OFF}" = ON ]; then
        patch --batch --fuzz=0 -d "$source_dir" -p1 < "$project/reference/studies/vita-panel-resolution.patch"
    fi
fi
cd "$output/build"
if [ "${VR_WINDOWS_NATIVE:-0}" = 1 ]; then
    # CMake and Ninja are native executables. Save drive-qualified asset paths in their build files.
    VITASDK=$(cygpath -m "$VITASDK")
    VR_RELEASE_ART=$(cygpath -m "$VR_RELEASE_ART")
    VR_MENU_BACKGROUND=$(cygpath -m "$VR_MENU_BACKGROUND")
    export VITASDK VR_RELEASE_ART VR_MENU_BACKGROUND
fi
cmake -S ../source/native/arcade -B . -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DVR_VITA_0096=ON -DVR_GXM_STAGE_TRACE=ON -DVR_PLAYABLE_ONLY="${VR_PLAYABLE_ONLY:-OFF}"
if [ "${VR_PLAYABLE_ONLY:-OFF}" = ON ]; then
    cmake --build . --parallel "${JOBS:-4}" --target vr-linked-racing.vpk
elif [ "${VR_LINKED_FIELD:-0}" = 1 ]; then
    cmake --build . --parallel "${JOBS:-4}" --target vr-field-buffer.vpk vr-four-lap.vpk vr-eight-lap.vpk vr-host-limits.vpk
else
    cmake --build . --parallel "${JOBS:-4}"
fi
