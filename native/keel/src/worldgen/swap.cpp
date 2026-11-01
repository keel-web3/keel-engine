// packages/worldgen/src/swap.ts.
#include <limits>
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kBridge;
using terrain::kWaterNone;

namespace {
constexpr std::array<std::string_view, 4> kPaved{"road", "path", "flagstone", "brick"};
std::vector<int> paved_ids(const TerrainTable& types) {
  std::vector<int> out;
  for (const std::string_view n : kPaved)
    if (types.has(n)) out.push_back(types.id(n));
  return out;
}
bool holds(const std::vector<int>& list, int x) { return std::find(list.begin(), list.end(), x) != list.end(); }
}  // namespace

int ground_type_at(const BiomeTable& table, const TerrainTable& types, int biome, int i, int j, int seed) {
  const BiomeDef& b = table.list()[at(biome)];
  double total = 0;
  for (const BiomeGround& g : b.ground) total += g.weight;
  if (total == 0) total = 1;
  NoiseSpec spec;
  spec.freq = 1.0 / 15;
  spec.octaves = 2;
  const double n = fbm(spec, i, j, wrap(seed, biome * 7));
  const double x = js::max(0, js::min(0.999, (n - 0.5) * 2.2 + 0.5));
  double acc = 0;
  for (const BiomeGround& g : b.ground) {
    acc += g.weight / total;
    if (x < acc) return types.has(g.type) ? types.id(g.type) : types.id("grass");
  }
  if (!b.ground.empty() && types.has(b.ground.back().type)) return types.id(b.ground.back().type);
  return types.id("grass");
}

int reskin(TileLayers& L, const BiomeTable& table, const TerrainTable& types, std::string_view to, const TileTest& where, const ReskinOptions& o) {
  const int b = table.index(to);
  const BiomeDef& def = table.list()[at(b)];
  const int s = seed_of(o.seed, "reskin:ground");
  const std::vector<int> paved = paved_ids(types);
  const std::optional<int> bed = types.has(def.bed.value_or("")) ? std::optional<int>(types.id(*def.bed)) : std::nullopt;
  const std::optional<int> steep = def.steep && types.has(*def.steep) ? std::optional<int>(types.id(*def.steep)) : std::nullopt;
  int n = 0;
  for (int j = 0; j < L.d; ++j)
    for (int i = 0; i < L.w; ++i) {
      const int wi = L.i0 + i, wj = L.j0 + j;
      if (!where(wi, wj)) continue;
      const int k = j * L.w + i;
      if (o.keep_paved && holds(paved, L.type[at(k)])) {
        L.biome[at(k)] = static_cast<std::uint8_t>(b);
        continue;
      }
      const bool underwater = detail::is_wet(L, k);
      int ty = underwater && bed ? *bed : ground_type_at(table, types, b, wi, wj, s);
      if (!underwater && steep) {
        const int h = L.height[at(k)];
        const std::array<int, 4> nb{i > 0 ? L.height[at(k - 1)] : h, i < L.w - 1 ? L.height[at(k + 1)] : h, j > 0 ? L.height[at(k - L.w)] : h, j < L.d - 1 ? L.height[at(k + L.w)] : h};
        for (const int v : nb)
          if (std::abs(v - h) >= 2) {
            ty = *steep;
            break;
          }
      }
      if (L.type[at(k)] != ty || L.biome[at(k)] != b) n += 1;
      L.type[at(k)] = static_cast<std::uint8_t>(ty);
      L.biome[at(k)] = static_cast<std::uint8_t>(b);
    }
  return n;
}

terrain::GroundPalette season_palette_for(const TerrainTable& types, const BiomeTable& table, std::string_view season, const terrain::GroundPaletteOptions& options) {
  const std::vector<terrain::SurfaceBiome> biomes = table.surface_biomes();
  return terrain::season_palette(types, biomes, terrain::season(season), options);
}

std::string foliage_profile(std::string_view biome, std::string_view season) {
  static const std::map<std::string, std::string, std::less<>> kProfileOf{
      {"savanna", "dry"}, {"desert", "desert"}, {"badlands", "dry"}, {"jungle", "tropical"}, {"alien", "alien"}, {"dark-forest", "fungal"}, {"swamp", "fungal"},
      {"volcanic", "ash"}, {"corruption", "ash"}, {"tundra", "ice"}, {"snowy-peaks", "ice"}, {"cold-steppe", "winter"}, {"beach", "tropical"}};
  const auto it = kProfileOf.find(biome);
  if (it != kProfileOf.end()) {
    const std::string& own = it->second;
    return season == "winter" && own != "tropical" && own != "desert" ? (own == "ice" ? "ice" : "winter") : own;
  }
  return season == "spring" || season == "summer" || season == "autumn" || season == "winter" ? std::string(season) : "summer";
}

BiomePainter::BiomePainter(terrain::Terrain& t, std::vector<std::uint8_t>& biome, Biomes table, std::string_view seed)
    : t_(t), biome_(biome), table_(std::move(table)), s_(seed_of(seed, "paint:ground")), f_(seed_of(seed, "paint:spread")), paved_(paved_ids(*t.types)) {}

bool BiomePainter::paintable(int k) const {
  const int W = t_.width;
  return !holds(paved_, t_.type[at(k)]) && !(t_.flags[at(k)] & (kBlocked | kBridge)) && t_.water_depth(k % W, k / W) == 0;
}

std::vector<int> BiomePainter::paint(std::span<const int> tiles, std::string_view name) {
  const int b = table_->index(name), W = t_.width;
  std::set<int> touched;
  const int off = t_.on_change([&touched](const terrain::TerrainChange& c) { touched.insert(c.chunks.begin(), c.chunks.end()); });
  t_.batch([&] {
    for (const int k : tiles) {
      if (k < 0 || k >= t_.width * t_.depth || !paintable(k)) continue;
      const int i = k % W, j = (k - i) / W;
      biome_[at(k)] = static_cast<std::uint8_t>(b);
      t_.set_type(i, j, ground_type_at(*table_, *t_.types, b, i, j, s_));
      touched.insert(t_.chunk_of(i, j));
    }
  });
  t_.off_change(off);
  return std::vector<int>(touched.begin(), touched.end());
}

std::vector<int> BiomePainter::spread(std::string_view name, const SpreadOptions& o) {
  const int b = table_->index(name), W = t_.width, D = t_.depth, size = static_cast<int>(biome_.size());
  const double limit = o.limit.value_or(std::numeric_limits<double>::infinity());
  std::vector<int> taken;
  for (const int k : o.seeds)
    if (k >= 0 && k < size && paintable(k) && biome_[at(k)] != b) {
      taken.push_back(k);
      biome_[at(k)] = static_cast<std::uint8_t>(b);
    }
  std::vector<int> front;
  for (int k = 0; k < size; ++k)
    if (biome_[at(k)] == b) {
      const int i = k % W, j = (k - i) / W;
      if ((i > 0 && biome_[at(k - 1)] != b) || (i < W - 1 && biome_[at(k + 1)] != b) || (j > 0 && biome_[at(k - W)] != b) || (j < D - 1 && biome_[at(k + W)] != b)) front.push_back(k);
    }
  NoiseSpec noise;
  noise.freq = 1.0 / 9;
  noise.octaves = 2;
  for (int step = 0; step < o.steps && static_cast<double>(taken.size()) < limit; ++step) {
    std::vector<int> next;
    for (const int k : front) {
      const int i = k % W, j = (k - i) / W;
      const std::array<std::array<int, 2>, 4> around{{{i + 1, j}, {i - 1, j}, {i, j + 1}, {i, j - 1}}};
      for (const auto& [a, c] : around) {
        if (a < 0 || c < 0 || a >= W || c >= D) continue;
        const int q = c * W + a;
        if (biome_[at(q)] == b || !paintable(q)) continue;
        const double push = o.rate * (0.35 + 1.3 * fbm(noise, a, c, wrap(s_, 17))) * (0.6 + 0.8 * hash2(a, c, wrap(s_, step)));
        if (f_.f() < push) {
          biome_[at(q)] = static_cast<std::uint8_t>(b);
          next.push_back(q);
          taken.push_back(q);
        }
      }
    }
    std::vector<int> kept;
    for (const int k : front)
      if (f_.f() < 0.7) kept.push_back(k);
    next.insert(next.end(), kept.begin(), kept.end());
    front = std::move(next);
  }
  paint(taken, name);
  return taken;
}

int BiomePainter::count(std::string_view name) const {
  const int b = table_->index(name);
  int n = 0;
  for (const std::uint8_t x : biome_)
    if (x == b) n += 1;
  return n;
}

}  // namespace keel::worldgen
