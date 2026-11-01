// What the 16-bit tiles class shares with its builders and machine layers.
#pragma once
#include <string>

#include "targets.hpp"

namespace molten {

// Ground tiles, in the order the class packs them. Index 0 is blank.
const int kTileDigit16 = 1, kTileLetter16 = 11, kTileStar16 = 37, kTileFull16 = 41, kTileEmpty16 = 42, kTileSpot16 = 43;

// Battery RAM: the report's head at 0, checkpoints from 32, one byte of cost per frame from here.
const int kCostsAt16 = 24576;

struct Machine16 {
  const char* header;
  const char* source;
  const char* assembly;  // Hand-written parts, or empty.
  int ground_base;  // The tile number the ground's tile 0 lands on.
};
Machine16 tiles16_machine(const std::string& plat);

extern const char* const kTiles16Header;
extern const char* const kTiles16Runtime;

// The class's builder for a profile's `builder` word, or null.
const Builder* tiles16_builder(const std::string& name);

// A toolchain lives on the PC, in WSL distro libdragon, unless `env` names it here. Sends the folder over, runs its
// build.sh there, and brings back everything it wrote. `found` says whether `probe` is there to run.
bool pc_tool_ready(const char* env, const std::string& probe, std::string& why);
int pc_tool_run(const char* env, const std::string& dir, const std::string& script, std::string& output);
// Sizes from what a GNU toolchain's build.sh left: game.size from `size`, game.sym from `nm -S`.
void read_gnu_sizes(const std::string& dir, Compiled& c);
const Builder* devkitarm_builder();
const Builder* sgdk_builder();
const Builder* pvsneslib_builder();

int run_build_tiles16(const Args& a);
int run_fit_tiles16(const Args& a);

}  // namespace molten
