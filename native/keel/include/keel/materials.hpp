// Surface materials as pixel-art atlases: packages/materials. Two sources, one atlas: a family painted from a seed, or an exemplar
// distilled from an exact sheet and recombined by its recipes. Plain RGBA bytes, no GPU; every texture here is `exact`. A family is
// a part and a cell one of its pieces: material_parts names them, numeric ids stay underneath, and a family generates alone with
// the same bytes it has in the atlas.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keel::materials {

using Bytes = std::vector<std::uint8_t>;
using Rand = std::function<double()>;

/** RGBA bytes, row-major, top-down. */
struct Raster {
  int width = 0, height = 0;
  Bytes rgba;
};

double luminance(double r, double g, double b);
void check_raster(const Raster& image);
Raster resample_area(const Raster& image, int width, int height);
Raster resample_nearest(const Raster& image, int width, int height);
struct Quantized {
  Bytes palette, indices;
};
Quantized quantize(std::span<const std::uint8_t> rgba, int colours);
Bytes sample_mode(std::span<const std::uint8_t> indices, int width, int height, int to_width, int to_height);
Raster palette_raster(std::span<const std::uint8_t> palette, std::span<const std::uint8_t> indices, int width, int height);

// ---- painted atlases

/** bark, foliage, autumn, blossom, snow. */
const std::vector<std::string>& material_families();
struct MaterialPalette {
  std::vector<std::string> ramp;
  std::optional<std::vector<std::string>> accent;
};
/** A family's own palette; throws on one there isn't. */
const MaterialPalette& material_palette(std::string_view family);

struct MaterialAtlas {
  int width = 0, height = 0;
  Bytes rgba;
  std::vector<std::string> families;
  int columns = 0, blocks = 0, pixels = 0;
  /** The atlas at art resolution. */
  Raster art;
};
struct MaterialAtlasOptions {
  std::vector<std::string> families{"bark", "foliage", "autumn", "snow"};
  int columns = 6, pixels = 16, size = 512;
  double seed = 1;
  std::map<std::string, MaterialPalette> palettes;
  double variance = 0.5;
};
/** paintMaterialField: one family's block as a light field, side x side, row-major. */
std::vector<float> paint_material_field(std::string_view family, int pixels, int columns, const Rand& rand, double variance);
MaterialAtlas paint_procedural_atlas(const MaterialAtlasOptions& options = {});
/** Family `f` of the options' list alone: its block as RGBA at art resolution, the bytes it has in the atlas. */
Raster paint_family(const MaterialAtlasOptions& options, int f);
/** Cell `c` of family `f` alone: the bytes it has in the atlas. */
Raster paint_cell(const MaterialAtlasOptions& options, int f, int c);
/** One family per step. Drained, it's paint_procedural_atlas. */
class MaterialAtlasSteps {
 public:
  explicit MaterialAtlasSteps(MaterialAtlasOptions options);
  bool step();
  double progress() const;
  MaterialAtlas finish();

 private:
  MaterialAtlasOptions options_;
  MaterialAtlas out_;
  int at_ = 0, art_w_ = 0, art_h_ = 0, side_ = 0;
};
struct CellRegion {
  double x = 0, y = 0, w = 0, h = 0;
};
/** materialCell: a family's cell (variants wrap) as a texture region, x and y from the top left in 0..1. */
CellRegion material_cell(const MaterialAtlas& atlas, std::string_view family, double variant = 0);
/** One cell of an atlas at art resolution, cut from its block. */
Raster cell_art(const MaterialAtlas& atlas, std::string_view family, double variant = 0);
/** Same options, same pointer, while anyone holds it. */
std::shared_ptr<const MaterialAtlas> shared_procedural_atlas(const MaterialAtlasOptions& options);
Bytes save_atlas(const MaterialAtlas& atlas);
MaterialAtlas load_atlas(std::span<const std::uint8_t> bytes);

// ---- exemplars

struct ExemplarLayer {
  std::string name;
  bool is_palette = true;
  /** A palette layer: RGBA colours and one index per art pixel. */
  Bytes palette, indices;
  /** A scalar layer: a value per sample, every `scale` art pixels. */
  int scale = 0;
  Bytes values;
};
struct Composite {
  std::string layer, blend;
  std::optional<double> strength;
};
/** One recipe step; `layer` says which and so which fields mean anything. */
struct MaterialLayer {
  std::string layer;
  std::optional<double> band;
  std::optional<std::vector<std::string>> layers;
  double share = 0;
  std::optional<std::string> target;
  std::string painter;
};
struct Finish {
  Bytes palette;
  std::string dither;
  double amount = 0;
  bool clean = false;
};
struct ExemplarFamily {
  std::string name;
  std::vector<ExemplarLayer> layers;
  std::vector<Composite> compose;
  std::vector<MaterialLayer> recipe;
  std::optional<Finish> finish;
};
struct MaterialExemplar {
  int pixels = 0, columns = 0, blocks = 0;
  std::vector<ExemplarFamily> families;
};
inline int samples_per_side(int side, int scale) { return (side + scale - 1) / scale + 1; }
const MaterialLayer& check_layer(const MaterialLayer& layer);
const MaterialExemplar& check_exemplar(const MaterialExemplar& exemplar);
/** "KMX2", a JSON header, each layer's packed bytes: the exemplar's plain form. Key order is the fields' own order here. */
Bytes encode_material_exemplar(const MaterialExemplar& exemplar);
MaterialExemplar decode_material_exemplar(std::span<const std::uint8_t> bytes);

struct ExemplarAtlasOptions {
  std::shared_ptr<const MaterialExemplar> exemplar;
  int size = 512;
  double seed = 1, variance = 0.5;
  bool unfinished = false;
};
Bytes upsample(std::span<const std::uint8_t> values, int samples, int scale, int side);
MaterialAtlas recombine_material_atlas(const ExemplarAtlasOptions& options);
/** Family `f` alone: its block as RGBA at art resolution, the bytes it has in the atlas. */
Raster recombine_family(const ExemplarAtlasOptions& options, int f);
/** One family per step. Drained, it's recombine_material_atlas. */
class ExemplarAtlasSteps {
 public:
  explicit ExemplarAtlasSteps(ExemplarAtlasOptions options);
  bool step();
  double progress() const;
  MaterialAtlas finish();

 private:
  ExemplarAtlasOptions options_;
  Raster art_;
  std::size_t at_ = 0;
  int side_ = 0;
};
std::shared_ptr<const MaterialAtlas> shared_exemplar_atlas(const ExemplarAtlasOptions& options);

// ---- the gauntlet

struct MaterialLayout {
  int blocks = 0, columns = 0, pixels = 0;
  std::vector<std::string> families;
};
struct GauntletLimits {
  double meanCell, palette;
  std::array<double, 2> edge, fine, coarse, spread, cellStd;
};
extern const GauntletLimits kGauntletLimits, kFidelityLimits;
struct FamilyScore {
  std::string name;
  double meanCell = 0, palette = 0, edge = 0, fine = 0, coarse = 0, spread = 0, cellStd = 0;
  std::vector<std::string> failures;
  bool pass = false;
};
struct GauntletScore {
  std::vector<FamilyScore> families;
  bool pass = false;
};
Raster to_art(const Raster& image, const MaterialLayout& layout);
GauntletScore score_material(const Raster& reference, const Raster& candidate, const MaterialLayout& layout, const GauntletLimits& limits = kGauntletLimits);

// ---- the rulebook

struct SheetEvidence {
  bool transparent = false;
  std::optional<double> knee;
  double cellTexels = 0;
};
struct BlockEvidence {
  double staggeredGaps = 0, gaps = 0, rowLightRange = 0, hueSplit = 0, rimContrast = 0, lightStrength = 0;
};
struct PlanFinish {
  std::string dither;
  double amount = 0;
  bool clean = false;
  std::vector<int> colours;
};
struct FamilyPlan {
  bool lightLayer = false;
  int lightScale = 4;
  std::vector<int> albedoColours;
  std::vector<MaterialLayer> recipe;
  std::vector<Composite> compose;
  std::optional<PlanFinish> finish;
};
struct SheetPlan {
  int pixels = 0;
  /** "mean" or "mode". */
  std::string sample;
  std::vector<FamilyPlan> families;
};
/** A rule's words: what it reads, what it decides and why. */
struct RuleText {
  std::string_view id, when, then, why;
};
std::span<const RuleText> sheet_rules();
std::span<const RuleText> block_rules();
struct FiredRules {
  std::string sheet;
  std::vector<std::vector<std::string>> blocks;
};
struct MaterialPlan {
  SheetPlan plan;
  FiredRules fired;
};
MaterialPlan plan_material(const SheetEvidence& sheet, std::span<const BlockEvidence> blocks);

// ---- reading a sheet

struct BlockAnalysis {
  int index = 0, x = 0, y = 0;
  std::string colour;
  std::vector<std::string> looksLike;
  BlockEvidence evidence;
  std::vector<std::string> rules;
};
struct BlockGrid {
  int x = 0, y = 0;
};
struct SheetAnalysis {
  /** material-atlas, sprite-sheet or texture. */
  std::string kind;
  int width = 0, height = 0;
  BlockGrid blocks;
  int columns = 0;
  SheetEvidence evidence;
  std::string rule;
  double texelsPerArtPixel = 0;
  int colours = 0;
  std::vector<BlockAnalysis> blockAnalyses;
  SheetPlan plan;
};
struct AnalyzeOptions {
  std::optional<BlockGrid> blocks;
  std::optional<int> columns;
};
SheetAnalysis analyze_material_sheet(const Raster& image, const AnalyzeOptions& options = {});
struct DistillOptions {
  std::vector<std::string> names;
  BlockGrid blocks;
  int columns = 0;
  SheetPlan plan;
};
struct Distilled {
  std::shared_ptr<const MaterialExemplar> exemplar;
  GauntletScore fidelity, finished;
};
Distilled distill_material(const Raster& image, const DistillOptions& options);

// ---- parts

/** One named piece. id: a family's index, or family * cells + cell for a cell, numeric all the way down. */
struct MaterialPart {
  std::string path, kind;
  int id = 0;
  /** family, or -1 for none; cell, or -1 for a whole family. */
  int family = -1, cell = -1;
};
/** `<family>` and `<family>.cell[n]`, in atlas order. */
std::vector<MaterialPart> material_parts(const MaterialAtlas& atlas);
/** `<family>` and `<family>.<layer>`, in exemplar order, ids within the family for layers. */
std::vector<MaterialPart> exemplar_parts(const MaterialExemplar& exemplar);

}  // namespace keel::materials
