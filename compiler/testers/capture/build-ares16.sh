#!/bin/sh
# Build against ares v148 and the objects built by compiler/testers/ares16/build.sh.
# Usage: build-ares16.sh ARES_SOURCE ARES16_OBJECT_DIR OUTPUT_FILE
set -eu
src=$1; obj=$2; out=$3
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/keel-ares16-XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
g++ -std=c++20 -O2 -w -fno-strict-aliasing -fwrapv -DPROFILE_PERFORMANCE -DCORE_MD -DCORE_SFC -DSLJIT_HAVE_CONFIG_PRE=1 -DSLJIT_HAVE_CONFIG_POST=1 -D_GNU_SOURCE -I"$obj" -I"$src" -I"$src/ares" -I"$src/nall" -I"$src/thirdparty" -I"$src/libco" -I"$src/thirdparty/ymfm/src" -I"$src/thirdparty/qon" -pthread -c "$here/ares16_capture.cpp" -o "$work/capture.o"
set --
for file in "$obj"/*.o; do case "$file" in */ares16_tester.o) ;; *) set -- "$@" "$file" ;; esac; done
g++ "$work/capture.o" "$@" -o "$out" -pthread -ldl -lrt
