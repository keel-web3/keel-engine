// Earth's biomes as data: packages/biome/src/biomes.ts.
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

Catalogue& catalogue() {
  static Catalogue* all = [] {
    auto* c = new Catalogue;
    std::vector<BiomeSpec>& out = c->specs;
#include "biomes.inc"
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
  double gap = 1.0 / 0.0;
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
