#!/usr/bin/env bash
set -euo pipefail
umask 077
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
trap 'status=$?; if [[ -n ${staging:-} ]]; then rm -rf -- "$staging"; fi; if (( status != 0 )) && [[ -t 0 ]]; then read -r -p "Could not start Race Room. Press Enter to close. " _ || :; fi; exit "$status"' EXIT
if [[ -z ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]; then
    echo 'Open VR Race Room from your desktop. For a headless host, use the Java command in README.md.'
    exit 1
fi
cache="${XDG_CACHE_HOME:-$HOME/.cache}/vr-race-room"
runtime="$cache/temurin-17.0.21.1-2"
mkdir -p "$cache"
exec 9>"$cache/runtime.lock"
flock 9
if [[ ! -x $runtime/bin/java ]]; then
    echo 'First launch: downloading the Java runtime for this room (45 MiB).'
    staging=$(mktemp -d "$cache/download.XXXXXXXX")
    curl -fLsS --retry 3 -o "$staging/java.tar.gz" 'https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jre_x64_linux_hotspot_17.0.21.1_2.tar.gz'
    (cd "$staging" && echo '5a092a0bc21de4c3d855480edd7945be9cfe157b38cdb84dac280511893bb009  java.tar.gz' | sha256sum -c)
    mkdir "$staging/runtime"
    tar -xzf "$staging/java.tar.gz" --strip-components=1 -C "$staging/runtime"
    [[ -x $staging/runtime/bin/java ]]
    mv -T "$staging/runtime" "$runtime"
    rm -rf -- "$staging"; staging=
fi
flock -u 9
"$runtime/bin/java" -jar vr-race-room.jar
