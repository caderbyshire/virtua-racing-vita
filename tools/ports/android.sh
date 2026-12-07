#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out="$root/builds/linked-ports"
src="$out/source"
export TMPDIR="$out/tmp"
mkdir -p "$TMPDIR" "$out/Android"
"$root/tools/ports/prepare.sh"
mkdir -p "$src/build"
if [[ ! -e $src/build/deps && -d $root/reference/model1-recomps/build/deps ]]; then
    ln -s "$root/reference/model1-recomps/build/deps" "$src/build/deps"
fi
export ANDROID_HOME=${ANDROID_HOME:-$root/.toolchains/android-sdk}
export JAVA_HOME=${JAVA_HOME:-$root/.toolchains/android-host/jdk}
export GRADLE_USER_HOME=${GRADLE_USER_HOME:-$root/builds/android/gradle}
export ANDROID_USER_HOME=${ANDROID_USER_HOME:-$root/builds/android/android-user}
export JAVA_TOOL_OPTIONS="-Djava.io.tmpdir=$TMPDIR"
export PATH="$JAVA_HOME/bin:$PATH"
export CMAKE_BUILD_PARALLEL_LEVEL=${JOBS:-3}
cd "$src"
tools/android/build.sh :app:assembleVrRelease --max-workers="$CMAKE_BUILD_PARALLEL_LEVEL" --no-watch-fs --console=plain
unsigned=tools/android/app/build/outputs/apk/vr/release/app-vr-release-unsigned.apk
signer="$ANDROID_HOME/build-tools/35.0.0/apksigner"
if [[ -n ${VR_SIGNING_KEY:-} ]]; then
    "$signer" sign --v4-signing-enabled false --ks "$VR_SIGNING_KEY" --out "$out/Android/VR Linked.apk.new" "$unsigned"
else
    "$signer" sign --v4-signing-enabled false --ks "$ANDROID_USER_HOME/debug.keystore" --ks-pass pass:android --out "$out/Android/VR Linked.apk.new" "$unsigned"
fi
"$signer" verify "$out/Android/VR Linked.apk.new"
mv "$out/Android/VR Linked.apk.new" "$out/Android/VR Linked.apk"
