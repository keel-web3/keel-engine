#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav (the report) and NAME.png (the last frame).
# Xenia Canary 9369464 on the PC's Windows side, drawing through D3D12 on its GPU. No Microsoft files, keys or firmware:
# Xenia emulates the kernel itself, and the .xex is unsigned homebrew. The game writes its report beside itself, which
# Xenia allows with allow_game_relative_writes, and the picture is Xenia's window, taken with PrintWindow. Runs from the
# Mac or from inside WSL (through the gate's ssh shim). Install: install.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/xenia-run/$name-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.xex" < "$rom"
put "$remote/run.sh" < "$here/run.sh"
put "$remote/run.ps1" < "$here/run.ps1"
status=0
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 60 + 120)) || status=$?
noin cat "$remote/$name.log" > "$out/$name.xenia.log" || true
if [ $status != 0 ]; then
  noin cat "$remote/$name.screen.png" > "$out/$name.screen.png" || true
  exit $status
fi
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.png" > "$out/$name.png"
test -s "$out/$name.sav" && test -s "$out/$name.png"
