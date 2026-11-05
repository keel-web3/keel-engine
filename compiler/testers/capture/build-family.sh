#!/bin/sh
# Build one adapter from its installed, pinned emulator core; never modify the core or existing testers.
set -eu
family=$1; src=$2; out=$3
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
case "$family" in
  sameboy)
    test -f "$src/version.mk" && grep -Eq '^VERSION[[:space:]]*:=[[:space:]]*1\.0\.4' "$src/version.mk" || { echo 'SameBoy 1.0.4 source required' >&2; exit 1; }
    clang -std=gnu11 -O2 -flto -D_GNU_SOURCE -I"$src" "$here/sameboy_capture.c" "$src"/build/obj/Core/*.o -lm -lpthread -o "$out" ;;
  mgba)
    test -f "$src/version.cmake" && grep -q 'set(LIB_VERSION_MAJOR 0)' "$src/version.cmake" && grep -q 'set(LIB_VERSION_MINOR 10)' "$src/version.cmake" && grep -q 'set(LIB_VERSION_PATCH 5)' "$src/version.cmake" || { echo 'mGBA 0.10.5 source required' >&2; exit 1; }
    test -f "$src/build/libmgba.a" || { echo 'mGBA 0.10.5 static core required' >&2; exit 1; }
    gcc -O2 -std=gnu11 -DM_CORE_GBA -DENABLE_VFS -DENABLE_DIRECTORIES -I"$src/include" -I"$src/build/include" "$here/mgba_capture.c" "$src/build/libmgba.a" -lm -lpthread -o "$out" ;;
  *) echo 'unknown family' >&2; exit 2 ;;
esac
