#!/usr/bin/env bash
set -eu
export VITASDK=Y:/vitasdk
export PATH="/y/vitasdk/bin:/ucrt64/bin:/usr/bin"
ref=(/y/jobs/*/reference/model1-recomps)
make -C "${ref[0]}" -j4 CC=clang CXX=clang++ TARGET_OS=windows EXTRA_CFLAGS=-D_USE_MATH_DEFINES build/bin/model1cov build/bin/v60recomp build/musashi/m68kops.c
file "${ref[0]}/build/bin/model1cov.exe" | grep -F 'PE32+'
test -s "${ref[0]}/build/musashi/m68kops.c"
src=$(cygpath -m "$VR_WINDOWS_KIT")/.github/windows-test/sample
cmake -S "$src" -B Y:/test-vpk -G Ninja -DCMAKE_TOOLCHAIN_FILE=Y:/vitasdk/share/vita.toolchain.cmake
cmake --build Y:/test-vpk
python3 - <<'PY'
from zipfile import ZipFile
with ZipFile('Y:/test-vpk/check.vpk') as pkg:
    assert pkg.testzip() is None
    assert pkg.read('eboot.bin')[:4] == b'SCE\0'
    assert b'NATIVE001' in pkg.read('sce_sys/param.sfo')
print('Built and verified a synthetic Vita VPK with Windows-native tools.')
PY
