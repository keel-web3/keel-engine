#!/bin/sh
# Build the opt-in host against the already-built melonDS 1.1 software core.
set -eu
src=$1; out=$2
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
g++ -std=c++20 -O2 -w -DGDBSTUB_ENABLED -DARCHITECTURE_x86_64=1 -I"$src/src" -I"$src/build/src" -I"$src/src/teakra/include" "$here/melonds_capture.cpp" "$src/build/src/libcore.a" "$src/build/src/teakra/src/libteakra.a" -o "$out" -pthread -ldl -lz
