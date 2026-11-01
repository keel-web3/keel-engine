#!/bin/sh
# Builds ares_tester from ares v148's own cores, on Linux with g++, with no CMake and no GUI libraries.
# Usage: build.sh ARES_SOURCE
# ares v148 is the GitHub tag tarball, sha256 6d4370c39a2e43f20a934ea86b99aec3315170634f12240a1255c0ac61447d99.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
obj=$src/.tester
mkdir -p "$obj/ares/resource"
inc="-I$obj -I$src -I$src/ares -I$src/nall -I$src/thirdparty -I$src/libco -I$src/thirdparty/ymfm/src"
flags="-std=c++20 -O2 -w -fno-strict-aliasing -fwrapv -DPROFILE_PERFORMANCE -D_GNU_SOURCE $inc -pthread"
if [ ! -x "$obj/sourcery" ]; then
  g++ -std=c++20 -O1 -w -I"$src/nall" -I"$src" "$src/tools/sourcery/sourcery.cpp" "$src/nall/nall/nall.cpp" "$src/nall/nall/main.cpp" -o "$obj/sourcery" -pthread -ldl -lrt
fi
(cd "$src/ares/ares/resource" && "$obj/sourcery" resource.bml "$obj/ares/resource/resource.cpp" "$obj/ares/resource/resource.hpp")
sed -e 's/@ARES_NAME@/ares/; s/@ARES_VERSION@/148/; s/@ARES_LEGAL_COPYRIGHT_SHORT@//; s/@ARES_WEBSITE@/ares-emu.net/g' "$src/ares/ares/ares.cpp.in" > "$obj/ares_main.cpp"
units="$obj/ares_main.cpp $src/ares/ares/memory/fixed-allocator.cpp"
for f in system/system controller/controller expansion/expansion cartridge/cartridge cpu/cpu apu/apu ppu/ppu fds/fds; do units="$units $src/ares/fc/$f.cpp"; done
for f in cpu/cpu vdp/vdp psg/psg opll/opll system/system cartridge/cartridge controller/controller expansion/expansion; do units="$units $src/ares/ms/$f.cpp"; done
for f in processor/mos6502/mos6502 processor/z80/z80 audio/sn76489/sn76489 audio/ym2413/ym2413 audio/ym2149/ym2149 eeprom/m24c/m24c flash/sst39sf0x0/sst39sf0x0; do units="$units $src/ares/component/$f.cpp"; done
for f in $(ls "$src"/thirdparty/ymfm/src/ymfm_*.cpp 2>/dev/null); do units="$units $f"; done
units="$units $src/nall/nall/nall.cpp"
printf '%s\n' $units | xargs -P "$(nproc)" -I{} sh -c 'o='"$obj"'/$(echo {} | tr / _).o; [ "$o" -nt {} ] || g++ '"$flags"' -c {} -o "$o"'
gcc -O2 -w -I"$src/libco" -c "$src/libco/libco.c" -o "$obj/libco.o"
g++ $flags -c "$here/ares_tester.cpp" -o "$obj/ares_tester.o"
g++ "$obj"/*.o -o "$src/ares_tester" -pthread -ldl -lrt
echo "$src/ares_tester"
