#!/bin/sh
# Build and measure one module's part in your own tree: tools/trial/try.sh <tree-name> <module> [jobs]. Prints the speed line and the contract line.
set -e
tree="native/build/$1"; m="$2"; jobs="${3:-4}"
if [ ! -f "$tree/build.ninja" ] || [ "native/parts/src/$m.cpp" -nt "$tree/build.ninja" ]; then
  emcmake cmake -S native -B "$tree" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= -DCMAKE_C_FLAGS_RELEASE= -DKEEL_WASM_PARTS=ON -DKEEL_PARTS_OPT=-O3 -DKEEL_BUILD_TESTS=OFF >/dev/null
fi
cmake --build "$tree" --target "keel_part_$m" -- -j "$jobs" | tail -1
ls -l "$tree/parts/keel_part_$m.wasm"
node tools/trial/run.mjs "$m" "$tree/parts/keel_part_$m.wasm" "$PWD/native/parts/glue/$m.mjs"
[ ! -f "packages/$m/test/vectors.mjs" ] || node tools/trial/contract.mjs "packages/$m" "$tree/parts/keel_part_$m.wasm" "$PWD/native/parts/glue/$m.mjs"
