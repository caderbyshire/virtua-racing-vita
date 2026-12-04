#!/bin/sh
if command -v magick >/dev/null; then exec magick "$@"; fi
exec convert "$@"
