#!/bin/sh
# Builds ares16_tester from ares v148's Mega Drive and Super Famicom cores, on Linux with g++, with no CMake and no GUI
# libraries, into its own folder so the 8-bit tester's stays as it is. Usage: build.sh ARES_SOURCE OUT_DIR
# ares v148 is the GitHub tag tarball, sha256 6d4370c39a2e43f20a934ea86b99aec3315170634f12240a1255c0ac61447d99.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
mkdir -p "$2"
obj=$(cd "$2" && pwd)
mkdir -p "$obj/ares/resource"
inc="-I$obj -I$src -I$src/ares -I$src/nall -I$src/thirdparty -I$src/libco -I$src/thirdparty/ymfm/src -I$src/thirdparty/qon"
flags="-std=c++20 -O2 -w -fno-strict-aliasing -fwrapv -DPROFILE_PERFORMANCE -DCORE_MD -DCORE_SFC -DSLJIT_HAVE_CONFIG_PRE=1 -DSLJIT_HAVE_CONFIG_POST=1 -D_GNU_SOURCE $inc -pthread"
if [ ! -x "$obj/sourcery" ]; then
  g++ -std=c++20 -O1 -w -I"$src/nall" -I"$src" "$src/tools/sourcery/sourcery.cpp" "$src/nall/nall/nall.cpp" "$src/nall/nall/main.cpp" -o "$obj/sourcery" -pthread -ldl -lrt
fi
(cd "$src/ares/ares/resource" && "$obj/sourcery" resource.bml "$obj/ares/resource/resource.cpp" "$obj/ares/resource/resource.hpp")
sed -e 's/@ARES_NAME@/ares/; s/@ARES_VERSION@/148/; s/@ARES_LEGAL_COPYRIGHT_SHORT@//; s/@ARES_WEBSITE@/ares-emu.net/g' "$src/ares/ares/ares.cpp.in" > "$obj/ares_main.cpp"
units="$obj/ares_main.cpp $src/ares/ares/memory/fixed-allocator.cpp"
for f in bus/bus cpu/cpu apu/apu vdp/vdp opn2/opn2 m32x/m32x mcd/mcd system/system cartridge/cartridge controller/controller; do units="$units $src/ares/md/$f.cpp"; done
for f in system/system controller/controller cartridge/cartridge memory/memory cpu/cpu smp/smp dsp/dsp ppu/ppu ppu-performance/ppu expansion/expansion coprocessor/coprocessor slot/slot; do units="$units $src/ares/sfc/$f.cpp"; done
for f in processor/m68000/m68000 processor/z80/z80 processor/sh2/sh2 processor/ssp1601/ssp1601 processor/wdc65816/wdc65816 processor/spc700/spc700 processor/arm7tdmi/arm7tdmi processor/hg51b/hg51b processor/upd96050/upd96050 processor/gsu/gsu processor/sm83/sm83 audio/sn76489/sn76489 audio/ym2612/ym2612 eeprom/m24c/m24c eeprom/m93lcx6/m93lcx6 rtc/ds1307/ds1307; do [ -f "$src/ares/component/$f.cpp" ] && units="$units $src/ares/component/$f.cpp"; done
for f in $(ls "$src"/thirdparty/qon/*.c* 2>/dev/null); do units="$units $f"; done
units="$units $src/nall/nall/nall.cpp $src/thirdparty/sljitAllocator.cpp"
printf '%s\n' $units | xargs -P "$(nproc)" -I{} sh -c 'o='"$obj"'/$(echo {} | tr / _).o; [ "$o" -nt {} ] || g++ '"$flags"' -c {} -o "$o"'
gcc -O2 -w -I"$src/libco" -c "$src/libco/libco.c" -o "$obj/libco.o"
gcc -O2 -w -I"$src/thirdparty" -DSLJIT_HAVE_CONFIG_PRE=1 -DSLJIT_HAVE_CONFIG_POST=1 -c "$src/thirdparty/sljit/sljit_src/sljitLir.c" -o "$obj/sljit.o"
g++ $flags -c "$here/ares16_tester.cpp" -o "$obj/ares16_tester.o"
g++ "$obj"/*.o -o "$obj/ares16_tester" -pthread -ldl -lrt
echo "$obj/ares16_tester"
