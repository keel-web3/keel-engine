#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# ares has no scripted mode, so testers/ares16/ares16_tester.cpp runs ares v148's own cores with no window. It lives on
# the PC, in WSL distro libdragon, under ~/work/tools/t16/ares16: `sh build.sh ~/work/tools/ares ~/work/tools/t16/ares16`.
set -eu
rom=$1; out=$2; name=$3; frames=$4
case "$rom" in *.md) system=md ;; *.sfc) system=snes ;; *) echo "ares16 tester: what is $rom?" >&2; exit 2 ;; esac
remote=/root/work/tools/t16/run/gate-$$
wsl() { ssh windows "wsl -d libdragon -u root -- bash -c \"$1\""; }
wsl "mkdir -p $remote"
trap 'wsl "rm -rf $remote"' EXIT
wsl "cat > $remote/rom" < "$rom"
# Long enough for a ROM that runs slow, then it sits on its last frame.
wsl "/root/work/tools/t16/ares16/ares16_tester $system $remote/rom $remote/$name $((frames * 2 + 300))"
wsl "cat $remote/$name.sav" > "$out/$name.sav"
wsl "cat $remote/$name.ppm" > "$out/$name.ppm"
