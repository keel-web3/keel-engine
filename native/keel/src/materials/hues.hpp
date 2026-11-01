// The two hues a block's cells split into, shared by the recipe's lean and the analysis's evidence: each cell's mean chroma less
// its row's, then eight rounds of two-means from the bluest and yellowest cells.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "keel/dmath.hpp"

namespace keel::materials {

using Chroma = std::array<double, 2>;

inline std::vector<Chroma> cell_chroma(const std::vector<Chroma>& raw, int columns) {
  std::vector<Chroma> out(raw.size());
  for (int i = 0; i < static_cast<int>(raw.size()); i += 1) {
    double a = 0, b = 0;
    int count = 0;
    for (int j = 0; j < static_cast<int>(raw.size()); j += 1) {
      if (j / columns != i / columns) continue;
      a = a + raw[j][0];
      b = b + raw[j][1];
      count += 1;
    }
    out[i] = {raw[i][0] - a / count, raw[i][1] - b / count};
  }
  return out;
}

/** Fills side_of (one per cell) and returns how far apart the two hues sit. */
inline double hue_split(const std::vector<Chroma>& chroma, std::vector<std::uint8_t>& side_of) {
  Chroma lo = chroma[0], hi = chroma[0];
  for (const Chroma& c : chroma) {
    if (c[1] < lo[1]) lo = c;
    if (c[1] > hi[1]) hi = c;
  }
  std::array<Chroma, 2> centres{lo, hi};
  side_of.assign(chroma.size(), 0);
  for (int round = 0; round < 8; round += 1) {
    for (std::size_t i = 0; i < chroma.size(); i += 1) {
      const auto& c = chroma[i];
      side_of[i] = dhypot(c[0] - centres[1][0], c[1] - centres[1][1]) < dhypot(c[0] - centres[0][0], c[1] - centres[0][1]) ? 1 : 0;
    }
    const std::array<Chroma, 2> was = centres;
    for (int s = 0; s < 2; s += 1) {
      double a = 0, b = 0;
      int count = 0;
      for (std::size_t i = 0; i < chroma.size(); i += 1) {
        if (side_of[i] != s) continue;
        a = a + chroma[i][0];
        b = b + chroma[i][1];
        count += 1;
      }
      centres[s] = count == 0 ? was[s] : Chroma{a / count, b / count};
    }
  }
  return dhypot(centres[0][0] - centres[1][0], centres[0][1] - centres[1][1]);
}

}  // namespace keel::materials
