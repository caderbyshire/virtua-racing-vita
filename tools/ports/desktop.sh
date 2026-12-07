#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out="$root/builds/linked-ports"
src="$out/source"
export TMPDIR="$out/tmp"
mkdir -p "$TMPDIR"
"$root/tools/ports/prepare.sh"
cd "$src"
export M1_VERSION=v0.9.3 M1_COMMIT=557d632
target=${1:-linux}
jobs=${JOBS:-4}
export CXXFLAGS="-std=c++20 -O2 -ffp-contract=off"
args=()
case "$target" in
linux)
    export CC=${CC:-clang} CXX=${CXX:-clang++}
    args+=("LDLIBS=-lz -Wl,--disable-new-dtags,-rpath,'\$\$ORIGIN/lib'" -W "$out/linux-obj/src/host/main_native.o")
    ;;
windows)
    prefix="$out/windows-deps"
    export CC=${CC:-x86_64-w64-mingw32-gcc} CXX=${CXX:-x86_64-w64-mingw32-g++}
    export RC=${RC:-x86_64-w64-mingw32-windres}
    export HOSTCC=${HOSTCC:-cc}
    deps="$root/reference/model1-recomps/build/deps"
    mkdir -p "$prefix"
    for dep in sdl ft; do
        if [[ $dep == sdl ]]; then
            libsrc="$deps/SDL3-3.4.18"
            flags=(-DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_STATIC=OFF)
        else
            libsrc="$deps/freetype-2.14.3"
            flags=(-DBUILD_SHARED_LIBS=OFF -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON)
        fi
        cmake -S "$libsrc" -B "$prefix/$dep-build" -G Ninja -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
            -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" -DCMAKE_RC_COMPILER="$RC" \
            -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" "${flags[@]}"
        cmake --build "$prefix/$dep-build" --parallel "$jobs"
        cmake --install "$prefix/$dep-build"
    done
    args+=(ARCH=x86_64 TARGET_OS=windows "SDL_CFLAGS=-I$prefix/include" "SDL_LIBS=$prefix/lib/libSDL3.dll.a"
        "FT_CFLAGS=-I$prefix/include/freetype2" "FT_LIBS=$prefix/lib/libfreetype.a"
        "EXTRA_CFLAGS=-D_USE_MATH_DEFINES" "LDLIBS=-lz -mwindows -static -Wl,--stack,16777216")
    ;;
*) echo "Choose linux or windows" >&2; exit 1 ;;
esac
obj="$out/$target-obj"
bin="$out/$target-bin"
make -j"$jobs" OBJ="$obj" BIN="$bin" "${args[@]}" "$bin/vr-native"
includes=(-I"$src/src/machine" -I"$src/src/core/shim_include" -I"$src/third_party/glm" -I"$root/native/ports")
if [[ $target == windows ]]; then
    sdl=(-I"$prefix/include" "$prefix/lib/libSDL3.dll.a" -static -mwindows)
    suffix=.exe
else
    sdl=(-lSDL3 '-Wl,--disable-new-dtags,-rpath,$ORIGIN/lib')
    suffix=
fi
"$CXX" -O2 -std=c++20 "${includes[@]}" "$root/native/ports/rom_builder.cpp" "$src/src/machine/model1_romset.cpp" \
    "$src/src/games/vr/romset.cpp" "${sdl[@]}" -lz -o "$bin/rom-builder$suffix"
"$CXX" -O2 -std=c++20 "$root/native/ports/wheel_setup.cpp" "${sdl[@]}" -o "$bin/wheel-setup$suffix"
