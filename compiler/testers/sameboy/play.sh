#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# SameBoy's sameboy_tester, installed here by `molten tools`, or on yuna-mbp. It takes no scripted keys, so a replay is built into the ROM.
set -eu
rom=$1; out=$2; name=$3; frames=$4
case "$rom" in *.gbc) mode=--cgb; boot=cgb_boot.bin; ext=gbc ;; *) mode=--dmg; boot=dmg_boot.bin; ext=gb ;; esac
# KEEL_TESTER_HOME is the tester `molten tools` installed here (replay_gate.sh sets it): it runs on this machine.
if [ -n "${KEEL_TESTER_HOME:-}" ] && [ -x "$KEEL_TESTER_HOME/sameboy_tester" ]; then
  T=$KEEL_TESTER_HOME
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  cp "$rom" "$work/$name.$ext"
  (cd "$work" && "$T/sameboy_tester" $mode --sav --length $((frames / 20 + 14)) --boot "$T/$boot" "$name.$ext" 2>/dev/null)
  cp "$work/$name.sav" "$work/$name.bmp" "$out/"
  if [ -f "$work/$name.log" ]; then cp "$work/$name.log" "$out/"; cat "$out/$name.log"; fi
  exit 0
fi
# Otherwise the one set up by hand on yuna-mbp.
remote=work/molten-gate-$$
ssh yuna-mbp "mkdir -p ~/$remote"
trap 'ssh yuna-mbp "rm -rf ~/$remote"' EXIT
scp -q "$rom" "yuna-mbp:$remote/$name.$ext"
ssh yuna-mbp "cd ~/$remote && T=~/work/tools/sameboy-tester; \$T/sameboy_tester $mode --sav --length $((frames / 20 + 14)) --boot \$T/$boot $name.$ext 2>/dev/null"
scp -q "yuna-mbp:$remote/$name.sav" "yuna-mbp:$remote/$name.bmp" "$out/"
if ssh yuna-mbp "test -f ~/$remote/$name.log"; then scp -q "yuna-mbp:$remote/$name.log" "$out/"; cat "$out/$name.log"; fi
