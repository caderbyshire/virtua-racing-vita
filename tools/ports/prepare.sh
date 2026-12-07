#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
src="$root/builds/linked-ports/source"
revision=557d63240b91b8768cd89f30f7039ed63053d61f
mkdir -p "$(dirname "$src")"
if [[ ! -d $src/.git ]]; then
    git clone --quiet --no-checkout "${VR_UPSTREAM:-$root/reference/model1-recomps}" "$src"
    git -C "$src" checkout --quiet --detach "$revision"
fi
[[ $(git -C "$src" rev-parse HEAD) == "$revision" ]]
patches=()
for name in vita-latency vita-remote-playout vita-linked-field; do
    part="$root/builds/linked-ports/$name.patch"
    python3 - "$root/reference/studies/$name.patch" "$part" <<'PY'
from pathlib import Path
import re, sys
sections = re.split(r'(?=^--- (?:a/|/dev/null))', Path(sys.argv[1]).read_text(), flags=re.M)
prefix = 'reference/model1-recomps/'
Path(sys.argv[2]).write_text(''.join(s.replace('a/'+prefix,'a/',1).replace('b/'+prefix,'b/',1)
                                    for s in sections if '\n+++ b/'+prefix in s))
PY
    patches+=("$part")
done
patches+=("$root/reference/linked-ports.patch" "$root/reference/android-touch-driving.patch")
for patch in "$root"/reference/linked-ports-*.patch; do
    [[ ! -f $patch ]] || patches+=("$patch")
done
"$root/tools/prepare-arcade-source.sh" "$src" "${patches[@]}" "$root/reference/android-scanlines.patch" "$root/reference/lan-room-menu.patch"
python3 "$root/tools/ports/credits.py" "$src"

if ! cmp -s "$root/native/ports/rom_pack.h" "$src/src/machine/rom_pack.h"; then
    cp "$root/native/ports/rom_pack.h" "$src/src/machine/rom_pack.h"
fi
