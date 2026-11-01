// The devkitARM builder, for the GBA: thumb code in ROM, libgba, and a header gbafix writes.
#include <filesystem>
#include <fstream>
#include <sstream>

#include "tiles16.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kProbe = "/root/work/tools/t16/dkarm/root/opt/devkitpro/devkitARM/bin/arm-none-eabi-gcc";

bool dkarm_ready(const TargetProfile&, const Pack*, std::string& why) { return pc_tool_ready("DEVKITPRO", kProbe, why); }

int dkarm_compile(const std::string& out, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  std::string script =
      "D=${DEVKITPRO:-/root/work/tools/t16/dkarm/root/opt/devkitpro}\n"
      "B=$D/devkitARM/bin/arm-none-eabi\n"
      "$B-gcc -mthumb -mthumb-interwork -mcpu=arm7tdmi -O2 -fno-strict-aliasing -Wall -Wno-unused -I$D/libgba/include -specs=gba.specs main.c -L$D/libgba/lib -lgba -Wl,-Map,game.map -o game.elf\n"
      "$B-objcopy -O binary game.elf game.gba\n"
      "$D/tools/bin/gbafix game.gba -tMOLTEN -cMOLT -mKL >/dev/null\n"
      "$B-nm -S game.elf | grep -E ' [tTdDbBrR] ' > game.sym\n"
      "$B-size game.elf | tail -1 > game.size\n";
  std::string output;
  if (pc_tool_run("DEVKITPRO", out, script, output) != 0) return tool_error(Code::MOL0601, entry, "devkitARM couldn't build this: " + output.substr(0, 1800), a.json);
  fs::path dir = out;
  c.artifact = (dir / "game.gba").string();
  std::ifstream size(dir / "game.size");
  long long text = 0, data = 0, bss = 0;
  size >> text >> data >> bss;
  c.rom = text + data;
  c.ram = data + bss;
  std::ifstream symbols(dir / "game.sym");
  std::string line;
  while (std::getline(symbols, line)) {
    std::istringstream row(line);
    std::string at, bytes, type, name;
    if (row >> at >> bytes >> type >> name) c.symbol_bytes[name] = std::strtoll(bytes.c_str(), nullptr, 16);
  }
  return -1;
}

}  // namespace

const Builder* tiles16_builder(const std::string& name) {
  static const Builder dkarm{"devkitARM", dkarm_ready, dkarm_compile};
  if (name == "devkitarm") return &dkarm;
  return nullptr;
}

}  // namespace molten
