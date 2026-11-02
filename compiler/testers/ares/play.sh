#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# ares has no scripted mode, so testers/ares/ares_tester.cpp runs ares v148's own cores with no window. It lives on
# the PC, in WSL distro libdragon, under ~/work/tools/ares: `sh build.sh ~/work/tools/ares`, from the v148 tarball.
set -eu
rom=$1; out=$2; name=$3; frames=$4
case "$rom" in *.nes) system=nes ;; *.gg) system=gg ;; *.sms) system=sms ;; *) echo "ares tester: what is $rom?" >&2; exit 2 ;; esac
remote=/tmp/molten-gate-$$
wsl() { ssh windows "wsl -d libdragon -- bash -c \"$1\""; }
wsl "mkdir -p $remote"
trap 'wsl "rm -rf $remote"' EXIT
wsl "cat > $remote/rom" < "$rom"
# Long enough for a ROM that runs slow, then it sits on its last frame.
wsl "~/work/tools/ares/ares_tester $system $remote/rom $remote/$name $((frames * 4 + 300))"
wsl "base64 -w0 $remote/$name.sav" | tr -d '\000\r' | base64 -d > "$out/$name.sav"
wsl "base64 -w0 $remote/$name.ppm" | tr -d '\000\r' | base64 -d > "$out/$name.ppm"
