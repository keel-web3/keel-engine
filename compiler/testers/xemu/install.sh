#!/bin/bash
# xemu on the PC, in WSL distro libdragon, under a folder that belongs to this tester alone. Run it there once. It's pinned.
# It fetches no firmware. The owner's MCPX ROM, BIOS and disk image go in files/ here as mcpx.bin, flash.bin and hdd.qcow2,
# and must not leave this folder.
set -eu
mkdir -p /root/work/tools/xbox-tester-only/xemu /root/work/tools/xbox-tester-only/files
chmod 700 /root/work/tools/xbox-tester-only
cd /root/work/tools/xbox-tester-only/xemu
curl -fsSL -o xemu.AppImage https://github.com/xemu-project/xemu/releases/download/v0.8.139/xemu-0.8.139-x86_64.AppImage
echo '220282aacf09b30b35c55ba900a774fb6940c70deca1408bc70a4c9cc67c322f  xemu.AppImage' | sha256sum -c -
chmod +x xemu.AppImage
./xemu.AppImage --appimage-extract > /dev/null
