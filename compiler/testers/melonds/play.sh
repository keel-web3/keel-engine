#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Runs testers/melonds/melonds_tester on the PC, in WSL distro libdragon, under ~/work/tools/melonds.
set -eu
rom=$1; out=$2; name=$3; frames=$4
remote=/tmp/molten-ds-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
wsl tee "$remote/rom" < "$rom" > /dev/null
noin /root/work/tools/melonds/melonds_tester "$remote/rom" "$remote/$name" "$frames"
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
