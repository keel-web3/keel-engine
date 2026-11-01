// Cliffs and ramps: packages/terrain/src/cliffs.ts. Every tile's top has four corners, and comparing two tiles' corners along their
// shared edge says everything: cliffs, ramp sides, walkability and the ground's faces all come from that one rule.
#pragma once

#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "keel/terrain.hpp"

namespace keel::terrain {

/** [x0z0, x1z0, x0z1, x1z1], in steps. */
std::array<int, 4> corner_levels(const Terrain& t, int i, int j);
/** The levels at the two ends of a tile's edge toward dir4 `d`, in world order. */
std::array<int, 2> edge_levels(const Terrain& t, int i, int j, int d);
bool meets(const Terrain& t, int i, int j, int d);

struct CliffFace {
  int i = 0, j = 0, dir = 0;
  std::array<int, 2> low{}, high{};
  /** The biggest drop along it, in steps. */
  int drop = 0;
};
/** The face on a tile's edge toward `d`, if it stands higher there than its neighbour. Off the map: down to `floor`, or none without one. */
std::optional<CliffFace> cliff_face(const Terrain& t, int i, int j, int d, std::optional<int> floor = std::nullopt);
std::vector<CliffFace> cliff_faces(const Terrain& t);
std::vector<CliffFace> cliff_faces(const Terrain& t, const std::array<int, 4>& rect);

bool can_ramp(const Terrain& t, int i, int j, int d);
struct RampSite {
  int i = 0, j = 0, dir = 0, from = 0;
};
std::vector<RampSite> ramp_sites(const Terrain& t);
std::vector<RampSite> ramp_sites(const Terrain& t, const std::array<int, 4>& rect);
/** A ramp `width` tiles wide, centred across its rise: the tiles made ramps. */
std::vector<std::pair<int, int>> lay_ramp(Terrain& t, int i, int j, int d, int width = 1);

}  // namespace keel::terrain
