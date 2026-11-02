#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# PPSSPPHeadless 1.20.4 with its software GPU on the PC, in WSL distro libdragon, with no PSP firmware at all. The ROM writes
# both files to host0 from VRAM and RAM, and ends itself. The software GPU is used so VRAM holds what the GE really drew.
set -eu
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/fg/run/psp-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/EBOOT.PBP" < "$rom"
noin timeout $((frames / 4 + 300)) /root/work/tools/fg/ppsspp/build/PPSSPPHeadless --root "$remote" --graphics=software --timeout=$((frames / 4 + 280)) "$remote/EBOOT.PBP" 2>&1 | tail -3
noin cat "$remote/molten.sav" > "$out/$name.sav"
noin cat "$remote/molten.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
