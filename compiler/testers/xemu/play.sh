#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# xemu 0.8.139 under Xvfb on the PC, in WSL distro libdragon, drawn by llvmpipe. It needs the owner's MCPX ROM, BIOS and disk image,
# which stay in a tester-only folder on the PC, outside any repo, and are never copied anywhere else. Install: install.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/xbox-tester-only/run/xemu-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.iso" < "$rom"
put "$remote/report.py" < "$here/report.py"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 4 + 300))
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
