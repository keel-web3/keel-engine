#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Flycast 2.7 under Xvfb on the PC, in WSL distro libdragon, on its own HLE BIOS, so no Sega firmware is involved. report.lua
# reads the report out of RAM, and the picture is Flycast's window, drawn by llvmpipe.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/fg/run/flycast-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote/config/flycast"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.elf" < "$rom"
put "$remote/config/flycast/flycast.lua" < "$here/report.lua"
printf '%s\n' '[config]' 'rend.vsync = no' 'Dreamcast.Cable = 3' | put "$remote/config/flycast/emu.cfg"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" "$name" $((frames / 8 + 300))
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
