#!/bin/sh
set -eu
cd "$(dirname "$(realpath "$0")")/.."
export VITASDK=${VITASDK:-"$PWD/.toolchains/vitasdk"}
export PATH="$VITASDK/bin:$PATH"
ref="$PWD/reference/model1-recomps"
out="$PWD/builds/vita-arcade"
candidate=OFF
case "${1:-}" in
    --prepare-linked) candidate=ON; out="$PWD/builds/vita-enhanced-00.96" ;;
    --enhanced-0096) candidate=ON; out="$PWD/builds/vita-enhanced-00.96" ;;
    "") ;;
    *) echo "Usage: $0 [--enhanced-0096]" >&2; exit 2 ;;
esac
jobs=${JOBS:-4}
mkdir -p "$out"
python3 - "$ref/roms/vr.zip" "$out/93c45.bin" <<'PYTHON'
import sys
from pathlib import Path
from zipfile import ZipFile
with ZipFile(sys.argv[1]) as rom:
    data = rom.read("93c45.bin")
if len(data) != 128:
    raise SystemExit("Unexpected VR cabinet EEPROM size")
Path(sys.argv[2]).write_bytes(data)
PYTHON
tools/prepare-arcade-source.sh "$ref"
if [ "${VR_WINDOWS_NATIVE:-0}" = 1 ]; then
    export TARGET_OS=windows EXTRA_CFLAGS=-D_USE_MATH_DEFINES
fi
make -C "$ref" -j"$jobs" CC=clang CXX=clang++ "vr_EXTRA_HINTS=$PWD/native/arcade/cabinet-entries.txt" build/gen/vr_rec.cpp build/musashi/m68kops.c build/obj/version.h
python3 tools/split-rom-translation.py "$ref/build/gen/vr_rec.cpp" "$out/generated" "$ref/build/vr/maincpu.bin"
python3 tools/translate-vr-geometry.py "$ref/build/vr/tgp_program.bin" "$out/generated/vr-tgp.inc"
if [ "${1:-}" = --prepare-linked ]; then exit 0; fi
cmake -S native/arcade -B "$out" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DVR_VITA_GXM="${VR_VITA_GXM:-ON}" -DVR_VITA_GXM_PRESENT="${VR_VITA_GXM_PRESENT:-ON}" \
    -DVR_LAN_FRAME_PROFILE=OFF -DVR_BOARD_TICK_PROFILE=OFF -DVR_LINK_SOUND_AB=OFF -DVR_LINK_SOUND_CATCHUP_AB=OFF -DVR_ENHANCED_GXM=OFF -DVR_VITA_0096="$candidate" -DVR_GXM_STAGE_TRACE=OFF -DVR_GXM_FUSED_MESH=OFF -DVR_GXM_VISIBLE_PROJECTION=OFF -DVR_LINK_SOUND_ORACLE=OFF -DVR_LINK_SOUND_WAIT_TRACE=OFF
cmake --build "$out" --parallel "$jobs"

# VitaShell and Vita3K must install the same build and ROM regions.
transfer="$PWD/builds/Vita transfer"
data="$transfer/data/virtua-racing/arcade"
mkdir -p "$data"
for region in maincpu copro_tables polygons sndcpu pcm1 pcm2 copro_data tgp_program ioboard; do
    cp -u "$ref/build/vr/$region.bin" "$data/"
done
cp -u "$out/93c45.bin" "$data/"
stage_package() {
    install -m 644 "$out/$1" "$transfer/$2.new"
    mv -f "$transfer/$2.new" "$transfer/$2"
}
if [ "$candidate" = ON ]; then
    stage_package vr-arcade.vpk vr-enhanced-gxm-00.96.vpk
    stage_package vr-enhanced-ab.vpk vr-gxm-benchmark-00.96.vpk
else
    stage_package vr-arcade.vpk vr-arcade.vpk
fi
