#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Cemu 2.6 under Xvfb on the PC, in WSL distro libdragon, drawn through OpenGL on llvmpipe. No Nintendo firmware or keys:
# the .rpx is homebrew and runs on Cemu's own system libraries. report.py finds the report in the guest's memory. Install:
# install.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/es/run/cemu-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.rpx" < "$rom"
put "$remote/report.py" < "$here/report.py"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 4 + 300))
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
