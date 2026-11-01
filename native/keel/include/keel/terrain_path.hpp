// Walkability, flow fields and HPA*: packages/terrain/src/pathing.ts, flowfield.ts and hpa.ts. A byte of links per tile, one search
// from a goal for every unit heading there, and a coarse sector graph so a field need only cover the corridor a group walks.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "keel/terrain.hpp"

namespace keel::terrain {

// ---------------------------------------------------------------- pathing.ts

enum class MoveClass : std::uint8_t { ground, large, hover, amphibious };
std::string_view name_of(MoveClass c);

struct PathGrid {
  int width = 0, depth = 0;
  MoveClass move_class = MoveClass::ground;
  /** Per tile: 0 blocked, else the cost of stepping onto it. */
  std::vector<std::uint8_t> cost;
  /** Per tile: bit d set when a step to its dir8 neighbour d is allowed. */
  std::vector<std::uint8_t> links;
  /** Per tile: the level a unit walks at there. */
  std::vector<std::int16_t> level;
  std::uint32_t version = 0;
  bool passable(int i, int j) const;
  bool linked(int i, int j, int d) const;
};

struct PathOptions {
  MoveClass move_class = MoveClass::ground;
  /** A byte a tile (1: blocked), or a test. */
  std::span<const std::uint8_t> blocked{};
  std::function<bool(int, int)> blocked_at;
  /** Cost overrides by terrain type name. */
  std::map<std::string, double, std::less<>> costs;
  double ford = 5, bridge = 1;
};
PathGrid build_path_grid(const Terrain& t, const PathOptions& options = {});
PathGrid path_grid_of(int width, int depth, std::vector<std::uint8_t> cost, std::vector<std::uint8_t> links, MoveClass move_class = MoveClass::ground, std::vector<std::int16_t> level = {});

struct Regions {
  std::vector<std::int32_t> label;
  int count = 0;
  std::vector<int> sizes;
};
Regions regions(const PathGrid& g);
std::vector<std::uint8_t> clearance(const PathGrid& g);

std::vector<std::uint8_t> save_path_grid(const PathGrid& g);
PathGrid load_path_grid(std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------- flowfield.ts

inline constexpr std::uint32_t kUnreached = 0xffffffffu;
inline constexpr std::uint8_t kGoal = 8, kNone = 255;

struct FlowField {
  int width = 0, depth = 0;
  std::vector<std::uint32_t> dist;
  std::vector<std::uint8_t> dir;
  std::vector<int> goals;
  int reached = 0;
};
struct FlowOptions {
  /** Reuse a field's arrays. */
  FlowField* into = nullptr;
  std::span<const std::uint8_t> within{};
  double max_dist = kUnreached - 1.0;
};
/** Goals as tile indices. */
FlowField flow_field(const PathGrid& g, std::span<const int> goals, const FlowOptions& options = {});
std::vector<std::array<int, 2>> follow_field(const FlowField& f, int i, int j, std::optional<int> max = std::nullopt);
std::array<double, 2> steer(const FlowField& f, double x, double z, double tile_size);

std::vector<std::uint8_t> save_flow(const FlowField& f);
FlowField load_flow(std::span<const std::uint8_t> bytes);

/** Fields by key, the least recently used dropped past `capacity`. */
class FlowCache {
 public:
  using Field = std::shared_ptr<const FlowField>;
  using Make = std::function<FlowField(FlowField* spare)>;
  explicit FlowCache(int capacity = 256) : capacity_(capacity) {}
  Field get(const std::string& key, const Make& make);
  bool has(const std::string& key) const { return map_.count(key) != 0; }
  void clear();
  int size() const { return static_cast<int>(map_.size()); }
  int hits() const { return hits_; }
  int misses() const { return misses_; }

 private:
  using Row = std::pair<std::string, Field>;
  int capacity_, hits_ = 0, misses_ = 0;
  std::list<Row> rows_;  // oldest first
  std::unordered_map<std::string, std::list<Row>::iterator> map_;
};

// ---------------------------------------------------------------- hpa.ts

struct SectorNode {
  int k = 0, sector = 0;
};
struct SectorRoute {
  double cost = 0;
  std::vector<int> sectors, nodes;
};
struct SectorStats {
  int nodes = 0, edges = 0;
};

class SectorGraph {
 public:
  explicit SectorGraph(std::shared_ptr<const PathGrid> grid, int size = 16, int spacing = 5);
  int size() const { return size_; }
  int sectors_x() const { return sectors_x_; }
  int sectors_z() const { return sectors_z_; }
  const std::vector<SectorNode>& nodes() const { return nodes_; }
  const std::vector<std::vector<std::pair<int, double>>>& edges() const { return edges_; }
  const SectorStats& stats() const { return stats_; }
  int sector_of(int i, int j) const;
  std::array<int, 4> sector_rect(int s) const;
  /** A route between two tiles, or nothing when the goal can't be reached. */
  std::optional<SectorRoute> route(std::array<int, 2> from, std::array<int, 2> to);
  /** The tiles of a route's sectors, and `pad` sectors round each: flow_field's `within`. */
  std::vector<std::uint8_t> corridor(const SectorRoute& route, int pad = 0) const;
  void refresh(std::shared_ptr<const PathGrid> grid = nullptr);

 private:
  void build();
  void search(int start, const std::array<int, 4>& rect, bool backward);
  std::shared_ptr<const PathGrid> g_;
  int size_, spacing_, width_, depth_, sectors_x_, sectors_z_;
  std::vector<SectorNode> nodes_;
  std::vector<std::vector<std::pair<int, double>>> edges_;
  std::vector<std::vector<int>> by_sector_;
  std::vector<double> local_;
  std::vector<int> touched_;
  SectorStats stats_;
};

}  // namespace keel::terrain
