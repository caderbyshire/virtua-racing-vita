#!/bin/sh
set -eu
out=$1
assets=$2
here=$(dirname "$(realpath "$0")")
mkdir -p "$out"
"${HOSTCC:-cc}" "$here/bake-menu-font.c" $(pkg-config --cflags --libs freetype2) -o "$out/bake-font"
"$out/bake-font" "$assets/fonts/BarlowCondensed-SemiBold.ttf" 30 "$out/body.fnt"
"$out/bake-font" "$assets/fonts/BarlowCondensed-BoldItalic.ttf" 60 "$out/title.fnt"

# Frame the player's car and Bay Bridge in the open half of the menu.
background=${VR_MENU_BACKGROUND:-$assets/games/vr/screenshots/bay-bridge.png}
sh "$here/release-magick.sh" -size 960x544 xc:'#0a1327' \
    \( "$background" -crop 940x602+210+110 +repage -resize '675x488^' -gravity center -extent 675x488 \) \
    -gravity northwest -geometry +285+0 -composite \
    \( -size 1x335 gradient:'#0a1327ff-#0a132700' -rotate -90 +repage -resize '335x488!' \) \
    -geometry +285+0 -composite -alpha off -type TrueColor "BMP3:$out/backdrop.bmp"
