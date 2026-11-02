#!/bin/bash
# What the early shaders class needs on the PC, in WSL distro libdragon, all under /root/work/tools/es. Run it there once.
# Everything is pinned. No BIOS, firmware or keys are fetched. devkitPPC and wut come from the fixed GPU class's
# /root/work/tools/fg/dkppc (wut 1.9.1, devkitPPC r51). The Cemu tester has its own install: testers/cemu/install.sh.
# The RPCS3 tester has its own too, testers/rpcs3/install.sh, which needs the owner's PS3UPDAT.PUP put in its folder first.
set -eu
E=/root/work/tools/es; mkdir -p "$E/dl" "$E/run"; cd "$E"
export DEBIAN_FRONTEND=noninteractive
apt-get install -y -qq autoconf automake bison flex texinfo libncurses-dev patch python3 wget zlib1g-dev libtool bzip2 pkg-config libgmp-dev libmpfr-dev libmpc-dev libelf-dev libssl-dev git subversion libc-ares-dev libuv1-dev libcurl4-openssl-dev libsdl2-dev ninja-build cmake xvfb imagemagick
# NVIDIA's Cg 3.1, which PSL1GHT's cgcomp loads to compile the shader set for the RSX.
apt-get install -y -qq nvidia-cg-toolkit
# PS3: ps3toolchain, whose own archive list pins binutils, gcc 13.2.0 and newlib by SHA-256. PSL1GHT comes from its master
# tarball, which was ps3dev-PSL1GHT-7e1bd96 on 2026-11-02; check that name in archives/psl1ght.tar.gz.
git clone https://github.com/ps3dev/ps3toolchain ps3toolchain && git -C ps3toolchain checkout de85d7d5d11dc0a99d823ece3d440eea46c34d0f
(export PS3DEV=$E/ps3dev PSL1GHT=$E/ps3dev MAKEFLAGS=-j12; export PATH=$PS3DEV/bin:$PS3DEV/ppu/bin:$PS3DEV/spu/bin:$PATH; cd ps3toolchain && ./toolchain.sh 001 002 004 005 006 008)
tar -tzf ps3toolchain/archives/psl1ght.tar.gz | head -1 | grep -q '^ps3dev-PSL1GHT-7e1bd96/' || echo 'PSL1GHT is not 7e1bd96: note the new commit'
# Xbox 360: libxenon's own toolchain script, gcc 16.2.0, then libxenon. Its bin2s isn't installed by these two steps.
git clone https://github.com/Free60Project/libxenon libxenon && git -C libxenon checkout 1334a0ff48c467974b84cdf5927352196cc33eab
(export PREFIX=$E/xenon PARALLEL=-j12; cd libxenon/toolchain && ./build-xenon-toolchain toolchain && ./build-xenon-toolchain libxenon)
# Its shader set needs no tool: Molten assembles it. testers/xenos/check.sh fetches and builds Mesa's a2xx disassembler,
# at a pinned commit, the first time it runs, and builds libxenon's cube example from the tree above as its control.
# Wii U: decaf-emu's latte-assembler, for the shader set in Latte assembly. Newer gcc needs <cstdint> put in.
git clone https://github.com/decaf-emu/decaf-emu decaf && git -C decaf checkout e6c528a20a41c34e0f9eb91dd3da40f119db2dee
(cd decaf && for m in pugixml libbinrec spdlog cereal ovsocket gsl-lite addrlib excmd imgui cnl catch cpp-peglib fmt glslang tomlplusplus; do git submodule update --init --depth 1 libraries/$m; done)
(cd decaf && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDECAF_FFMPEG=OFF -DDECAF_VULKAN=OFF -DDECAF_QT=OFF -DDECAF_BUILD_TOOLS=ON -DDECAF_GIT_VERSION=OFF -DDECAF_PCH=OFF -DCMAKE_CXX_FLAGS='-include cstdint' && ninja -C build latte-assembler)
# Node, for the gate scripts when they run on the PC.
curl -fsSL -o dl/node.tar.xz https://nodejs.org/dist/v24.22.2/node-v24.22.2-linux-x64.tar.xz
curl -fsSL https://nodejs.org/dist/v24.22.2/SHASUMS256.txt | grep 'node-v24.22.2-linux-x64.tar.xz' | sed 's|node-.*|dl/node.tar.xz|' | sha256sum -c -
mkdir -p node && tar -xJf dl/node.tar.xz -C node --strip-components=1
