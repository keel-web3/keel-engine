#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# mGBA's own core with no window, on the PC in WSL distro libdragon. A replay is built into the ROM.
set -eu
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/t16/run/gate-$$
wsl() { ssh windows "wsl -d libdragon -u root -- bash -c \"$1\""; }
wsl "mkdir -p $remote"
trap 'wsl "rm -rf $remote"' EXIT
wsl "cat > $remote/rom.gba" < "$rom"
# The ROM sits on its last frame after that, and the picture is taken there.
wsl "/root/work/tools/t16/mgba/mgba_tester $remote/rom.gba $remote/$name $((frames + 120))"
wsl "cat $remote/$name.sav" > "$out/$name.sav"
wsl "cat $remote/$name.ppm" > "$out/$name.ppm"
