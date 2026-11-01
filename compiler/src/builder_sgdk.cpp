// The SGDK builder, for the Mega Drive: libmd for boot and the VDP, gcc for m68k with no libc, and SGDK's own ROM head.
#include <filesystem>

#include "tiles16.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kProbe = "/root/work/tools/t16/sgdk/lib/libmd.a";

bool sgdk_ready(const TargetProfile&, const Pack*, std::string& why) { return pc_tool_ready("SGDK_HOME", kProbe, why); }

int sgdk_compile(const std::string& out, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  std::string script =
      "G=${SGDK_HOME:-/root/work/tools/t16/sgdk}\n"
      "T=${M68K_HOME:-/root/work/tools/t16/m68k-elf}/bin/m68k-elf\n"
      "F=\"-DSGDK_GCC -m68000 -O2 -fno-web -fno-gcse -fomit-frame-pointer -fno-builtin -ffreestanding -ffunction-sections -fdata-sections -w -I$G/inc -I$G/res -I.\"\n"
      "mkdir -p out\n"
      "sed -e 's/SAMPLE PROGRAM                                  /MOLTEN                                          /g' $G/src/boot/rom_head.c > out/rom_head.c\n"
      "$T-gcc $F -c out/rom_head.c -o out/rom_head.o\n"
      "$T-objcopy -O binary out/rom_head.o out/rom_head.bin\n"
      "$T-gcc -x assembler-with-cpp -Wa,--register-prefix-optional,--bitwise-or $F -c $G/src/boot/sega.s -o out/sega.o\n"
      "$T-gcc $F -c main.c -o main.o\n"
      "$T-gcc -m68000 -n -T $G/md.ld -nostdlib out/sega.o main.o $G/lib/libmd.a $($T-gcc -print-libgcc-file-name) -o game.elf -fno-lto -Wl,--gc-sections\n"
      "$T-objcopy -O binary game.elf game.md\n"
      "python3 -c \"import os; n=os.path.getsize('game.md'); open('game.md','ab').write(bytes(-n % 131072))\"\n"
      "$T-nm -S game.elf | grep -E ' [tTdDbBrR] ' > game.sym\n"
      "$T-size game.elf | tail -1 > game.size\n"
      "rm -rf out\n";
  std::string output;
  if (pc_tool_run("SGDK_HOME", out, script, output) != 0) return tool_error(Code::MOL0601, entry, "SGDK couldn't build this: " + output.substr(0, 1800), a.json);
  fs::path dir = out;
  c.artifact = (dir / "game.md").string();
  read_gnu_sizes(out, c);
  return -1;
}

}  // namespace

const Builder* sgdk_builder() {
  static const Builder sgdk{"SGDK", sgdk_ready, sgdk_compile};
  return &sgdk;
}

}  // namespace molten
