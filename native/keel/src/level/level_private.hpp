// What the files of keel_level share and nobody else does.
#pragma once

#include "keel/level.hpp"

namespace keel::level {

Value to_json(const Thing& t);
Value to_json(const ScatterRegion& r);
Value to_json(const Road& r);
Value to_json(const WaterFeature& w);
Value to_json(const Spawn& s);
Value to_json(const Marker& m);
Value to_json(const Region& r);
Value to_json(const Resource& r);
Thing thing_of(const Value& v);
Tile tile_value(const Value& v);

/** What an op touched, before it ran, or after it (for redo). */
struct OpSnapshot {
  std::optional<terrain::TilePatch> terrain;
  std::vector<std::pair<std::string, std::optional<Thing>>> things;
  std::optional<std::vector<ScatterRegion>> scatter;
  std::optional<std::vector<Road>> roads;
  std::optional<std::vector<WaterFeature>> water;
  std::optional<std::vector<Spawn>> spawns;
  std::optional<std::vector<Marker>> markers;
  std::optional<std::vector<Region>> regions;
  std::optional<std::vector<Resource>> resources;
  std::optional<Value> settings;
};
struct OpEntry {
  OpSnapshot before;
  std::optional<OpSnapshot> after;
  LevelChange event;
};
struct History {
  std::vector<OpEntry> done, undone;
};
History& history_of(Level& level);

}  // namespace keel::level
