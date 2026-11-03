#!/bin/sh
# Builds sameboy_live, the tester's live mode, on the core `make build/bin/tester/sameboy_tester` just built in SAMEBOY_SOURCE,
# so Play and the replay gate run the same SameBoy. Usage: build_live.sh SAMEBOY_SOURCE
# Sound is SDL3's, found by pkg-config or in Homebrew. With no SDL3 it builds silent, and says so when it starts.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
sdl=
if pkg-config --exists sdl3 2>/dev/null; then
  sdl="-DKEEL_LIVE_SDL $(pkg-config --cflags --libs sdl3)"
else
  for p in /opt/homebrew /usr/local /usr; do
    if [ -f "$p/include/SDL3/SDL.h" ]; then sdl="-DKEEL_LIVE_SDL -I$p/include -L$p/lib -Wl,-rpath,$p/lib -lSDL3"; break; fi
  done
fi
[ -n "$sdl" ] || echo "sameboy_live: no SDL3 here, so it builds with no sound" >&2
# The core's objects are -flto, as SameBoy's release build makes them, so this links with LTO too.
clang -std=gnu11 -O2 -flto -D_GNU_SOURCE -I"$src" "$here/sameboy_live.c" "$src"/build/obj/Core/*.o $sdl -lm -lpthread -o "$src/sameboy_live"
echo "$src/sameboy_live"
