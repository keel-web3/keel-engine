#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# PCSX-Redux with no window on the PC, in WSL distro libdragon, on its own OpenBIOS, so no Sony firmware is involved.
# testers/pcsx-redux/report.lua reads the replay's report out of RAM. See build.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/tmp/molten-ps1-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
wsl tee "$remote/game.exe" < "$rom" > /dev/null
wsl tee "$remote/report.lua" < "$here/report.lua" > /dev/null
printf 'WANT=%s\nOUT="%s/%s"\n' "$frames" "$remote" "$name" | wsl tee "$remote/want.lua" > /dev/null
noin timeout $((frames / 8 + 300)) /root/work/tools/pcsx-redux/pcsx-redux -no-ui -portable -bios /root/work/tools/pcsx-redux/src/mips/openbios/openbios.bin -run -loadexe "$remote/game.exe" -dofile "$remote/want.lua" -dofile "$remote/report.lua" -stdout 2>&1 | tail -3
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
