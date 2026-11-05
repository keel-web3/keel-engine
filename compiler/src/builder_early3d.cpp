// The early 3D builders. All four toolchains live on the PC, in WSL distro libdragon, so a build is the same three steps:
// send the folder, run the console's own make, and bring the image back.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

#include "early3d.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kWsl = "ssh -n -o ConnectTimeout=8 windows wsl -d libdragon -u root -- ";

std::string plat_of(const TargetProfile& t) { return t.machine.count("plat") != 0 ? t.machine.at("plat") : t.id; }

bool pc_ready(const TargetProfile& t, const Pack*, std::string& why) {
  int status = 0;
  run_shell(std::string(kWsl) + "test -e " + shell_quote(t.toolchain.probe) + " 2>/dev/null", status);
  if (status == 0) return true;
  why = t.toolchain.name + " isn't at " + t.toolchain.probe + " on the PC";
  return false;
}

// What each console's make is, and what it leaves.
// Ubuntu's mipsel linker adds a stack header at address 0, which sends the SDK's elf2x to 2 GB. This writes the same
// PS-X EXE from the one loaded segment.
const char* const kMakeExe = R"PY(import struct, sys
elf = open(sys.argv[1], 'rb').read()
entry, phoff = struct.unpack_from('<II', elf, 24)
size, count = struct.unpack_from('<HH', elf, 42)
for i in range(count):
    kind, off, vaddr, _, filesz = struct.unpack_from('<IIIII', elf, phoff + i * size)
    if kind == 1:
        body = elf[off:off + filesz]
        body += bytes(-len(body) % 2048)
        head = bytearray(2048)
        head[0:8] = b'PS-X EXE'
        struct.pack_into('<IIII', head, 16, entry, 0, vaddr, len(body))
        struct.pack_into('<II', head, 48, 0x801FFFF0, 0)
        open(sys.argv[2], 'wb').write(bytes(head) + body)
        break
)PY";

Recipe recipe_of(const std::string& plat) {
  if (plat == "n64") {
    return {"Makefile", R"MK(BUILD_DIR=build
T3D_INST=/root/tiny3d
include $(N64_INST)/include/n64.mk
include $(T3D_INST)/t3d.mk
N64_CFLAGS += -std=gnu2x -Os -Wno-error -Wno-unused-function -Wno-unused-variable
src = game.c rt.c plat.c sheets.c
all: game.z64
$(BUILD_DIR)/game.elf: $(src:%.c=$(BUILD_DIR)/%.o)
game.z64: N64_ROM_TITLE="Molten"
-include $(wildcard $(BUILD_DIR)/*.d)
)MK", "export N64_INST=/opt/libdragon\nmake -j8 2>&1 | tail -40\n", "game.z64", "build/game.elf", "/opt/libdragon/bin/mips64-elf-size"};
  }
  if (plat == "ps1") {
    return {"CMakeLists.txt", R"MK(cmake_minimum_required(VERSION 3.21)
set(CMAKE_TOOLCHAIN_FILE /opt/psn00bsdk/lib/libpsn00b/cmake/sdk.cmake)
set(PSN00BSDK_TC /usr)
set(PSN00BSDK_TARGET mipsel-linux-gnu)
project(game LANGUAGES C CXX ASM)
add_executable(game game.c rt.c plat.c sheets.c)
set_target_properties(game PROPERTIES PSN00BSDK_TARGET_TYPE EXECUTABLE_GPREL)
target_link_libraries(game PRIVATE ${PSN00BSDK_EXECUTABLE_LINK_LIBRARIES})
target_link_options(game PRIVATE -T${PSN00BSDK_LDSCRIPTS}/exe.ld)
target_compile_options(game PRIVATE -Os -w)
)MK", "cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release 2>&1 | tail -20\ncmake --build build 2>&1 | tail -30\npython3 mkexe.py build/game.elf build/game.exe\n", "build/game.exe", "build/game.elf", "/usr/bin/mipsel-linux-gnu-size"};
  }
  if (plat == "ds") {
    return {"build.mk", "", R"SH(export WONDERFUL_TOOLCHAIN=/opt/wonderful BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core
mkdir -p source include
mv game.c rt.c plat.c sheets.c source/
cp rt.h sheets.h replay.h source/
sed -e 's/^NAME.*/NAME := game/' -e 's/^GAME_TITLE.*/GAME_TITLE := Molten/' $BLOCKSDS/sys/default_makefiles/rom_arm9/Makefile > Makefile
make -j8 2>&1 | grep -E 'error|Error|warning: impl|undefined' | head -30
)SH", "game.nds", "build/game.elf", "/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-size"};
  }
  if (plat == "saturn") {
    return {"Makefile", R"MK(include $(YAUL_INSTALL_ROOT)/share/build.pre.mk
SH_PROGRAM := game
SH_SRCS := game.c rt.c plat.c sheets.c
SH_LIBRARIES :=
SH_CFLAGS += -Os -w -I.
IP_VERSION := V1.000
IP_RELEASE_DATE := 20261101
IP_AREAS := JTUBKAEL
IP_PERIPHERALS := JAMKST
IP_TITLE := Molten
IP_MASTER_STACK_ADDR := 0x06100000
IP_SLAVE_STACK_ADDR := 0x06001E00
IP_1ST_READ_ADDR := 0x06004000
IP_1ST_READ_SIZE := 0
include $(YAUL_INSTALL_ROOT)/share/build.post.iso-cue.mk
)MK", R"SH(export YAUL_INSTALL_ROOT=/opt/yaul-tool-chain/sh2eb-elf YAUL_ARCH_SH_PREFIX=sh2eb-elf YAUL_ARCH_M68K_PREFIX=m68keb-elf YAUL_PROG_SH_PREFIX= YAUL_BUILD_ROOT=/root/work/tools/libyaul-b YAUL_BUILD=build YAUL_CDB=0 YAUL_OPTION_DEV_CARTRIDGE=0 YAUL_OPTION_BUILD_GDB=0 YAUL_OPTION_BUILD_ASSERT=1 YAUL_OPTION_MALLOC_IMPL=tlsf SILENT=1 MAKE_ISO_XORRISOFS=/usr/bin/xorrisofs
mkdir -p cd
make -j8 2>&1 | tail -30
)SH", "game.iso", "build/game.elf", "/opt/yaul-tool-chain/sh2eb-elf/bin/sh2eb-elf-size", "game.cue"};
  }
  return fixed_recipe(plat);
}

long long field_of(const std::string& line, int at) {
  char* cursor = const_cast<char*>(line.c_str());
  long long v = 0;
  for (int i = 0; i <= at; i += 1) v = std::strtoll(cursor, &cursor, 10);
  return v;
}

int pc_compile(const std::string& out, const std::string& entry, const TargetProfile& t, const Pack*, Compiled& c, const Args& a) {
  fs::path dir = out;
  const std::string plat = plat_of(t);
  Recipe r = recipe_of(plat);
  std::string remote = "/tmp/molten-" + plat + "-" + std::to_string(::getpid());
  std::ofstream recipe(dir / r.file, std::ios::binary);
  recipe << r.text;
  // Capture tapes bind exact ROM bytes, so do not embed the per-process build path in DWARF.
  if (plat == "dreamcast" && a.opt("capture-debug-prefix-map") == "1")
    recipe << "\nKOS_CFLAGS += -fdebug-prefix-map=" << remote << "=.\n";
  recipe.close();
  if (plat == "ps1") std::ofstream(dir / "mkexe.py", std::ios::binary) << kMakeExe;
  for (const auto& [name, text] : fixed_files(plat)) std::ofstream(dir / name, std::ios::binary) << text;
  std::string script = std::string("#!/bin/bash\ncd ") + remote + "\n" + r.steps + "test -f " + r.artifact + " || exit 1\ntest $(stat -c %s " + r.artifact + ") -lt 67108864 || { echo the image is far too big; exit 1; }\n" + r.size + " " + r.elf + " | tail -1 > size.txt\n";
  std::ofstream(dir / "build.sh", std::ios::binary) << script;
  std::string w = kWsl;
  int status = 0;
  run_shell(w + "mkdir -p " + remote, status);
  std::string receive = w.substr(0, 4) + w.substr(7);  // This one reads its standard input, so no -n.
  std::string send = "tar --no-mac-metadata --no-xattrs -C " + shell_quote(dir.string()) + " -cf - --exclude=build --exclude=game.z64 . | " + receive + "tar -xf - -C " + remote + " 2>&1";
  std::string output = run_shell("COPYFILE_DISABLE=1 " + send, status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "couldn't send this to the PC: " + output.substr(0, 400), a.json);
  output = run_shell(w + "bash " + remote + "/build.sh 2>&1", status);
  if (status != 0) {
    int ignored = 0;
    run_shell(w + "rm -rf " + remote, ignored);
    return tool_error(Code::MOL0601, entry, t.toolchain.name + " couldn't build this: " + output.substr(output.size() > 1800 ? output.size() - 1800 : 0), a.json);
  }
  run_shell(w + "tar -cf - -C " + remote + " " + r.artifact + " " + r.also + " size.txt | tar -xf - -C " + shell_quote(dir.string()), status);
  (void)status;
  int ignored = 0;
  run_shell(w + "rm -rf " + remote, ignored);
  if (status != 0) return tool_error(Code::MOL0601, entry, "couldn't bring the image back", a.json);
  c.artifact = (dir / r.artifact).string();
  std::string size = read_file((dir / "size.txt").string());
  c.rom = (long long)fs::file_size(c.artifact);
  c.ram = field_of(size, 1) + field_of(size, 2);
  return -1;
}

}  // namespace

const Builder* early_builder(const TargetProfile& t) {
  static const Builder libdragon{"libdragon and Tiny3D", pc_ready, pc_compile};
  static const Builder psn00b{"PSn00bSDK", pc_ready, pc_compile};
  static const Builder blocks{"BlocksDS", pc_ready, pc_compile};
  static const Builder yaul{"Yaul", pc_ready, pc_compile};
  if (t.builder == "libdragon") return &libdragon;
  if (t.builder == "psn00bsdk") return &psn00b;
  if (t.builder == "blocksds") return &blocks;
  if (t.builder == "yaul") return &yaul;
  if (fixed_builder_name(t.builder) != nullptr) {
    static std::map<std::string, Builder> made;
    auto at = made.find(t.builder);
    if (at == made.end()) at = made.emplace(t.builder, Builder{fixed_builder_name(t.builder), pc_ready, pc_compile}).first;
    return &at->second;
  }
  return nullptr;
}

std::string early_plat_source(const std::string& plat) {
  if (plat == "n64") return kPlatN64;
  if (plat == "ps1") return kPlatPs1;
  if (plat == "ds") return kPlatDs;
  if (plat == "saturn") return kPlatSaturn;
  return fixed_plat_source(plat);
}

std::string early_defines(const std::string& plat) {
  if (plat == "n64") return "#define PLAT_W 320\n#define PLAT_H 240\n#define PLAT_FOCAL 171\n#define PLAT_LINES 262\n";
  if (plat == "ps1") return "#define PLAT_W 320\n#define PLAT_H 240\n#define PLAT_FOCAL 171\n#define PLAT_LINES 263\n#define PLAT_FRONT >\n";
  if (plat == "saturn") return "#define PLAT_W 320\n#define PLAT_H 224\n#define PLAT_FOCAL 160\n#define PLAT_LINES 263\n";
  if (plat == "ds") return "#define PLAT_W 256\n#define PLAT_H 192\n#define PLAT_FOCAL 137\n#define PLAT_LINES 263\n";
  return fixed_defines(plat);
}

}  // namespace molten
