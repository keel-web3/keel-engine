#!/bin/bash
# PCSX2 on the PC, in WSL distro libdragon, under a folder that belongs to this tester alone. Run it there once. It's pinned.
# It fetches no BIOS. The owner puts theirs at bios/ps2-bios.bin here, and it must not leave this folder.
set -eu
mkdir -p /root/work/tools/ps2-tester-only/pcsx2 /root/work/tools/ps2-tester-only/bios
chmod 700 /root/work/tools/ps2-tester-only
cd /root/work/tools/ps2-tester-only/pcsx2
curl -fsSL -o pcsx2.AppImage https://github.com/PCSX2/pcsx2/releases/download/v2.8.2/pcsx2-v2.8.2-linux-appimage-x64-Qt.AppImage
echo '0c46bb6a88aa2782b10853a7b07cf3387ba99cbef2b966372cd2315b8571abea  pcsx2.AppImage' | sha256sum -c -
chmod +x pcsx2.AppImage
./pcsx2.AppImage --appimage-extract > /dev/null
