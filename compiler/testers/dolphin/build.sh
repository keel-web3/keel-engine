#!/bin/sh
# Builds the tester's Dolphin. Run in the checkout of tag 2609 (f84df02055) on the PC, with submodules.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
patch -p1 < "$here/molten-report.patch"
sed -i '0,/#include <algorithm>/s//#include <algorithm>\n#include <cstdio>\n#include <cstdlib>\n#include <unistd.h>/' Source/Core/Core/Core.cpp
sed -i '0,/#include "Core\/Core.h"/s//#include "Core\/Core.h"\n#include "Core\/HW\/Memmap.h"/' Source/Core/Core/Core.cpp
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_NOGUI=ON -DENABLE_TESTS=OFF -DUSE_DISCORD_PRESENCE=OFF -DENABLE_ANALYTICS=OFF -DUSE_RETRO_ACHIEVEMENTS=OFF -DENABLE_AUTOUPDATE=OFF -DUSE_UPNP=OFF -DENABLE_VULKAN=OFF
ninja -C build dolphin-nogui
