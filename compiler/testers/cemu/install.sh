#!/bin/bash
# Cemu on the PC, in WSL distro libdragon, under /root/work/tools/es/cemu. Run it there once. It's pinned.
# It fetches no firmware, keys or system files: a homebrew .rpx runs on Cemu's own system libraries.
set -eu
mkdir -p /root/work/tools/es/cemu
cd /root/work/tools/es/cemu
curl -fsSL -o Cemu.AppImage https://github.com/cemu-project/Cemu/releases/download/v2.6/Cemu-2.6-x86_64.AppImage
echo '0c20c4aeb800bb13d9bab9474ef45a6f8fcde6402cad9b32ac2a1bbd03186313  Cemu.AppImage' | sha256sum -c -
chmod +x Cemu.AppImage
./Cemu.AppImage --appimage-extract > /dev/null
