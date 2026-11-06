#!/bin/sh
# Build opt-in adapters against already-built SameBoy 1.0.4 and mGBA 0.10.5 cores.
# Usage: build.sh SAMEBOY_SOURCE MGBA_SOURCE OUTPUT_DIR
set -eu
sameboy=$1; mgba=$2; out=$3
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
mkdir -p "$out"
clang -std=gnu11 -O2 -flto -D_GNU_SOURCE -I"$sameboy" "$here/sameboy_capture.c" "$sameboy"/build/obj/Core/*.o -lm -lpthread -o "$out/sameboy_capture"
gcc -O2 -std=gnu11 -DM_CORE_GBA -DENABLE_VFS -DENABLE_DIRECTORIES -I"$mgba/include" -I"$mgba/build/include" "$here/mgba_capture.c" "$mgba/build/libmgba.a" -lm -lpthread -o "$out/mgba_capture"
