// The GBDK-2020 builder. Link flags, cart type and the 16 KB bank rule follow crucible.exe and egress.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "targets.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

std::string gbdk_home() {
  if (const char* env = std::getenv("GBDK_HOME")) return env;
  const char* home = std::getenv("HOME");
  return std::string(home != nullptr ? home : "") + "/.cache/gbdk-4.5.0";
}

bool gbdk_ready(const TargetProfile&, const Pack*, std::string& why) {
  if (fs::exists(gbdk_home() + "/bin/lcc")) return true;
  why = "GBDK-2020 4.5.0 isn't at " + gbdk_home() + ": set GBDK_HOME";
  return false;
}

// Bytes per symbol from the .noi GBDK writes beside a ROM, each one up to the next symbol in its bank.
void read_symbols(const std::string& noi, std::map<std::string, long long>& out) {
  std::vector<std::pair<long long, std::string>> all;
  std::ifstream in(noi);
  std::string word, name, value;
  while (in >> word >> name >> value) {
    if (word != "DEF") continue;
    long long at = std::strtoll(value.c_str(), nullptr, 16);
    if (at >= 0x8000 && at < 0x10000) continue;
    if (name.rfind("_", 0) == 0) all.emplace_back(at, name.substr(1));
    else if (name.rfind("s__", 0) == 0 || name.rfind("l__", 0) == 0) all.emplace_back(at, "");
  }
  std::sort(all.begin(), all.end());
  for (size_t i = 0; i + 1 < all.size(); i += 1) {
    if (!all[i].second.empty()) out[all[i].second] = all[i + 1].first - all[i].first;
  }
}

long long area_size(const std::string& map, const std::string& area) {
  // The map's summary: _NAME then a base and a length, in hex.
  size_t at = 0;
  long long total = 0;
  while ((at = map.find("\n" + area, at)) != std::string::npos) {
    size_t line = at + 1;
    size_t end = map.find('\n', line);
    std::string text = map.substr(line, end - line);
    at = end;
    char name[64];
    unsigned base = 0, size = 0;
    if (std::sscanf(text.c_str(), "%63s %x %x", name, &base, &size) == 3 && area == name) total += size;
  }
  return total;
}

int gbdk_compile(const std::string& out, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  fs::path dir = out;
  std::string lcc = gbdk_home() + "/bin/lcc";
  std::string flags = "-c -Wa-l -Wf--disable-warning -Wf110 -Wf--disable-warning -Wf126";
  std::string q = shell_quote(lcc);
  std::string command = "cd " + shell_quote(dir.string()) + " && " + q + " " + flags + " -o game.o game.c 2>&1 && " + q + " " + flags + " -o rt.o rt.c 2>&1 && " + q + " -Wb-ext=.rel -Wm-yt0x1B -Wm-yoA -Wm-ya16 -Wm-yC -Wm-yS -Wm-ynMOLTEN -Wl-j -Wl-m -Wl-g.STACK=0xE000 -o game.gbc game.o rt.o 2>&1";
  int status = 0;
  std::string output = run_shell(command, status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "GBDK couldn't build this: " + output.substr(0, 1800), a.json);
  c.artifact = (dir / "game.gbc").string();
  read_symbols((dir / "game.noi").string(), c.symbol_bytes);
  std::string map = read_file((dir / "game.map").string());
  c.rom = area_size(map, "_CODE") + area_size(map, "_HOME") + area_size(map, "_BASE") + area_size(map, "_INITIALIZER") + area_size(map, "_LIT") + area_size(map, "_GSINIT") + area_size(map, "_GSFINAL");
  c.ram = area_size(map, "_DATA") + area_size(map, "_BSS") + area_size(map, "_INITIALIZED");
  return -1;
}

// A pack's builder: Molten's output is in the folder, and the pack's own program makes something of it.
bool pack_ready(const TargetProfile&, const Pack* pack, std::string& why) {
  if (fs::exists(fs::path(pack->dir) / pack->builder_cmd)) return true;
  why = "pack " + pack->id + " names a builder that isn't there";
  return false;
}

int pack_compile(const std::string& dir, const std::string& entry, const TargetProfile& t, const Pack* pack, Compiled& c, const Args& a) {
  JsonValue job;
  job.set("schema") = json_text("keel-build-job@1");
  job.set("target") = json_text(t.id);
  job.set("dir") = json_text(fs::absolute(dir).string());
  job.set("entry") = json_text(entry);
  std::string file = (fs::path(dir) / "job.json").string();
  std::ofstream(file, std::ios::binary) << write_json(job, true) << "\n";
  int status = 0;
  std::string output = run_shell(shell_quote((fs::path(pack->dir) / pack->builder_cmd).string()) + " " + shell_quote(file) + " 2>&1", status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "pack " + pack->id + " couldn't build this: " + output.substr(0, 1800), a.json);
  JsonValue result;
  if (!parse_json(read_file((fs::path(dir) / "built.json").string()), result)) return tool_error(Code::MOL0601, entry, "pack " + pack->id + " wrote no built.json", a.json);
  c.artifact = (fs::path(dir) / result.str("artifact")).string();
  c.rom = result.num("rom");
  c.ram = result.num("ram");
  return -1;
}

// The browser needs no toolchain: Molten writes the page itself.
bool browser_ready(const TargetProfile&, const Pack*, std::string&) { return true; }
int browser_compile(const std::string&, const std::string&, const TargetProfile&, const Pack*, Compiled&, const Args&) { return -1; }

}  // namespace

const Builder* builder_for(const TargetProfile& t, const Pack* pack) {
  static const Builder gbdk{"GBDK", gbdk_ready, gbdk_compile};
  static const Builder packed{"pack", pack_ready, pack_compile};
  if (pack != nullptr && !pack->builder_cmd.empty()) return &packed;
  static const Builder browser{"browser", browser_ready, browser_compile};
  if (t.builder == "gbdk") return &gbdk;
  if (t.builder == "browser") return &browser;
  return nullptr;
}

}  // namespace molten
