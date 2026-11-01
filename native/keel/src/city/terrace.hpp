// terraces.ts as height.cpp reads it. Not public: a Terrace is, the laying of one isn't.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "keel/city.hpp"

namespace keel {

struct TerraceRoads {
  std::shared_ptr<const RoadGraph> graph;
  std::shared_ptr<RoadField> field;
  std::function<double(int, double)> road_at;
};
/** The roads between each pair of junctions, both ways, and each junction by where it stands. */
struct TerraceIndex {
  explicit TerraceIndex(const RoadGraph& g);
  std::map<std::pair<double, double>, int> node;
  std::map<std::pair<int, int>, std::vector<const RoadEdge*>> between;
};
std::optional<Terrace> terrace_of(const TerraceRoads& roads, const TerraceIndex& ix, const Block& block);
int lay_terrace(HeightGrid& land, LockGrid& lock, const Block& block, const Terrace& t);

}  // namespace keel
