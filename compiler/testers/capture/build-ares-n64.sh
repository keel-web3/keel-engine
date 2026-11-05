#!/bin/sh
# Build the opt-in N64 host from ares v148 and its existing .tester-n64 objects.
# Usage: build-ares-n64.sh ARES_SOURCE OUTPUT_FILE
set -eu
src=$1; out=$2; obj=$src/.tester-n64
rdp=$src/ares/n64/vulkan/parallel-rdp
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/keel-n64-XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
g++ -std=c++20 -O2 -w -fno-strict-aliasing -fwrapv -DPROFILE_PERFORMANCE -D_GNU_SOURCE -DVULKAN -DGRANITE_VULKAN_MT -I"$obj" -I"$src" -I"$src/ares" -I"$src/nall" -I"$src/thirdparty" -I"$src/libco" -I"$rdp" -I"$rdp/parallel-rdp" -I"$rdp/vulkan" -I"$rdp/vulkan-headers/include" -I"$rdp/volk" -I"$rdp/util" -pthread -c "$here/ares_n64_capture.cpp" -o "$work/capture.o"
set --
for file in "$obj"/*.o; do case "$file" in */ares_n64_tester.o) ;; *) set -- "$@" "$file" ;; esac; done
g++ "$work/capture.o" "$@" -o "$out" -Wl,--allow-multiple-definition -pthread -ldl -lrt
