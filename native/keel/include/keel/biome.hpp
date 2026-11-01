// Biomes: packages/biome. A spec says how the land lies, what covers the ground, what grows where and the light and wind it stands
// in. compose_biome makes that a BiomeComposition, plain data with a part per layer: the land's heights and cells are the identity
// every layer stands on, and each ground layer, tree rule, plant rule, the shells, the cover, the vines and the water generate alone
// with the bits they have in the whole. A Biome is the stage built from a composition, keel/tiles ground and keel/flora plants on one
// spring field. The shaders run on the GPU, so what they draw is live; everything they read is exact.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/flora.hpp"
#include "keel/lit_patch.hpp"
#include "keel/tiles.hpp"

namespace keel::biome {

using Bytes = std::vector<std::uint8_t>;
using Range = std::array<double, 2>;
using Names = std::vector<std::string>;

// ---- relief

struct Relief {
  /** plain, hills, ridges, dunes, hummocks, terraces or crags. */
  std::string kind;
  double amp = 0, scale = 1;
};
double noise2(double x, double z, double seed);
double fbm(double x, double z, double seed, int octaves = 4);
double relief_height(const Relief& relief, double x, double z, double seed);

// ---- specs

struct GroundRule {
  std::optional<Range> height, slope, shore, patches;
};
struct GroundShell {
  std::string kind;
  std::optional<double> scale, height, give;
};
struct GroundLayer {
  std::string name;
  std::array<std::string, 4> ramp;
  std::optional<std::string> pattern;
  std::optional<double> scale;
  std::optional<GroundRule> when;
  std::optional<GroundShell> shell;
};
struct PlantRule {
  std::string kind;
  double per100 = 0;
  Range size{0, 0};
  std::optional<double> wide;
  std::optional<Names> on;
  std::optional<Range> height;
  std::optional<double> slope;
  /** dry, shore, in or float. */
  std::optional<std::string> water;
  std::optional<double> stand;
  std::optional<Names> tints, blooms;
  std::optional<double> hangFrom;
  bool bears = false;
};
struct TreeRule {
  std::string species;
  double per100 = 0;
  std::optional<Names> on;
};
struct BiomeLight {
  std::string sun;
  double power = 0;
  std::string sky, earth, fog;
  Range haze{0, 0};
};
struct BiomeWater {
  double level = 0;
  std::string color;
  std::optional<double> clarity;
};
struct BiomeCover {
  std::vector<std::pair<std::string, double>> kinds;
  double per1 = 0;
  Names on;
  Range size{0, 0};
  Names tints;
  std::optional<Names> blooms;
};
struct BiomeVines {
  double per100 = 0;
  std::string on, tint;
  std::optional<std::string> bloom;
};
struct BiomeSpec {
  std::string id, label;
  double temperature = 0, rain = 0;
  Relief relief;
  std::optional<BiomeWater> water;
  std::vector<GroundLayer> ground;
  std::optional<double> depth;
  std::vector<PlantRule> plants;
  std::optional<BiomeCover> cover;
  std::optional<BiomeVines> vines;
  std::optional<std::vector<TreeRule>> trees;
  BiomeLight light;
  double wind = 0;
};

/** The catalogue's own ids, as BIOME_IDS: one define_biome adds is reached by id. */
const Names& biome_ids();
const BiomeSpec& biome_spec(std::string_view id);
/** Adds a biome, or replaces one. */
void define_biome(BiomeSpec spec);
/** The listed biome nearest a climate, on Whittaker's two axes. */
const BiomeSpec& biome_for_climate(double temperature, double rain);

// ---- composition

struct TreePlace {
  std::string species;
  double x = 0, y = 0, z = 0, scale = 0, yaw = 0;
};
struct BiomeOptions {
  double size = 48, cell = 0.5, seed = 1, detail = 1, thick = 1, reach = 1, layers = 12;
  bool shadows = true;
  std::function<double(const TreePlace&)> treeHeight;
};

/** A layer of a composition: a name from the spec, an id, and how much it holds. */
struct BiomePart {
  int id = 0;
  /** ground, shells, trees, plants, cover, vines or water. */
  std::string layer;
  std::string name;
  /** The rule or ground layer it came from. */
  int index = 0;
};
std::vector<BiomePart> biome_parts(const BiomeSpec& spec, const BiomeOptions& options = {});

struct BiomeComposition {
  BiomeSpec spec;
  BiomeOptions options;
  int side = 0;
  double cell = 0, half = 0, level = 0;
  // The identity: every layer stands on these.
  std::vector<float> heights;
  Bytes cells;
  // The layers.
  std::vector<TreePlace> trees;
  std::vector<flora::PlantPlacement> plants;
  /** For each plant rule, where its placements end in `plants`. */
  std::vector<std::uint32_t> ruleEnds;
  std::vector<flora::FloraPlacement> cover;
  std::vector<std::vector<flora::V3>> vines;
  std::vector<BiomePart> parts;
  /** The part this holds alone, or -1 for the whole. */
  int only = -1;
};

/** One layer a step, the land first. Drained, it's compose_biome. */
class BiomeSteps {
 public:
  BiomeSteps(BiomeSpec spec, BiomeOptions options);
  ~BiomeSteps();
  bool step();
  double progress() const;
  BiomeComposition finish();
  /** The identity and one part with nothing else: what it stands on runs, the bits are the whole's, and a Biome of it stages that part. */
  static BiomeComposition alone(const BiomeSpec& spec, const BiomeOptions& options, int part);

 private:
  struct Land;
  std::unique_ptr<Land> land_;
  int at_ = 0, total_ = 0;
};
BiomeComposition compose_biome(const BiomeSpec& spec, const BiomeOptions& options = {});
/** Same id and options, same pointer, while anyone holds it. An options' treeHeight is a function: such a composition isn't shared. */
std::shared_ptr<const BiomeComposition> shared_biome(std::string_view id, const BiomeOptions& options = {});
Bytes save_biome(const BiomeComposition& composition);
/** A saved composition; a treeHeight is spent by then, its answers being in the plants. */
BiomeComposition load_biome(std::span<const std::uint8_t> bytes);

// ---- the stage

struct BiomeUpdate {
  double time = 0, dt = 0;
  std::optional<double> wind, direction;
  std::optional<std::vector<flora::FloraBody>> bodies;
  std::optional<std::array<double, 3>> view;
};
struct BiomeStats {
  double plants = 0, cards = 0, triangles = 0, draws = 0;
  std::array<int, 3> levels{0, 0, 0};
};
class Biome {
 public:
  explicit Biome(std::shared_ptr<const BiomeComposition> composition);
  const BiomeComposition& composition() const { return *composition_; }
  const std::shared_ptr<lit::Group>& root() const { return root_; }
  flora::FloraMotion& motion() { return *motion_; }
  tiles::TileSurface& surface() { return *surface_; }
  flora::PlantField& plants() { return *plants_; }
  flora::GroundShells* shells() { return shells_.get(); }
  flora::FloraField* cards() { return cards_.get(); }
  flora::VineField* vines() { return vines_.get(); }
  lit::Mesh* water() { return water_.get(); }
  const lit::ShaderPatch& waterPatch() const { return waterPatch_; }
  const std::shared_ptr<lit::LitMaterial>& waterMaterial() const { return waterMaterial_; }
  BiomeStats stats() const;
  double heightAt(double x, double z) const;
  void update(const BiomeUpdate& input);
  void impact(const flora::FloraImpact& blow);

 private:
  std::shared_ptr<const BiomeComposition> composition_;
  std::shared_ptr<lit::Group> root_;
  std::shared_ptr<flora::FloraMotion> motion_;
  std::unique_ptr<tiles::TileSurface> surface_;
  std::unique_ptr<flora::PlantField> plants_;
  std::unique_ptr<flora::GroundShells> shells_;
  std::unique_ptr<flora::FloraField> cards_;
  std::unique_ptr<flora::VineField> vines_;
  std::shared_ptr<lit::Mesh> water_;
  std::shared_ptr<lit::LitMaterial> waterMaterial_;
  lit::ShaderPatch waterPatch_;
};

// ---- plots

/** soil, sand, stone, gem, ice, fire or unreal, for what a planter is made of. */
std::optional<std::string> planter_soil(std::string_view material);
struct BiomePlotOptions {
  flora::Bounds bounds{0, 0, 0, 0};
  std::function<bool(double, double)> inside;
  double height = 0;
  std::string soil = "soil";
  double scale = 0.5, thick = 3, seed = 1;
  std::optional<double> detail;
};
/** The plants a plot grows, plain. */
std::vector<flora::PlantPlacement> plot_plants(const BiomeSpec& spec, const BiomePlotOptions& options);
class BiomePlot {
 public:
  BiomePlot(const BiomeSpec& spec, const BiomePlotOptions& options);
  const std::shared_ptr<lit::Group>& root() const { return plants_->root(); }
  flora::FloraMotion& motion() { return *motion_; }
  flora::PlantField& plants() { return *plants_; }
  BiomeStats stats() const;
  void update(const BiomeUpdate& input);

 private:
  double wind_;
  std::shared_ptr<flora::FloraMotion> motion_;
  double count_ = 0;
  std::unique_ptr<flora::PlantField> plants_;
};

}  // namespace keel::biome
