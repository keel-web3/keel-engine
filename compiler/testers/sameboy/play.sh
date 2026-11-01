#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# SameBoy's sameboy_tester on yuna-mbp. It takes no scripted keys, so a replay is built into the ROM.
set -eu
rom=$1; out=$2; name=$3; frames=$4
case "$rom" in *.gbc) mode=--cgb; boot=cgb_boot.bin; ext=gbc ;; *) mode=--dmg; boot=dmg_boot.bin; ext=gb ;; esac
remote=work/molten-gate-$$
ssh yuna-mbp "mkdir -p ~/$remote"
trap 'ssh yuna-mbp "rm -rf ~/$remote"' EXIT
scp -q "$rom" "yuna-mbp:$remote/$name.$ext"
ssh yuna-mbp "cd ~/$remote && T=~/work/tools/sameboy-tester; \$T/sameboy_tester $mode --sav --length $((frames / 20 + 14)) --boot \$T/$boot $name.$ext 2>/dev/null"
scp -q "yuna-mbp:$remote/$name.sav" "yuna-mbp:$remote/$name.bmp" "$out/"
if ssh yuna-mbp "test -f ~/$remote/$name.log"; then scp -q "yuna-mbp:$remote/$name.log" "$out/"; cat "$out/$name.log"; fi
