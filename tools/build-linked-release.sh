#!/bin/sh
set -eu
cd "$(dirname "$(realpath "$0")")/.."
root=$PWD
ref=reference/model1-recomps
commit=557d63240b91b8768cd89f30f7039ed63053d61f
for name in vr.zip model1io.zip; do
    if [ ! -r "roms/$name" ]; then echo "Place your own $name in the kit's roms folder." >&2; exit 1; fi
done
export VITASDK=${VITASDK:-/usr/local/vitasdk}
export PATH="$VITASDK/bin:$PATH"
test -x "$VITASDK/bin/arm-vita-eabi-g++" || { echo "Set VITASDK to the installed VitaSDK directory." >&2; exit 1; }
if [ ! -d "$ref/.git" ]; then
    echo '[Vita] Downloading the arcade build tools.'
    mkdir -p reference
    git clone --no-checkout https://github.com/svera/model1-recomps.git "$ref"
    git -C "$ref" checkout --detach "$commit"
fi
test "$(git -C "$ref" rev-parse HEAD)" = "$commit" || { echo "Use the pinned upstream revision in BUILDING.md." >&2; exit 1; }
export VR_RELEASE_ART="$root/builds/release-art"
mkdir -p "$ref/roms" "$VR_RELEASE_ART" builds/compiler-tmp
cp native/arcade/art/template.xml "$VR_RELEASE_ART/"
cp release/vita/title-screen.png "$VR_RELEASE_ART/title.png"
export TMPDIR="$root/builds/compiler-tmp"
for name in vr.zip model1io.zip; do cmp -s "roms/$name" "$ref/roms/$name" || cp "roms/$name" "$ref/roms/$name"; done
if [ "${VR_WINDOWS_NATIVE:-0}" = 1 ]; then
    cp release/vita/prepared-menu/pic0.png release/vita/prepared-menu/icon0.png "$VR_RELEASE_ART/"
    export VR_PREPARED_MENU=$(cygpath -m "$root/release/vita/prepared-menu")
else
    sh tools/release-magick.sh -background none release/vita/launch-art.svg -resize 960x544^ -gravity center -extent 960x544 -strip "PNG8:$VR_RELEASE_ART/pic0.png"
    sh tools/release-magick.sh -background none release/vita/launch-art.svg -resize 128x128^ -gravity center -extent 128x128 -strip "PNG8:$VR_RELEASE_ART/icon0.png"
fi
export VR_MENU_BACKGROUND="$root/release/vita/launch-art.svg"
# All cabinets and the standalone room use the upstream game fingerprint from this pinned release.
export M1_VERSION=v0.9.3 M1_COMMIT=557d632
echo '[Vita] Preparing the arcade program. On the first build, six driving checks will run.'
tools/build-arcade-vita.sh --prepare-linked
echo '[Vita] Preparing and compiling the Vita game.'
# Reuse the private build only for identical sources, inputs and compiler.
key=$({ find native tools reference/studies -type f ! -path '*/__pycache__/*' -print0 | sort -z | xargs -0 sha256sum
        sha256sum roms/*.zip reference/*.patch release/vita/launch-art.svg release/vita/title-screen.png
        arm-vita-eabi-g++ --version; } | sha256sum | cut -c1-16)
study="$root/builds/linked-$key"
if [ -f "$study/build/build.ninja" ]; then
    (cd "$study/build" && cmake --build . --parallel "${JOBS:-4}" --target vr-linked-racing.vpk)
else
    if [ -e "$study" ]; then mv "$study" "$(mktemp -d "$root/builds/interrupted.XXXXXX")/prior"; fi
    VR_LINKED_FIELD=1 VR_PLAYABLE_ONLY=ON tools/build-vita-latency-study.sh "$study"
fi
out="builds/Vita transfer"
echo '[Vita] Finishing your VPK.'
mkdir -p "$out"
install -m 644 "$study/build/vr-linked-racing.vpk" "$out/vr-linked-racing.vpk.new"
python3 tools/ports/credits.py --vita-vpk "$out/vr-linked-racing.vpk.new"
mv -f "$out/vr-linked-racing.vpk.new" "$out/vr-linked-racing.vpk"
echo "Ready for VitaShell: $out/vr-linked-racing.vpk"
