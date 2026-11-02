#!/bin/sh
# Tester contract: play.sh ROM OUT_DIR NAME FRAMES. Leaves OUT_DIR/NAME.sav and a picture of the last frame.
# Dolphin 2609, under Xvfb, its software renderer so the screen in RAM is what was drawn, on the PC in WSL distro libdragon.
# No Nintendo firmware: GameCube runs with Dolphin's HLE IPL and Wii with its HLE IOS. molten-report.patch keeps RAM in a file
# once the game raises its flag, and unpack.py takes that apart. See build.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
rom=$1; out=$2; name=$3; frames=$4
remote=/root/work/tools/fg/run/dolphin-$$
wsl() { ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- "$@"; }
noin() { wsl "$@" < /dev/null; }
# Not tee: over Windows ssh, its echo back stalls on a large file.
put() { ssh -o ConnectTimeout=8 windows "wsl -d libdragon -u root -- bash -c \"cat > $1\""; }
noin mkdir -p "$remote"
trap 'noin rm -rf "$remote"' EXIT
put "$remote/game.elf" < "$rom"
put "$remote/unpack.py" < "$here/unpack.py"
# Windows' ssh loses quotes, and the backend's name has a space, so the command goes as a script.
cat > "$out/$name.run" <<EOF
env MOLTEN_OUT=$remote/ram LIBGL_ALWAYS_SOFTWARE=1 timeout $((frames / 2 + 300)) xvfb-run -a /root/work/tools/fg/dolphin/build/Binaries/dolphin-emu-nogui -u $remote/user -p x11 -v "Software Renderer" -a HLE -C Dolphin.Core.EmulationSpeed=0 -C Dolphin.DSP.Backend=No -C Dolphin.Core.CPUThread=False -C GFX.Hacks.XFBToTextureEnable=False -C GFX.Hacks.ImmediateXFBEnable=False -C Dolphin.Core.FallbackRegion=1 -e $remote/game.elf 2>&1 | tail -3
EOF
put "$remote/run.sh" < "$out/$name.run"
rm -f "$out/$name.run"
noin bash "$remote/run.sh"
noin python3 -I "$remote/unpack.py" "$remote/ram" "$remote/$name"
noin cat "$remote/$name.sav" > "$out/$name.sav"
noin cat "$remote/$name.ppm" > "$out/$name.ppm"
test -s "$out/$name.sav" && test -s "$out/$name.ppm"
