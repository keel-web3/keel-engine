// Earth's biomes as data: packages/biome/src/biomes.ts.
#include <limits>
#include <cmath>
#include <map>
#include <stdexcept>

#include "keel/biome.hpp"
#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/js_math.hpp"

namespace keel::biome {
namespace {

struct Catalogue {
  std::vector<BiomeSpec> specs;
  Names ids;
};

#include "biomes.inc"

Catalogue& catalogue() {
  static Catalogue* all = [] {
    auto* c = new Catalogue;
    std::vector<BiomeSpec>& out = c->specs;
    biome_0(out); biome_1(out); biome_2(out); biome_3(out); biome_4(out); biome_5(out); biome_6(out); biome_7(out); biome_8(out); biome_9(out); biome_10(out); biome_11(out); biome_12(out); biome_13(out); biome_14(out); biome_15(out); biome_16(out); biome_17(out); biome_18(out); biome_19(out); biome_20(out); biome_21(out); biome_22(out); biome_23(out); biome_24(out); biome_25(out); biome_26(out); biome_27(out); biome_28(out); biome_29(out);
    for (const BiomeSpec& b : out) c->ids.push_back(b.id);
    return c;
  }();
  return *all;
}

}  // namespace

const Names& biome_ids() { return catalogue().ids; }

const BiomeSpec& biome_spec(std::string_view id) {
  for (const BiomeSpec& b : catalogue().specs)
    if (b.id == id) return b;
  throw std::runtime_error("Unknown biome " + std::string(id) + ".");
}

void define_biome(BiomeSpec spec) {
  for (BiomeSpec& b : catalogue().specs)
    if (b.id == spec.id) {
      b = std::move(spec);
      return;
    }
  catalogue().specs.push_back(std::move(spec));
}

const BiomeSpec& biome_for_climate(double temperature, double rain) {
  const BiomeSpec* best = nullptr;
  double gap = std::numeric_limits<double>::infinity();
  for (const BiomeSpec& b : catalogue().specs) {
    const double d = dhypot((b.temperature - temperature) / 30, (jsmath::log(b.rain) - jsmath::log(js::max(1, rain))) / 2);
    if (d < gap) {
      gap = d;
      best = &b;
    }
  }
  return *best;
}

}  // namespace keel::biome
