// Water and bridges: packages/terrain/src/water.ts and bridges.ts. Water is a surface level over the ground; the terrain only
// suggests where a bridge can go and marks its deck once one is chosen.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/terrain.hpp"

namespace keel::terrain {

enum class WaterClass : std::uint8_t { dry, shallow, deep };
std::string_view name_of(WaterClass c);
WaterClass water_class(const Terrain& t, int i, int j);

using TileList = std::vector<std::pair<int, int>>;

struct FloodOptions {
  double max = std::numeric_limits<double>::infinity();
  bool edges = true;
};
/** Fill the basin 4-connected to a tile: the tiles, or nothing when it leaks past `max` or, without `edges`, off the map. */
std::optional<TileList> flood_water(Terrain& t, int i, int j, int level, const FloodOptions& options = {});
/** Take the water off tiles: all, or those whose level is `level`. */
int drain(Terrain& t, std::optional<int> level = std::nullopt);

struct WaterBody {
  int level = 0, tiles = 0;
  std::array<int, 4> rect{};  // inclusive
  int deep = 0;
  std::array<int, 2> at{};
};
/** Every body of water, largest first. */
std::vector<WaterBody> water_bodies(const Terrain& t);

struct RiverOptions {
  int width = 2, depth = 1, flag = 16;
};
/** Carve along a path of tiles, source first: the levels along it. */
std::vector<int> carve_river(Terrain& t, std::span<const std::pair<int, int>> path, const RiverOptions& options = {});

struct BridgeSpan {
  std::array<int, 2> from{}, to{};
  int axis = 0, length = 0, level = 0;
  /** What it crosses: water, or a gap. */
  bool over_water = false;
  int deep = 0;
  bool joins = false;
  double score = 0;
};
struct SpanOptions {
  int max_span = 8, min_span = 1;
  std::function<bool(int, int)> prefer;
  std::span<const std::int32_t> regions{};
  bool preferred_only = false;
};
/** Every straight span a bridge could take, best first. */
std::vector<BridgeSpan> bridge_spans(const Terrain& t, const SpanOptions& options = {});
TileList span_tiles(const BridgeSpan& s);
void apply_bridge(Terrain& t, const BridgeSpan& s);
void remove_bridge(Terrain& t, const BridgeSpan& s);
struct BridgePlacement {
  std::array<double, 3> pos{};
  double yaw = 0, length = 0, width = 0;
  int level = 0;
};
BridgePlacement bridge_placement(const Terrain& t, const BridgeSpan& s, double overlap = 0.5, double width = 1);

}  // namespace keel::terrain
