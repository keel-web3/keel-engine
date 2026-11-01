// packages/worldgen: structures.ts and overworld.ts. The infinite world: every tile a pure function of (seed, i, j), a block the same tiles
// whichever block asks, structures on a spacing grid.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "keel/worldgen.hpp"

namespace keel::worldgen {

// ---------------------------------------------------------------- structures.ts

struct PlanTile {
  int di = 0, dj = 0;
  std::optional<int> dh;
  std::string type;  // empty: none
  int flags = 0;
};
struct PlanThing {
  std::string kind;
  std::optional<std::string> pack, object;
  std::array<double, 2> at{0, 0};
  std::optional<double> dh;
  double yaw = 0, scale = 1;
  std::vector<std::string> tags;
  std::optional<Rect> foot;
  std::optional<Value> data;
};
struct StructurePlan {
  std::vector<PlanTile> tiles;
  std::vector<PlanThing> things;
};
struct StructureContext {
  Rng* rng = nullptr;
  int seed = 0, level = 0;
  std::string biome;
  int radius = 0;
};
struct StructureDef {
  std::string id;
  int spacing = 0, separation = 0, radius = 0, salt = 0;
  std::optional<std::vector<std::string>> biomes;
  std::optional<double> max_relief, chance;
  std::function<StructurePlan(const StructureContext&)> build;
};
using StructureList = std::vector<std::shared_ptr<const StructureDef>>;
/** STRUCTURES: village, ruin, entrance. */
const StructureList& structures();

struct Column {
  Climate climate;
  double raw = 0;
  int height = 0, water = 0, biome = 0, type = 0, river = 0;
  double edge = 0;
};
using ColumnAt = std::function<Column(double, double)>;

struct PlacedStructure {
  std::shared_ptr<const StructureDef> def;
  std::string id;
  int ci = 0, cj = 0, level = 0;
  std::string biome;
  int seed = 0;
  StructurePlan plan;
  Rect rect{};
  std::vector<WorldThing> things;
};
using Placed = std::shared_ptr<const PlacedStructure>;
/**
 * Structures whose ground reaches into the rectangle. As in the TypeScript, a placed structure is kept by seed, kind, cell, `allowed` and
 * the table's size, process-wide: the same key lands on the same pointer.
 */
std::vector<Placed> structures_in(const StructureList& defs, std::string_view seed, int i0, int j0, int i1, int j1, const ColumnAt& column, const BiomeTable& table, const BiomeSet* allowed);
void stamp_structure(const PlacedStructure& st, TileLayers& L, const TerrainTable& T);
Value to_json(const PlacedStructure& st);

// ---------------------------------------------------------------- overworld.ts

struct OverworldParams {
  double scale = 1, land = 0.05, relief = 1, rivers = 1, lakes = 1;
  bool structures = true, caves = true, ores = true, ramps = true;
  std::optional<std::vector<std::string>> biomes;
  std::optional<std::string> only;
};
/** From the JSON a recipe's stage carries; absent keys keep their defaults. */
OverworldParams overworld_params_of(const Value& v);
Value to_json(const OverworldParams& p);

struct OverworldOptions {
  OverworldParams params;
  Biomes table;   // null: the defaults
  Types types;    // null: the defaults
  std::optional<StructureList> structures;
};

class Overworld;
/** Overworld::block a stage at a time. STAGES in order; the whole is the same bits as block(). */
class BlockSteps {
 public:
  static constexpr std::array<std::string_view, 8> STAGES{"columns", "smooth", "structures", "steep", "ores", "ramps", "caves", "crop"};
  BlockSteps(const Overworld& world, int i0, int j0, int w, int d);
  bool done() const { return at_ >= STAGES.size(); }
  /** Runs the next stage and says which. */
  std::string_view next();
  TileLayers take();

 private:
  void columns();
  void smooth();
  void place();
  void steep();
  void ores();
  void ramps();
  void caves();
  void crop();
  const Overworld& o_;
  int bi0_, bj0_, bw_, bd_, i0_, j0_, w_, d_;
  TileLayers L_, out_;
  std::size_t at_ = 0;
};

class Overworld {
 public:
  explicit Overworld(std::string seed, OverworldOptions options = {});
  const std::string& seed() const { return seed_; }
  const Biomes& table() const { return table_; }
  const Types& types() const { return types_; }
  const OverworldParams& params() const { return P_; }
  static constexpr int kSeaLevel = 0;
  const StructureList& structure_defs() const { return defs_; }

  Climate climate_at(double i, double j) const;
  Column column(double i, double j) const;
  TileLayers block(int i0, int j0, int w, int d) const;
  std::vector<WorldThing> things_in(int i0, int j0, int i1, int j1) const;
  std::vector<Placed> structures_near(int i0, int j0, int i1, int j1) const;
  /** One structure alone, by its id: its own tiles, the same bits as those tiles in any block round it. Nothing: it doesn't stand. */
  std::optional<TileLayers> structure_alone(std::string_view id) const;

 private:
  friend class BlockSteps;
  struct Raw {
    double h = 0;
    Nearest near;
    double dv = 0, bank = 0;
  };
  struct Lake {
    double ci = 0, cj = 0, r = 0, level = 0;
  };
  struct LakeHit {
    double level = 0;
    int depth = 0;
  };
  Raw raw_height(double i, double j, const Climate& c) const;
  std::optional<Lake> lake_of(double a, double b) const;
  std::optional<LakeHit> lake_at(double i, double j) const;
  const BiomeSet* allowed() const { return allowed_ ? &*allowed_ : nullptr; }
  int id(std::string_view name) const;
  int kind_in(std::string_view kind, double t) const;
  int beach_for(double t) const;
  int shore_for(double t) const;

  std::string seed_;
  Biomes table_;
  Types types_;
  OverworldParams P_;
  StructureList defs_;
  NoiseField cont_, temp_, hum_, ero_, weird_, river_f_;
  int detail_, river_s_, ground_, lake_s_, ore_s_, cave_s_, ramp_s_;
  std::optional<BiomeSet> allowed_;
  std::vector<std::vector<std::pair<int, double>>> ground_of_;
  std::vector<int> bed_of_, steep_of_;
  int snow_, river_b_, lake_size_;
  mutable std::unordered_map<std::int32_t, std::optional<Lake>> lake_cache_;
};

/** One block for one set of arguments, however many ask, while someone holds it. */
std::shared_ptr<const TileLayers> shared_block(const Overworld& world, int i0, int j0, int w, int d);

}  // namespace keel::worldgen
