// Foliage: packages/flora. Pixel-art sprites crossed into cards or grown as blades, real 3D plants from a catalogue of recipes, a field
// of damped springs they all bend on, ground shells and climbing vines. A plant, a sprite, one card plane and one blade are parts:
// they generate alone with the bits they have in the whole, instances keep the placement they came from, and a built plant carries
// its part id per vertex in aPlantPart, which nothing in the TS's bits depends on. The shaders run on the GPU, so what they draw is
// live; every table, buffer and patched program text they read is exact.
#pragma once

#include <limits>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/lit_patch.hpp"

namespace keel::flora {

using Bytes = std::vector<std::uint8_t>;
using V3 = std::array<double, 3>;
using Bounds = std::array<double, 4>;

// ---- sprites

/** grass, tall-grass, clover, daisy, tulip, bell, wildflower, fern, sprout, reed, mushroom. */
const std::vector<std::string>& flora_kinds();

struct FloraAtlas {
  int width = 0, height = 0;
  Bytes rgba;
  std::array<int, 2> cell{0, 0};
  int cols = 0, variants = 0;
  std::vector<std::string> kinds;
  /** The first cell of each kind; its variants follow. */
  std::map<std::string, int> first;
};
struct AtlasOptions {
  /** Empty: every kind. */
  std::vector<std::string> kinds;
  double variants = 4;
  std::array<double, 2> cell{16, 24};
  double seed = 1;
};
/** One sprite with nothing else painted: the texels it has in the atlas. `k` is the kind's place in the options' kinds. */
Bytes paint_sprite(const AtlasOptions& options, int k, int variant);
FloraAtlas paint_foliage_atlas(const AtlasOptions& options = {});
/** One sprite a step. Drained, it's paint_foliage_atlas. */
class FoliageAtlasSteps {
 public:
  explicit FoliageAtlasSteps(AtlasOptions options);
  bool step();
  double progress() const;
  FloraAtlas finish();

 private:
  AtlasOptions options_;
  FloraAtlas out_;
  int at_ = 0, total_ = 0;
};
/** Same options, same pointer, while anyone holds it. */
std::shared_ptr<const FloraAtlas> shared_foliage_atlas(const AtlasOptions& options = {});
Bytes save_foliage_atlas(const FloraAtlas& atlas);
FloraAtlas load_foliage_atlas(std::span<const std::uint8_t> bytes);
int sprite_cell(const FloraAtlas& atlas, std::string_view kind, double variant = 0);

// ---- cards and blades

struct CardOptions {
  double aspect = 2.0 / 3.0, tilt = 0.12;
  int rows = 3;
};
struct BladeOptions {
  int blades = 7;
  double width = 0.07, spread = 0.18, bend = 0.3;
  int segments = 3;
  double seed = 1;
};
/** Each vertex's plane or blade is in aCardPart. */
lit::GeometryPtr cross_cards(int planes = 2, const CardOptions& options = {});
lit::GeometryPtr blade_clump(const BladeOptions& options = {});
/** One plane of crossCards, one blade of bladeClump: their vertices as in the whole, indices counted from the part's first vertex. */
lit::GeometryPtr cross_card(int planes, int plane, const CardOptions& options = {});
lit::GeometryPtr clump_blade(const BladeOptions& options, int blade);

// ---- the motion field

struct FloraBody {
  double x = 0, z = 0, radius = 1, strength = 1, vx = 0, vz = 0;
};
struct FloraImpact {
  double x = 0, z = 0, radius = 1, strength = 1;
  std::optional<double> direction;
};
struct FloraMotionSpec {
  Bounds bounds{0, 0, 0, 0};
  double cells = 96, stiffness = 34, damping = 3.2, coupling = 48, recovery = 3.5;
};
class FloraMotion {
 public:
  explicit FloraMotion(const FloraMotionSpec& spec);
  /** uFloraWind, uFloraFrame and uFloraMotion, held in common with every patch over this field. */
  const std::shared_ptr<lit::Uniforms>& uniforms() const { return uniforms_; }
  void setWind(double strength, double direction);
  void setTime(double seconds);
  void setBodies(std::vector<FloraBody> bodies);
  void impact(const FloraImpact& blow);
  void step(double dt);
  std::array<double, 3> at(double x, double z) const;
  const Bytes& bytes() const { return bytes_; }
  Bytes save() const;
  static std::shared_ptr<FloraMotion> load(std::span<const std::uint8_t> bytes);

 private:
  void solve();
  void upload();
  template <class Visit>
  void under(double x, double z, double radius, Visit visit);
  void attach();
  FloraMotionSpec spec_;
  int n_ = 0;
  double fade_ = 0, sx_ = 0, sz_ = 0, carry_ = 0;
  bool awake_ = false;
  std::vector<float> dx_, dz_, vx_, vz_, press_, fx_, fz_;
  Bytes bytes_;
  std::vector<FloraBody> bodies_;
  std::shared_ptr<lit::Uniforms> uniforms_;
  std::shared_ptr<lit::DataTexture> texture_;
};

// ---- scatter

struct ScatterPoint {
  double x = 0, z = 0, roll = 0, roll2 = 0;
};
struct ScatterSpec {
  Bounds bounds{0, 0, 0, 0};
  double spacing = 1, seed = 1, jitter = 0.9;
  std::function<double(double, double)> density;
  double limit = std::numeric_limits<double>::infinity();
};
double hash3(double a, double b, double c);
std::vector<ScatterPoint> scatter(const ScatterSpec& spec);
/** A row of the grid a step. Drained, it's scatter. */
class ScatterSteps {
 public:
  explicit ScatterSteps(ScatterSpec spec);
  bool step();
  double progress() const;
  std::vector<ScatterPoint> finish();

 private:
  ScatterSpec spec_;
  double cols_ = 0, rows_ = 0;
  int j_ = 0;
  std::vector<ScatterPoint> out_;
};
Bytes save_scatter(std::span<const ScatterPoint> points);
std::vector<ScatterPoint> load_scatter(std::span<const std::uint8_t> bytes);
/** Picks a key by weight with a 0..1 roll; weights need not sum to 1. */
std::optional<std::string> pick_weighted(std::span<const std::pair<std::string, double>> weights, double roll);

// ---- plant shapes

inline constexpr int kRoleLeaf = 0, kRoleOwn = 1, kRoleBloom = 2;
V3 v3_add(const V3& a, const V3& b);
V3 v3_mul(const V3& a, double k);
V3 v3_cross(const V3& a, const V3& b);
V3 v3_unit(const V3& a);

const std::vector<double>& leaf_oval();
const std::vector<double>& leaf_blade();
const std::vector<double>& leaf_round();
const std::vector<double>& leaf_needle();

struct PartStyle {
  int role = kRoleLeaf;
  std::optional<std::string> tone;
  double shade = 1, phase = 0, flutter = 0;
  std::optional<double> along;
  // leaves
  const std::vector<double>* outline = nullptr;
  double fold = 0.25, droop = 0;
  // lumps
  bool facets = false;
};

/** One tube, leaf or lump of a built plant: the vertices and indices it took. */
struct PlantPart {
  int id = 0;
  /** tube, leaf or lump. */
  std::string kind;
  int role = 0, firstVertex = 0, vertices = 0, firstIndex = 0, indices = 0;
};
/** A plant's parts by name, `<kind>[n]` in the order the recipe made them. Names only: the id is the number under it. */
std::string plant_part_name(const PlantPart& part, int nth);

struct FinishOptions {
  double give = 1.5;
  bool hang = false;
  double round = 0;
  bool keepScale = false;
};

class PlantBuilder {
 public:
  /** `only` >= 0 replays the whole recipe, every draw of it, keeping just that part's vertices. */
  PlantBuilder(double seed, double detail = 1, int only = -1);
  double random() { return random_(); }
  double detail() const { return detail_; }
  double many(double count) const;
  double between(double low, double high);
  int vertices() const { return counted_; }
  int triangles() const { return static_cast<int>(indexed_ / 3); }
  void tube(const std::vector<V3>& path, double r0, double r1, int sides, const PartStyle& style = {});
  void leaf(const V3& base, const V3& dir, const V3& up, double length, double width, const PartStyle& options = {});
  void lump(const V3& center, const V3& size, double rough, int depth, const PartStyle& style = {});
  lit::GeometryPtr finish(const FinishOptions& options = {});
  const std::vector<PlantPart>& parts() const { return parts_; }

 private:
  void begin(const char* kind, int role);
  int vertex(const V3& p, const V3& n, const PartStyle& style, const std::optional<double>& along);
  void push(int a);
  std::function<double()> random_;
  double detail_;
  int only_, counted_ = 0;
  std::size_t indexed_ = 0;
  double up_ = 1e-6, down_ = 1e-6;
  std::vector<double> position_, normal_, part_, shade_, own_, index_;
  std::vector<std::uint32_t> ids_;
  std::vector<PlantPart> parts_;
  std::string tone_;
  std::array<double, 3> color_{0, 0, 0};
  bool toned_ = false;
};

// ---- the catalogue

using Recipe = std::function<void(PlantBuilder&)>;
struct PlantDef {
  Recipe make;
  std::string group;
  std::optional<double> give, sway, round;
  std::optional<bool> hang, shadow;
};
/** The catalogue's own kinds, as PLANT_KINDS: one define_plant adds is reached by name. */
const std::vector<std::string>& plant_kinds();
const PlantDef& plant_def(std::string_view kind);
/** The kind's def, or null: `PLANTS[kind]`. */
const PlantDef* find_plant(std::string_view kind);
/** Adds a kind, or replaces one, for every field built after. */
void define_plant(const std::string& kind, PlantDef def);

struct PlantShape {
  lit::GeometryPtr geometry;
  std::vector<PlantPart> parts;
};
PlantShape plant_shape(std::string_view kind, double seed = 1, double detail = 1);
/** Same kind, seed and detail, same pointer, while anyone holds it. The one copy of a shape, however many fields draw it. */
std::shared_ptr<const PlantShape> shared_plant(std::string_view kind, double seed = 1, double detail = 1);
/** One part of a plant with nothing else kept; its vertices are the whole's, its indices counted from its own first vertex. */
lit::GeometryPtr plant_part(std::string_view kind, double seed, double detail, int part);
Bytes save_plant(const PlantShape& shape);
PlantShape load_plant(std::span<const std::uint8_t> bytes);

// ---- materials over the motion field

/** A material with its onCompile as data. */
struct PatchedMaterial {
  std::shared_ptr<lit::LitMaterial> material;
  lit::ShaderPatch patch;
};
std::string_view flora_motion_head();
PatchedMaterial plant_material(const FloraMotion& motion, const std::shared_ptr<lit::Uniforms>& grow, bool world, lit::Uniforms extra = {});

// ---- plant fields

struct PlantPlacement {
  double x = 0, y = 0, z = 0;
  std::string kind;
  double variant = 0, size = 1, wide = 1, yaw = 0, tilt = 0;
  lit::Color tint;
  std::optional<lit::Color> bloom;
};
struct PlantFieldSpec {
  std::shared_ptr<FloraMotion> motion;
  double variants = 2, detail = 1, reach = 1, seed = 1;
  bool shadows = true;
};
/** One level of one stand, built once something needs it. */
struct PlantLevel {
  std::shared_ptr<lit::Instances> mesh;
  std::shared_ptr<lit::InstanceAttribute> tint, bloom, life, band;
  double triangles = 0;
  std::shared_ptr<const PlantShape> shape;
  /** Per instance now drawn, the placement it came from. */
  std::vector<std::uint32_t> ids;
};
/** One placement's instance data with no field round it: what the whole writes for it. */
struct PlantInstance {
  std::array<float, 16> matrix;
  std::array<float, 3> tint, bloom;
  std::array<float, 2> life;
  std::array<float, 3> edges;
};
PlantInstance plant_instance(const PlantPlacement& p, const PlantDef& def, double reach);

class PlantField {
 public:
  PlantField(PlantFieldSpec spec, std::vector<PlantPlacement> placements);
  const std::shared_ptr<lit::Group>& root() const { return root_; }
  double triangles() const { return triangles_; }
  const std::vector<std::shared_ptr<lit::Instances>>& meshes() const { return meshes_; }
  std::array<int, 3> levels() const { return counts_; }
  void setView(double x, double y, double z);
  void setGrow(double amount);
  const lit::ShaderPatch& patch() const { return look_.patch; }
  const std::shared_ptr<lit::LitMaterial>& material() const { return look_.material; }
  /** Levels in build order, meshes()'s order. */
  const std::vector<const PlantLevel*>& built() const { return built_; }
  /** What a view at this point will draw that isn't built yet: stand and level, in the order setView would build them. */
  std::vector<std::array<int, 2>> needed(double x, double y, double z) const;
  /** Builds that one piece now, so the frame that needs it costs nothing. */
  void prepare(int stand, int level);
  /** The field's plain data; the motion is saved on its own and passed again. */
  Bytes save() const;
  static std::unique_ptr<PlantField> load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion);

 private:
  struct Stand {
    std::string kind;
    double variant = 0;
    std::vector<std::uint32_t> list;
    std::vector<float> matrices, tint, bloom, life, edges;
    std::array<std::unique_ptr<PlantLevel>, 3> levels;
  };
  PlantLevel& level(Stand& stand, int l);
  void place(double x, double y, double z);
  PlantFieldSpec spec_;
  std::vector<PlantPlacement> placements_;
  std::shared_ptr<lit::Uniforms> grow_;
  PatchedMaterial look_;
  std::vector<Stand> stands_;
  std::shared_ptr<lit::Group> root_;
  std::vector<std::shared_ptr<lit::Instances>> meshes_;
  std::vector<const PlantLevel*> built_;
  std::array<int, 3> counts_{0, 0, 0};
  double triangles_ = 0;
  std::optional<std::array<double, 3>> at_;
};

// ---- flora fields

inline constexpr int kMaxPushers = 4;
struct FloraPlacement {
  double x = 0, y = 0, z = 0;
  std::string kind;
  double variant = 0, scale = 0.4, yaw = 0;
  lit::Color tint;
  std::optional<lit::Color> bloom;
  std::array<double, 3> ground{0, 1, 0};
};
struct Pusher {
  double x = 0, z = 0, radius = 1, strength = 1;
};
struct FloraFieldSpec {
  std::shared_ptr<const FloraAtlas> atlas;
  /** cards, blades or both. */
  std::string style = "cards";
  int planes = 2;
  /** ground, volume or card. */
  std::string normals = "ground";
  double lodNear = 6, lodBand = 1.5, thinFrom = 0, thinTo = 0, thinKeep = 1;
  lit::Color accent{std::string_view("#f2c945")};
  double rootShade = 0.35, rootHeight = 0.35;
  std::optional<double> capacity;
  bool castShadow = false;
  double seed = 1;
  std::shared_ptr<FloraMotion> motion;
};
/** One of the field's meshes: cards or blades. */
struct FloraMesh {
  std::shared_ptr<lit::Instances> mesh;
  std::shared_ptr<lit::InstanceAttribute> flora, tint, bloom, ground;
  std::shared_ptr<lit::LitMaterial> material;
  lit::ShaderPatch patch;
};
class FloraField {
 public:
  FloraField(FloraFieldSpec spec, std::vector<FloraPlacement> placements);
  const std::shared_ptr<lit::Group>& root() const { return root_; }
  const FloraMesh* cards() const { return cards_.get(); }
  const FloraMesh* blades() const { return blades_.get(); }
  void setWind(double strength, double direction);
  void setTime(double seconds);
  void setPushers(std::span<const Pusher> pushers);
  void setGrow(double amount);
  void update(std::vector<FloraPlacement> placements);
  /** The instance a placement is: placement i is instance i of each mesh, while i is under the capacity. */
  int capacity() const { return capacity_; }
  /** Plain data: spec, placements, pushers, wind and grow. The atlas and motion are saved on their own and passed again. */
  Bytes save() const;
  static std::unique_ptr<FloraField> load(std::span<const std::uint8_t> bytes, std::shared_ptr<const FloraAtlas> atlas, std::shared_ptr<FloraMotion> motion);

 private:
  std::unique_ptr<FloraMesh> build(lit::GeometryPtr geometry, bool sprite, int mode);
  void write();
  lit::Uniform& shared(std::string_view name);
  FloraFieldSpec spec_;
  std::vector<FloraPlacement> placements_;
  int capacity_ = 1;
  std::shared_ptr<lit::Uniforms> shared_, wind_;
  std::shared_ptr<lit::DataTexture> texture_;
  std::shared_ptr<lit::Group> root_;
  std::unique_ptr<FloraMesh> cards_, blades_;
  double grow_ = 1;
};

// ---- ground shells

inline constexpr int kMaxShellMaterials = 8;
/** none, fuzz, moss, pebbles, cracks, ripples, mounds, strata, litter. */
const std::vector<std::string>& shell_kinds();
struct ShellLook {
  std::string kind = "none";
  double scale = 30, height = 1, give = 0.6;
  lit::Color low, high;
};
struct GroundShellSpec {
  lit::GeometryPtr geometry;
  std::shared_ptr<FloraMotion> motion;
  Bytes cells;
  int width = 0, depth = 0;
  double cell = 1;
  std::array<double, 2> origin{0, 0};
  std::vector<std::optional<ShellLook>> looks;
  int layers = 12;
  double height = 0.14, texels = 24, far_ = 40;
};
class GroundShells {
 public:
  explicit GroundShells(GroundShellSpec spec);
  const std::shared_ptr<lit::Instances>& mesh() const { return mesh_; }
  const lit::ShaderPatch& patch() const { return patch_; }
  Bytes save() const;
  static std::unique_ptr<GroundShells> load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion);

 private:
  GroundShellSpec spec_;
  std::shared_ptr<lit::Instances> mesh_;
  std::shared_ptr<lit::LitMaterial> material_;
  lit::ShaderPatch patch_;
};

// ---- vines

/** Signed distance to a surface: positive outside. */
using Surface = std::function<double(double, double, double)>;
struct CrawlOptions {
  V3 start{0, 0, 0}, toward{0, 1, 0};
  int steps = 40;
  double step = 0.08, wander = 0.45, gap = 0.015, seed = 1;
};
std::vector<V3> crawl(const Surface& surface, const CrawlOptions& options);

struct VineSpec {
  double far_ = 22;
  std::shared_ptr<FloraMotion> motion;
  std::vector<std::vector<V3>> paths;
  lit::Color tint;
  std::optional<lit::Color> bloom;
  std::string stem = "#5c5a34";
  double leaves = 1.4;
  std::array<double, 2> leaf{0.07, 0.06};
  double blooms = 0, tendrils = 0.06, seed = 1;
};
/** One part of a vine field, as plant_part; the whole's bend is applied to it. */
lit::GeometryPtr vine_part(const VineSpec& spec, int part);
class VineField {
 public:
  explicit VineField(VineSpec spec);
  const std::shared_ptr<lit::Group>& root() const { return root_; }
  const std::shared_ptr<lit::Mesh>& mesh() const { return mesh_; }
  const std::vector<PlantPart>& parts() const { return parts_; }
  const lit::ShaderPatch& patch() const { return look_.patch; }
  void setReach(double amount);
  Bytes save() const;
  static std::unique_ptr<VineField> load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion);

 private:
  VineSpec spec_;
  double reach_ = 2;
  std::vector<PlantPart> parts_;
  std::shared_ptr<lit::Uniforms> grow_;
  PatchedMaterial look_;
  std::shared_ptr<lit::Mesh> mesh_;
  std::shared_ptr<lit::Group> root_;
};

}  // namespace keel::flora
