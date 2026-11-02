#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Azahar 2126.2 under Xvfb on the PC, in WSL distro libdragon, with its software renderer so the framebuffer in memory is what
# was drawn. A 3DSX runs on Azahar's HLE services, with no Nintendo firmware. The ROM writes both files to the virtual SD.
# AZAHAR_NEW=true runs the New 3DS model.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/fg/run/azahar-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote/config/azahar-emu"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.3dsx" < "$rom"
printf '%s\n' '[Renderer]' 'graphics_api\default=false' 'graphics_api=0' 'frame_limit\default=false' 'frame_limit=0' '[System]' 'is_new_3ds\default=false' "is_new_3ds=${AZAHAR_NEW:-false}" '[UI]' 'firstStart\default=false' 'firstStart=false' | put "$remote/config/azahar-emu/qt-config.ini"
put "$remote/run.sh" < "$here/run.sh"
noin bash "$remote/run.sh" "$remote" $((frames / 2 + 300))
noin cat "$remote/data/azahar-emu/sdmc/molten.sav" > "$out/$name.sav"
noin cat "$remote/data/azahar-emu/sdmc/molten.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
