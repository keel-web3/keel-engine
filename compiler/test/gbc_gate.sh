#!/bin/sh
# The GBC gate: a cut's ROM plays its replay in sameboy_tester on yuna-mbp, CGB mode with cgb_boot.bin, and its checkpoints
# are held to the same cut's native run. Usage: compiler/test/gbc_gate.sh ENTRY REPLAY OUT_DIR [SCREENSHOT_FRAMES...]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
molten="$here/../build/molten"
entry=$1; replay=$2; out=$3
shift 3
remote=work/molten-gate-$$
ssh yuna-mbp "mkdir -p ~/$remote"
trap 'ssh yuna-mbp "rm -rf ~/$remote"' EXIT
play() { # dir name seconds
  scp -q "$1/game.gbc" "yuna-mbp:$remote/$2.gbc"
  ssh yuna-mbp "cd ~/$remote && T=~/work/tools/sameboy-tester; \$T/sameboy_tester --cgb --sav --length $3 --boot \$T/cgb_boot.bin $2.gbc 2>/dev/null"
  scp -q "yuna-mbp:$remote/$2.sav" "yuna-mbp:$remote/$2.bmp" "$out/"
  if ssh yuna-mbp "test -f ~/$remote/$2.log"; then scp -q "yuna-mbp:$remote/$2.log" "$out/"; cat "$out/$2.log"; fi
}
mkdir -p "$out"
"$molten" build --target gbc "$entry" -o "$out/full" --replay "$replay" --json
frames=$(node -e "console.log(JSON.parse(require('fs').readFileSync('$replay','utf8')).frames)")
play "$out/full" full $((frames / 60 + 14))
node "$here/gbc_compare.mjs" "$out/full" "$out/full.sav" "$replay" "$molten"
for f in "$@"; do
  "$molten" build --target gbc "$entry" -o "$out/at$f" --replay "$replay" --frames "$f" --json >/dev/null
  play "$out/at$f" "at$f" $((f / 60 + 14))
done
