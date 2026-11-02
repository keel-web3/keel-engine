#!/bin/sh
# Builds melonds_tester on melonDS 1.1's core library. Usage: build.sh MELONDS_SOURCE
# First: cmake -S . -B build -G Ninja -DBUILD_QT_SDL=OFF -DENABLE_JIT=OFF -DENABLE_OGLRENDERER=OFF -DCMAKE_BUILD_TYPE=Release
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
g++ -std=c++20 -O2 -w -DGDBSTUB_ENABLED -DARCHITECTURE_x86_64=1 -I"$src/src" -I"$src/build/src" -I"$src/src/teakra/include" "$here/melonds_tester.cpp" "$src/build/src/libcore.a" "$src/build/src/teakra/src/libteakra.a" -o "$src/melonds_tester" -pthread -ldl -lz
echo "$src/melonds_tester"
