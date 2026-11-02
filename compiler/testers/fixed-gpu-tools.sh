#!/bin/bash
# What the fixed GPU class needs on the PC, in WSL distro libdragon, all under /root/work/tools/fg. Run it there once.
# Everything is pinned. No BIOS or firmware is fetched. The PS2 and Xbox testers have their own installs and need the owner's files.
set -eu
F=/root/work/tools/fg; mkdir -p "$F/dl" "$F/run"; cd "$F"
export DEBIAN_FRONTEND=noninteractive
apt-get install -y -qq clang lld llvm libsdl2-dev libgl-dev libegl-dev libcurl4-openssl-dev libpulse-dev libasound2-dev libudev-dev libxi-dev libxrandr-dev libevdev-dev libbluetooth-dev libusb-1.0-0-dev libpng-dev libzip-dev liblua5.3-dev libisofs-dev libssl-dev nasm texinfo bison flex libgmp-dev libmpfr-dev libmpc-dev libelf-dev gawk imagemagick meson xvfb qt6-base-dev qt6-base-private-dev qt6-multimedia-dev qt6-tools-dev libqt6opengl6-dev
curl -sSL -o dl/pspdev.tgz https://github.com/pspdev/pspdev/releases/download/v20261101/pspdev-ubuntu-latest-x86_64.tar.gz
curl -sSL -o dl/ps2dev.tgz https://github.com/ps2dev/ps2dev/releases/download/v2.0.0/ps2dev-ubuntu-latest.tar.gz
mkdir -p pspdev ps2dev; tar -xzf dl/pspdev.tgz -C pspdev --strip-components=1; tar -xzf dl/ps2dev.tgz -C ps2dev --strip-components=1
# devkitPPC comes from Docker Hub image devkitpro/devkitppc, unpacked to fg/dkppc. devkitARM is the 16-bit class's, in t16/dkarm.
git clone --depth 1 --branch v1.20.4 --recurse-submodules --shallow-submodules https://github.com/hrydgard/ppsspp ppsspp
(cd ppsspp && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DHEADLESS=ON -DUSING_QT_UI=OFF -DUSE_DISCORD=OFF -DUSE_WAYLAND_WSI=OFF -DUSING_EGL=OFF && ninja -C build PPSSPPHeadless)
git clone --depth 1 --branch v2.7 --recurse-submodules --shallow-submodules https://github.com/flyinghead/flycast flycast
(cd flycast && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_LUA=ON -DUSE_VULKAN=OFF -DUSE_DX9=OFF -DENABLE_GDB_SERVER=OFF && ninja -C build)
git clone --depth 1 --branch 2609 https://github.com/dolphin-emu/dolphin dolphin
(cd dolphin && git submodule update --init --depth 1 --recursive) # Then testers/dolphin/build.sh, in that folder.
curl -sSL -o dl/azahar.tar.xz https://github.com/azahar-emu/azahar/releases/download/2126.2/azahar-unified-source-2126.2.tar.xz
mkdir -p azahar; tar -xJf dl/azahar.tar.xz -C azahar --strip-components=1
(cd azahar && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=ON -DENABLE_QT_TRANSLATION=OFF -DENABLE_TESTS=OFF -DENABLE_ROOM=OFF -DENABLE_WEB_SERVICE=OFF -DCITRA_USE_PRECOMPILED_HEADERS=OFF -DENABLE_CUBEB=OFF -DENABLE_OPENAL=OFF -DCITRA_WARNINGS_AS_ERRORS=OFF -DENABLE_LIBUSB=OFF -DENABLE_LTO=OFF && ninja -C build citra_meta)
git clone --branch v2.2.2 --depth 1 https://github.com/KallistiOS/KallistiOS kos
(cd kos/utils/dc-chain && cp config.mk.testing.sample config.mk 2>/dev/null; make build-sh4)
(cd kos && cp doc/environ.sh.sample environ.sh && sed -i 's|^export KOS_BASE=.*|export KOS_BASE="/root/work/tools/fg/kos"|' environ.sh && . ./environ.sh && make)
git clone --depth 1 https://gitlab.com/simulant/mkdcdisc mkdcdisc
(cd mkdcdisc && meson setup build && ninja -C build) # Makes a 700 MB disc from game.elf: mkdcdisc -e game.elf -o game.cdi.
git clone --recurse-submodules https://github.com/XboxDev/nxdk nxdk
(cd nxdk && git checkout --recurse-submodules f8c52e4be65bab7d6e10455db8d86d69d232bbe3)
