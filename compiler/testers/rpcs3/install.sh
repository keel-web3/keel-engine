#!/bin/bash
# RPCS3 on the PC, in WSL distro libdragon, under /root/work/tools/es/rpcs3. Run it there once. It's pinned.
# It fetches no firmware or keys. The owner supplies PS3UPDAT.PUP in firmware/ (from their own console); this installs it
# into RPCS3's own folder, home/, which every run uses. The firmware file is never copied anywhere else.
set -eu
# xdotool answers the install's questions; Xvfb and ImageMagick come with early-shaders-tools.sh.
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq xdotool
R=/root/work/tools/es/rpcs3
mkdir -p "$R/home" "$R/firmware"
cd "$R"
curl -fsSL -o rpcs3.AppImage https://github.com/RPCS3/rpcs3-binaries-linux/releases/download/build-f94e9f8647aeae07ea064dbafe407a41a922f485/rpcs3-v0.0.43-20315-f94e9f86_linux64.AppImage
echo '57b3b185e8e889875f2fa38f9a5904e1d63d85c711aaa1265bf01c0cd9cd47c1  rpcs3.AppImage' | sha256sum -c -
chmod +x rpcs3.AppImage
rm -rf squashfs-root && ./rpcs3.AppImage --appimage-extract > /dev/null
test -f firmware/PS3UPDAT.PUP || { echo 'put the owner'"'"'s PS3UPDAT.PUP in '"$R"'/firmware first'; exit 1; }
export HOME=$R/home XDG_CONFIG_HOME=$R/home/.config XDG_CACHE_HOME=$R/home/.cache XDG_RUNTIME_DIR=$R/home
# Its Qt needs a screen even with no window, so it gets one of its own. It asks twice before installing (the second time
# because the owner's file is older than RPCS3's newest), so this answers yes, then closes it by its PID.
Xvfb :599 -screen 0 1280x720x24 > /dev/null 2>&1 &
screen=$!
sleep 1
DISPLAY=:599 ./squashfs-root/AppRun --installfw "$R/firmware/PS3UPDAT.PUP" > install.log 2>&1 &
app=$!
for i in $(seq 1 120); do
  sleep 2
  [ -f "$R/home/.config/rpcs3/dev_flash/vsh/module/vsh.self" ] && break
  DISPLAY=:599 xdotool key alt+y 2> /dev/null || true
done
sleep 10
kids=$(pgrep -P $app); kill $app $kids; sleep 2; kill -9 $app $kids 2> /dev/null || true
kill $screen
ls "$R/home/.config/rpcs3/dev_flash/sys/external" > /dev/null && echo 'firmware installed'
# Settings for a tester: OpenGL (llvmpipe has no Vulkan here), no sound, no pop-ups or hints over the picture.
C=$R/home/.config/rpcs3/config.yml
sed -i -E -e '/^Video:/,/^[A-Z]/ s/^  Renderer: .*/  Renderer: OpenGL/' -e '/^Audio:/,/^[A-Z]/ s/^  Renderer: .*/  Renderer: "Null"/' \
  -e 's/^  Show trophy popups: .*/  Show trophy popups: false/' -e 's/^(  Show [^:]*hints?): true/\1: false/' "$C"
# The shader interpreter needs bindless textures, which llvmpipe lacks: compile each program, before the draw that needs it.
sed -i 's/^  Shader Mode: .*/  Shader Mode: "Legacy Recompiler (single-threaded)"/' "$C"
grep -E '^  Renderer|hint|trophy popups|Shader Mode' "$C"
# No welcome window over the game.
sed -i '/^infoBoxEnabledWelcome=/d; /^\[main_window\]/a infoBoxEnabledWelcome=false' "$R/home/.config/rpcs3/GuiConfigs/CurrentSettings.ini"
