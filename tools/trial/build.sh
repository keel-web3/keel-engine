#!/bin/sh
# Both builds of every part: tools/trial/build.sh [jobs]. -Oz for size, -O3 for speed, and the vector runner under the -O3 flags.
set -e
jobs="${1:-6}"
emcmake cmake -S native -B native/build/parts-oz -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= -DCMAKE_C_FLAGS_RELEASE= -DKEEL_WASM_PARTS=ON -DKEEL_PARTS_OPT=-Oz -DKEEL_BUILD_TESTS=OFF >/dev/null
emcmake cmake -S native -B native/build/parts-o3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= -DCMAKE_C_FLAGS_RELEASE= -DKEEL_WASM_PARTS=ON -DKEEL_PARTS_OPT=-O3 -DKEEL_BUILD_TESTS=ON >/dev/null
for tree in parts-oz parts-o3; do
  targets=$(ninja -C "native/build/$tree" -t targets all | grep -o '^keel_part_[a-z-]*:' | tr -d ':' | sort -u)
  cmake --build "native/build/$tree" --target $targets -- -j "$jobs" | tail -1
done
cmake --build native/build/parts-o3 --target keel_vectors -- -j "$jobs" | tail -1
