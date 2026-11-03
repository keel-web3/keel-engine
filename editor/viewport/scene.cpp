// Reads what the shell prepared with `molten parts --art`. [private]
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include "viewport.hpp"

// A manifest is lines of tab-separated words:
//   asset <key> <prefix> <art file>
//   colours <nine floats>
//   part <number> <path>      one a row of `molten parts`, in its order
std::shared_ptr<Asset> loadAsset(const std::string& manifest, std::string& error) {
  std::ifstream in(manifest);
  if (!in) { error = "can't read " + manifest; return nullptr; }
  auto a = std::make_shared<Asset>();
  std::string line, artFile;
  while (std::getline(in, line)) {
    std::vector<std::string> w;
    std::stringstream ss(line);
    for (std::string t; std::getline(ss, t, '\t');) w.push_back(t);
    if (w.empty()) continue;
    if (w[0] == "asset" && w.size() == 4) { a->key = w[1]; a->prefix = w[2]; artFile = w[3]; }
    else if (w[0] == "colours" && w.size() == 10) { for (int i = 0; i < 9; i++) a->colours[i] = std::stof(w[i + 1]); }
    else if (w[0] == "part" && w.size() == 3) a->parts.push_back({std::stoi(w[1]), w[2]});
  }
  if (a->key.empty()) { error = manifest + " names no asset"; return nullptr; }
  std::ifstream art(artFile, std::ios::binary);
  if (!art) { error = "can't read " + artFile; return nullptr; }
  for (size_t i = 0; i < a->parts.size(); i++) {
    uint32_t n = 0;
    art.read((char*)&n, 4);
    if (!art) { error = artFile + " ends early"; return nullptr; }
    const size_t at = a->art.size();
    a->art.resize(at + n);
    art.read((char*)(a->art.data() + at), n * 4);
    if (!art) { error = artFile + " ends early"; return nullptr; }
    // A part may be other than a mesh: its floats aren't vertices, and this can't draw them.
    if (n % 24) a->art.resize(at);
  }
  if (a->art.empty()) { error = a->key + " has no geometry"; return nullptr; }
  float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
  for (size_t v = 0; v < a->art.size(); v += 8) for (int k = 0; k < 3; k++) {
    lo[k] = std::min(lo[k], a->art[v + k]);
    hi[k] = std::max(hi[k], a->art[v + k]);
  }
  a->bounds = {lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]};
  return a;
}
