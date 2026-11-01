#!/bin/sh
# Builds mgba_tester on the PC, in WSL distro libdragon. Usage: build.sh MGBA_SOURCE
# mGBA 0.10.5 is the GitHub tag tarball, sha256 91d6fbd32abcbdf030d58d3f562de25ebbc9d56040d513ff8e5c19bee9dacf14, built
# with cmake as a static core: -DBUILD_QT=OFF -DBUILD_SDL=OFF -DUSE_DEBUGGERS=OFF -DBUILD_GL=OFF -DBUILD_GLES2=OFF -DBUILD_GLES3=OFF -DM_CORE_GB=OFF -DBUILD_STATIC=ON.
set -eu
src=$1
gcc -O2 -std=gnu11 -DM_CORE_GBA -DENABLE_VFS -DENABLE_DIRECTORIES -I"$src/include" -I"$src/build/include" "$(dirname "$0")/mgba_tester.c" "$src/build/libmgba.a" -lm -lpthread -o "$src/mgba_tester"
echo "$src/mgba_tester"
