#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Runs testers/ares-n64/ares_n64_tester on the PC, in WSL distro libdragon, under ~/work/tools/ares.
set -eu
rom=$1; out=$2; name=$3; frames=$4
remote=/tmp/molten-n64-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
wsl mkdir -p "$remote"
trap 'wsl rm -rf "$remote"' EXIT
wsl tee "$remote/rom" < "$rom" > /dev/null
wsl /root/work/tools/ares/ares_n64_tester "$remote/rom" "$remote/$name" "$frames"
wsl cat "$remote/$name.sav" > "$out/$name.sav"
wsl cat "$remote/$name.ppm" > "$out/$name.ppm"
