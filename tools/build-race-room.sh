#!/bin/sh
set -eu
cd "$(dirname "$(realpath "$0")")/.."
src="$PWD/native/race-room"
out="$PWD/builds/race-room"
jdk="${JAVA_HOME:-$PWD/.toolchains/android-host/jdk}"
mkdir -p "$out"
work=$(mktemp -d "$out/build.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/pc" "$work/android" "$work/dex" "$work/notices/META-INF" "$work/apk-assets"
licence="$PWD/LICENSE"
if [ ! -f "$licence" ]; then licence="$PWD/release/vita/LICENSE"; fi
cp "$licence" "$work/notices/META-INF/LICENSE"
cp "$licence" "$work/apk-assets/LICENSE.txt"
"$jdk/bin/javac" --release 8 -d "$work/pc" "$src"/java/vr/room/*.java
"$jdk/bin/jar" cf "$work/core.jar" -C "$work/pc" .
"$jdk/bin/javac" --release 8 -cp "$work/pc" -d "$work/pc" "$src"/desktop/vr/room/*.java
"$jdk/bin/jar" cfe "$work/vr-race-room.jar" vr.room.DesktopMain -C "$work/pc" . -C "$work/notices" META-INF/LICENSE
if [ "${1:-}" = --pc-only ]; then
    mv "$work/vr-race-room.jar" "$out/"
    exit 0
fi
sdk="${ANDROID_HOME:-$PWD/.toolchains/android-sdk}"
bt="$sdk/build-tools/35.0.0"
platform="$sdk/platforms/android-35/android.jar"
export JAVA_HOME="$jdk" PATH="$jdk/bin:$PATH"
"$jdk/bin/javac" --release 8 -cp "$platform:$work/pc" -d "$work/android" "$src"/android/vr/room/*.java
"$jdk/bin/jar" cf "$work/service.jar" -C "$work/android" .
"$bt/d8" --min-api 26 --lib "$platform" --output "$work/dex" "$work/core.jar" "$work/service.jar"
"$bt/aapt2" link -A "$work/apk-assets" -I "$platform" --manifest "$src/android/AndroidManifest.xml" -o "$work/base.apk"
(cd "$work/dex" && zip -q "$work/base.apk" classes.dex)
"$bt/zipalign" -f 4 "$work/base.apk" "$work/aligned.apk"
key="${VR_ROOM_KEYSTORE:-$PWD/builds/android/android-user/debug.keystore}"
if [ -z "${VR_ROOM_KEYSTORE:-}" ]; then
    key="$work/debug.keystore"
    if [ -f "$out/debug.keystore" ]; then key="$out/debug.keystore"
    elif [ -f "$PWD/builds/android/android-user/debug.keystore" ]; then key="$PWD/builds/android/android-user/debug.keystore"
    else
        "$jdk/bin/keytool" -genkeypair -keystore "$key" -storepass android -keypass android -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug" >/dev/null
        cp "$key" "$out/debug.keystore"
    fi
    "$bt/apksigner" sign --ks "$key" --ks-pass pass:android --out "$work/vr-race-room.apk" "$work/aligned.apk"
else
    if [ -n "${VR_ROOM_KS_PASS_FILE:-}" ]; then
        "$bt/apksigner" sign --ks "$key" --ks-pass "file:$VR_ROOM_KS_PASS_FILE" --out "$work/vr-race-room.apk" "$work/aligned.apk"
    else
        "$bt/apksigner" sign --ks "$key" --out "$work/vr-race-room.apk" "$work/aligned.apk"
    fi
fi
"$bt/apksigner" verify "$work/vr-race-room.apk"
mv "$work/vr-race-room.apk" "$work/vr-race-room.jar" "$out/"
