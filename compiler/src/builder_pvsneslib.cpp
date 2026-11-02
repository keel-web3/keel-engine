// The PVSnesLib builder, for the SNES: 816-tcc, its optimiser, WLA, and a LoROM head with 32 KB of battery RAM.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>

#include "tiles16.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kProbe = "/root/work/tools/t16/pvsneslib/pvsneslib/devkitsnes/bin/816-tcc";

const char* const kHead = R"ASM(.DEFINE FASTROM 1

.MEMORYMAP
  SLOTSIZE $8000
  DEFAULTSLOT 0
  SLOT 0 $8000
  SLOT 1 $0 $2000
  SLOT 2 $2000 $E000
  SLOT 3 $0 $10000
.ENDME

.ROMBANKSIZE $8000
.ROMBANKS 8

.SNESHEADER
  ID "SNES"
  NAME "MOLTEN               "
  FASTROM
  LOROM
  CARTRIDGETYPE $02
  ROMSIZE $08
  SRAMSIZE $05
  COUNTRY $01
  LICENSEECODE $00
  VERSION $00
.ENDSNES

.SNESNATIVEVECTOR
  COP EmptyHandler
  BRK EmptyHandler
  ABORT EmptyHandler
  NMI VBlank
  IRQ EmptyHandler
.ENDNATIVEVECTOR

.SNESEMUVECTOR
  COP EmptyHandler
  ABORT EmptyHandler
  NMI EmptyHandler
  RESET tcc__start
  IRQBRK EmptyHandler
.ENDEMUVECTOR
)ASM";

bool pv_ready(const TargetProfile&, const Pack*, std::string& why) { return pc_tool_ready("PVSNESLIB_HOME", kProbe, why); }

int pv_compile(const std::string& out, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  fs::path dir = out;
  std::ofstream(dir / "hdr.asm", std::ios::binary) << kHead;
  std::string script =
      "P=${PVSNESLIB_HOME:-/root/work/tools/t16/pvsneslib/pvsneslib}\n"
      "L=$P/pvsneslib/lib/LoROM_FastROM\n"
      "$P/devkitsnes/bin/816-tcc -I$P/pvsneslib/include -I$P/devkitsnes/include -I. -F -c main.c -o main.ps\n"
      "$P/devkitsnes/tools/816-opt -i main.ps -o main.asm\n"
      // Row sizes multiply on every table index, and the library's multiply is a slow loop. See fast_mul in hw.asm.
      "sed -i 's/jsr.l tcc__mul$/jsr.l fast_mul/' main.asm\n"
      // A row's field, on every access: add to the low word as it loads. The sum stays in A, as 816-opt left it.
      "sed -i -E -z 's/lda ([^\\n]*,s)\\nsta\\.b (tcc__r[0-9]+)\\nlda ([^\\n]*,s)\\nsta\\.b \\2h\\nclc\\nlda\\.b \\2\\nadc\\.w (#[0-9]+)\\nsta\\.b \\2\\n/lda \\3\\nsta.b \\2h\\nlda \\1\\nclc\\nadc.w \\4\\nsta.b \\2\\n/g' main.asm\n"
      "$P/devkitsnes/bin/wla-65816 -d -s -x -o main.obj main.asm\n"
      "$P/devkitsnes/bin/wla-65816 -d -s -x -o hdr.obj hdr.asm\n"
      "$P/devkitsnes/bin/wla-65816 -d -s -x -o hw.obj hw.asm\n"
      "printf '[objects]\\nmain.obj\\nhw.obj\\nhdr.obj\\n%s/crt0_snes.obj\\n%s/libc.obj\\n%s/libm.obj\\n%s/libtcc.obj\\n' $L $L $L $L > linkfile\n"
      "$P/devkitsnes/bin/wlalink -d -s -v -A -c -L $L linkfile game.sfc > game.link\n";
  std::string output;
  if (pc_tool_run("PVSNESLIB_HOME", out, script, output) != 0) return tool_error(Code::MOL0601, entry, "PVSnesLib couldn't build this: " + output.substr(output.size() > 1800 ? output.size() - 1800 : 0), a.json);
  c.artifact = (dir / "game.sfc").string();
  // WLA's summary: "ROM: 218183 bytes (83.23%) free of total 262144."
  std::string link = read_file((dir / "game.link").string());
  std::smatch hit;
  static const std::regex rom("ROM: (\\d+) bytes .* free of total (\\d+)"), ram("RAM: (\\d+) bytes .* free of total (\\d+)");
  if (std::regex_search(link, hit, rom)) c.rom = std::stoll(hit[2]) - std::stoll(hit[1]);
  if (std::regex_search(link, hit, ram)) c.ram = std::stoll(hit[2]) - std::stoll(hit[1]);
  std::ifstream symbols(dir / "game.sym");
  std::vector<std::pair<long long, std::string>> all;
  std::string word, name;
  while (symbols >> word >> name) {
    size_t colon = word.find(':');
    if (colon == std::string::npos) continue;
    all.emplace_back(std::strtoll(word.substr(0, colon).c_str(), nullptr, 16) * 65536 + std::strtoll(word.substr(colon + 1).c_str(), nullptr, 16), name);
  }
  std::sort(all.begin(), all.end());
  for (size_t i = 0; i + 1 < all.size(); i += 1) c.symbol_bytes[all[i].second] = all[i + 1].first - all[i].first;
  return -1;
}

}  // namespace

const Builder* pvsneslib_builder() {
  static const Builder pv{"PVSnesLib", pv_ready, pv_compile};
  return &pv;
}

}  // namespace molten
