#include "keel/generate/sources.hpp"

#include <algorithm>
#include <cmath>

#include "keel/elevation.hpp"
#include "keel/flora.hpp"
#include "keel/generate/error.hpp"
#include "keel/lit_geometry.hpp"

namespace keel::generate {
namespace {

double detail_of(const Request& r) {
  const std::string level = r.level();
  if (level.empty() || level == "full") return r.number("detail");
  if (level == "mid") return r.number("detail") * 0.5;
  if (level == "low") return r.number("detail") * 0.25;
  fail("GEN202", path_text(r.path) + ": plants have levels full, mid and low");
}

/** The part a path names: its index in the whole, or -1 for the whole plant. */
int part_of(const Request& r, const flora::PlantShape& shape) {
  for (const Segment& s : r.path.segments) {
    if (s.name != "tube" && s.name != "leaf" && s.name != "lump") continue;
    int nth = 0;
    const int wanted = std::stoi(s.index.empty() ? "0" : s.index);
    for (std::size_t i = 0; i < shape.parts.size(); i += 1) {
      if (shape.parts[i].kind != s.name) continue;
      if (nth == wanted) return static_cast<int>(i);
      nth += 1;
    }
    fail("GEN202", path_text(r.path));
  }
  return -1;
}

Bytes plant_bytes(const Request& r) {
  if (r.has_segment("shader")) {
    const std::string_view text = flora::flora_motion_head();
    return Bytes(text.begin(), text.end());
  }
  const std::string kind = r.arg("type");
  if (flora::find_plant(kind) == nullptr) fail("GEN202", "no plant type " + kind);
  const double seed = r.number("seed"), detail = detail_of(r);
  const flora::PlantShape shape = flora::plant_shape(kind, seed, detail);
  const int part = part_of(r, shape);
  if (part < 0) return flora::save_plant(shape);
  return lit::save_geometry(*flora::plant_part(kind, seed, detail, part));
}

flora::AtlasOptions atlas_options(const Request& r) {
  flora::AtlasOptions o;
  o.seed = r.number("seed");
  o.variants = r.number("variants");
  const double width = r.number("size");
  o.cell = {width, std::floor(width * 1.5)};
  return o;
}

class AtlasTask final : public Task {
 public:
  explicit AtlasTask(flora::AtlasOptions o) : steps_(std::move(o)) {}
  bool step() override { return steps_.step(); }
  double progress() const override { return steps_.progress(); }
  Bytes finish() override { return flora::save_foliage_atlas(steps_.finish()); }

 private:
  flora::FoliageAtlasSteps steps_;
};

std::unique_ptr<Task> foliage_task(const Request& r) {
  flora::AtlasOptions o = atlas_options(r);
  for (const Segment& s : r.path.segments) {
    const std::vector<std::string>& kinds = flora::flora_kinds();
    const auto it = std::find(kinds.begin(), kinds.end(), s.name);
    if (it == kinds.end()) continue;
    const int k = static_cast<int>(it - kinds.begin()), variant = s.index.empty() ? 0 : std::stoi(s.index);
    return once([o, k, variant] { return flora::paint_sprite(o, k, variant); });
  }
  return std::make_unique<AtlasTask>(std::move(o));
}

class HillsTask final : public Task {
 public:
  explicit HillsTask(const Request& r) : grid_(create_grid(r.number("x"), r.number("z"), r.number("cell"), static_cast<int>(r.number("w")), static_cast<int>(r.number("h")))), options_(), seed_(seed_int(r.arg("seed"))) {
    options_.amplitude = r.number("amplitude");
    options_.scale = r.number("scale");
    options_.octaves = static_cast<int>(r.number("octaves"));
    steps_.emplace(grid_, seed_, options_, 1024);
  }
  bool step() override { return steps_->step(); }
  double progress() const override { return steps_->progress(); }
  Bytes finish() override { return save_grid(grid_); }

 private:
  HeightGrid grid_;
  HillOptions options_;
  int seed_;
  std::optional<HillSteps> steps_;
};

}  // namespace

void add_flora_sources(Engine& engine) {
  Source plant;
  plant.defaults = {{"detail", "1"}};
  plant.identity = {"type", "seed"};
  plant.types = flora::plant_kinds();
  plant.start = [](const Request& r) { return once([r] { return plant_bytes(r); }); };
  engine.add("plant", std::move(plant));
  Source foliage;
  foliage.defaults = {{"seed", "1"}, {"variants", "4"}, {"size", "16"}};
  foliage.identity = {"seed"};
  foliage.start = foliage_task;
  engine.add("foliage", std::move(foliage));
}

void add_elevation_sources(Engine& engine) {
  Source hills;
  hills.defaults = {{"x", "0"}, {"z", "0"}, {"cell", "2"}, {"w", "64"}, {"h", "64"}, {"amplitude", "12"}, {"scale", "300"}, {"octaves", "4"}};
  hills.identity = {"seed"};
  hills.start = [](const Request& r) -> std::unique_ptr<Task> { return std::make_unique<HillsTask>(r); };
  engine.add("hills", std::move(hills));
}

}  // namespace keel::generate
