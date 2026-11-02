#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. ROM is a page's index.html; leaves OUT_DIR/NAME.json and a picture at the last frame.
set -eu
exec node "$(dirname "$0")/play.mjs" "$(dirname "$1")" "$2" "$3" "stops=$4" "${MOLTEN_BROWSER:-chrome}"
