// The early 3D builders. All four toolchains live on the PC, in WSL distro libdragon, so a build is the same three steps:
// send the folder, run the console's own make, and bring the image back.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "early3d.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kWsl = "ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- ";

std::string plat_of(const TargetProfile& t) { return t.machine.count("plat") != 0 ? t.machine.at("plat") : t.id; }

bool pc_ready(const TargetProfile& t, const Pack*, std::string& why) {
  int status = 0;
  run_shell(std::string(kWsl) + "test -e " + shell_quote(t.toolchain.probe) + " 2>/dev/null", status);
  if (status == 0) return true;
  why = t.toolchain.name + " isn't at " + t.toolchain.probe + " on the PC";
  return false;
}

// What each console's make is, and what it leaves.
struct Recipe {
  const char* makefile;
  const char* artifact;
  const char* elf;
  const char* size;  // The binutils `size` for it.
};

Recipe recipe_of(const std::string& plat) {
  if (plat == "n64") {
    return {R"MK(BUILD_DIR=build
T3D_INST=/root/tiny3d
include $(N64_INST)/include/n64.mk
include $(T3D_INST)/t3d.mk
N64_CFLAGS += -std=gnu2x -Os -Wno-error -Wno-unused-function -Wno-unused-variable
src = game.c rt.c plat.c sheets.c
all: game.z64
$(BUILD_DIR)/game.elf: $(src:%.c=$(BUILD_DIR)/%.o)
game.z64: N64_ROM_TITLE="Molten"
-include $(wildcard $(BUILD_DIR)/*.d)
)MK", "game.z64", "build/game.elf", "/opt/libdragon/bin/mips64-elf-size"};
  }
  return {"", "", "", ""};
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
  std::ofstream(dir / "Makefile", std::ios::binary) << r.makefile;
  std::string remote = "/tmp/molten-" + plat + "-" + std::to_string(::getpid());
  std::string script = "#!/bin/bash\ncd " + remote + "\nexport N64_INST=/opt/libdragon\nmake -j8 2>&1 | tail -40\ntest -f " + r.artifact + " || exit 1\n" + r.size + " " + r.elf + " | tail -1 > size.txt\n";
  std::ofstream(dir / "build.sh", std::ios::binary) << script;
  std::string w = kWsl;
  int status = 0;
  run_shell(w + "mkdir -p " + remote, status);
  std::string send = "tar --no-mac-metadata --no-xattrs -C " + shell_quote(dir.string()) + " -cf - --exclude=build --exclude=game.z64 . | " + w + "tar -xf - -C " + remote + " 2>&1";
  std::string output = run_shell("COPYFILE_DISABLE=1 " + send, status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "couldn't send this to the PC: " + output.substr(0, 400), a.json);
  output = run_shell(w + "bash " + remote + "/build.sh 2>&1", status);
  if (status != 0) {
    int ignored = 0;
    run_shell(w + "rm -rf " + remote, ignored);
    return tool_error(Code::MOL0601, entry, t.toolchain.name + " couldn't build this: " + output.substr(output.size() > 1800 ? output.size() - 1800 : 0), a.json);
  }
  run_shell(w + "tar -cf - -C " + remote + " " + r.artifact + " size.txt | tar -xf - -C " + shell_quote(dir.string()), status);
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
  if (t.builder == "libdragon") return &libdragon;
  return nullptr;
}

std::string early_plat_source(const std::string& plat) {
  return plat == "n64" ? kPlatN64 : "";
}

std::string early_defines(const std::string& plat) {
  if (plat == "n64") return "#define PLAT_W 320\n#define PLAT_H 240\n#define PLAT_FOCAL 171\n#define PLAT_LINES 262\n";
  return "";
}

}  // namespace molten
