#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# RPCS3 under Xvfb on the PC, in WSL distro libdragon, drawn through OpenGL on llvmpipe. It runs the PS3's own system
# modules from the owner's firmware, which install.sh put in RPCS3's folder; the game is a homebrew SELF. The game prints
# its report to the TTY, and report.py reads it from RPCS3's TTY.log.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/es/run/rpcs3-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.self" < "$rom"
put "$remote/report.py" < "$here/report.py"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 4 + 600))
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
