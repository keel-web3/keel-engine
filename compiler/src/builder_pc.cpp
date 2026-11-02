// Where the 16-bit toolchains live. Each runs here if its env names it, and otherwise on the PC, in WSL distro libdragon.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <unistd.h>

#include "tiles16.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const char* const kWsl = "ssh -o ConnectTimeout=8 windows wsl -d libdragon -u root -- ";

// The far shell is Windows', so a line stays inside double quotes there.
std::string on_pc(const std::string& line) { return kWsl + std::string("bash -c ") + shell_quote("\"" + line + "\""); }

}  // namespace

void read_gnu_sizes(const std::string& dir, Compiled& c) {
  std::ifstream size(fs::path(dir) / "game.size");
  long long text = 0, data = 0, bss = 0;
  size >> text >> data >> bss;
  c.rom = text + data;
  c.ram = data + bss;
  std::ifstream symbols(fs::path(dir) / "game.sym");
  std::string line;
  while (std::getline(symbols, line)) {
    std::istringstream row(line);
    std::string at, bytes, type, name;
    if (row >> at >> bytes >> type >> name) c.symbol_bytes[name] = std::strtoll(bytes.c_str(), nullptr, 16);
  }
}

const Builder* tiles16_builder(const std::string& name) {
  if (name == "devkitarm") return devkitarm_builder();
  if (name == "sgdk") return sgdk_builder();
  if (name == "pvsneslib") return pvsneslib_builder();
  return nullptr;
}

bool pc_tool_ready(const char* env, const std::string& probe, std::string& why) {
  if (const char* here = std::getenv(env)) {
    if (fs::exists(here)) return true;
    why = std::string(env) + " is set to " + here + ", which isn't there";
    return false;
  }
  static std::map<std::string, bool> known;
  auto hit = known.find(probe);
  if (hit == known.end()) {
    int status = 0;
    run_shell(std::string(kWsl) + "test -e " + probe + " 2>/dev/null", status);
    hit = known.emplace(probe, status == 0).first;
  }
  if (!hit->second) why = probe + " isn't on the PC: set " + env + " to use a toolchain here";
  return hit->second;
}

int pc_tool_run(const char* env, const std::string& dir, const std::string& script, std::string& output) {
  std::ofstream(fs::path(dir) / "build.sh", std::ios::binary) << "set -e\n" << script;
  int status = 0;
  if (std::getenv(env) != nullptr) {
    output = run_shell("cd " + shell_quote(dir) + " && sh build.sh 2>&1", status);
    return status;
  }
  std::string remote = "/root/work/tools/t16/run/build-" + std::to_string(::getpid());
  std::string local_tar = (fs::path(dir) / ".back.tar").string();
  // The list stays short of what build.sh made last time, so a folder that's built twice doesn't send its ROM.
  std::string send = "tar cf - -C " + shell_quote(dir) + " --exclude=.back.tar . | " + on_pc("mkdir -p " + remote + " ; tar xf - -C " + remote);
  output = run_shell(send + " 2>&1", status);
  if (status != 0) return status;
  output = run_shell(on_pc("cd " + remote + " ; sh build.sh 2>&1"), status);
  if (status == 0) {
    int moved = 0;
    run_shell(on_pc("cd " + remote + " ; tar cf - .") + " > " + shell_quote(local_tar) + " && tar xf " + shell_quote(local_tar) + " -C " + shell_quote(dir) + " 2>&1; rm -f " + shell_quote(local_tar), moved);
    if (moved != 0) status = moved;
  }
  int cleaned = 0;
  run_shell(kWsl + std::string("rm -rf ") + remote, cleaned);
  return status;
}

}  // namespace molten
