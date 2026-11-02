#!/bin/sh
# Builds ares_n64_tester from ares v148's own N64 core and paraLLEl-RDP, on Linux with g++. Objects stay apart from
# testers/ares's. Needs libvulkan and mesa-vulkan-drivers for lavapipe. Usage: build.sh ARES_SOURCE
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$1" && pwd)
obj=$src/.tester-n64
mkdir -p "$obj/ares/resource"
rdp=$src/ares/n64/vulkan/parallel-rdp
inc="-I$obj -I$src -I$src/ares -I$src/nall -I$src/thirdparty -I$src/libco -I$rdp -I$rdp/parallel-rdp -I$rdp/vulkan -I$rdp/vulkan-headers/include -I$rdp/volk -I$rdp/util"
flags="-std=c++20 -O2 -w -fno-strict-aliasing -fwrapv -DPROFILE_PERFORMANCE -D_GNU_SOURCE -DVULKAN -DGRANITE_VULKAN_MT $inc -pthread"
if [ ! -x "$obj/sourcery" ]; then
  g++ -std=c++20 -O1 -w -I"$src/nall" -I"$src" "$src/tools/sourcery/sourcery.cpp" "$src/nall/nall/nall.cpp" "$src/nall/nall/main.cpp" -o "$obj/sourcery" -pthread -ldl -lrt
fi
(cd "$src/ares/ares/resource" && "$obj/sourcery" resource.bml "$obj/ares/resource/resource.cpp" "$obj/ares/resource/resource.hpp")
sed -e 's/@ARES_NAME@/ares/; s/@ARES_VERSION@/148/; s/@ARES_LEGAL_COPYRIGHT_SHORT@//; s/@ARES_WEBSITE@/ares-emu.net/g' "$src/ares/ares/ares.cpp.in" > "$obj/ares_main.cpp"
units="$obj/ares_main.cpp $src/ares/ares/memory/fixed-allocator.cpp $src/nall/nall/nall.cpp"
for f in n64.cpp memory/memory.cpp system/system.cpp cartridge/cartridge.cpp cic/cic.cpp controller/controller.cpp dd/dd.cpp mi/mi.cpp vi/vi.cpp ai/ai.cpp pi/pi.cpp pif/pif.cpp ri/ri.cpp si/si.cpp rdram/rdram.cpp cpu/cpu.cpp rsp/rsp.cpp rdp/rdp.cpp aleck64/aleck64.cpp vulkan/vulkan.cpp; do units="$units $src/ares/n64/$f"; done
for f in $(grep -oE 'vulkan/parallel-rdp/[A-Za-z0-9_/.-]+\.cpp' "$src/ares/n64/CMakeLists.txt"); do units="$units $src/ares/n64/$f"; done
printf '%s\n' $units | xargs -P "$(nproc)" -I{} sh -c 'o='"$obj"'/$(echo {} | tr / _).o; [ "$o" -nt {} ] || g++ '"$flags"' -c {} -o "$o"'
gcc -O2 -w -I"$rdp/volk" -I"$rdp/vulkan-headers/include" -c "$rdp/volk/volk.c" -o "$obj/volk.o"
gcc -O2 -w -I"$src/libco" -c "$src/libco/libco.c" -o "$obj/libco.o"
gcc -O2 -w -DSLJIT_CONFIG_AUTO=1 -I"$src/thirdparty/sljit/sljit_src" -c "$src/thirdparty/sljit/sljit_src/sljitLir.c" -o "$obj/sljit.o"
g++ $flags -c "$here/ares_n64_tester.cpp" -o "$obj/ares_n64_tester.o"
g++ "$obj"/*.o -o "$src/ares_n64_tester" -Wl,--allow-multiple-definition -pthread -ldl -lrt
echo "$src/ares_n64_tester"
