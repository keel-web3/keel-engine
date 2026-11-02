#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# PCSX2 2.8.2 under Xvfb on the PC, in WSL distro libdragon, with its software GS. It needs the BIOS from the owner's console,
# which stays in a tester-only folder on the PC, outside any repo, and is never copied anywhere else. Install: install.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/ps2-tester-only/run/pcsx2-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote/config/PCSX2/inis"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.elf" < "$rom"
put "$remote/config/PCSX2/inis/PCSX2.ini" < "$here/PCSX2.ini"
put "$remote/pine.py" < "$here/pine.py"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 8 + 300))
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
