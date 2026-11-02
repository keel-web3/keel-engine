#!/bin/sh
# A pack's tester, same contract as testers/*/play.sh: play.sh ROM OUT_DIR NAME FRAMES.
set -eu
rom=$1; out=$2; name=$3
"$rom" "$out/$name.sav"
printf 'P6\n1 1\n255\n\000\000\000' > "$out/$name.ppm"
