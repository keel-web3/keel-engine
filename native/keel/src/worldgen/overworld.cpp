// packages/worldgen/src/overworld.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/worldgen_overworld.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using detail::clamp;
using terrain::kRamp;
using terrain::kRiver;
using terrain::kWaterNone;

namespace {

double lerp(double a, double b, double t) { return a + (b - a) * t; }
double smooth_(double a, double b, double v) {
  const double t = clamp((v - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
}
double spread(double v, double k = 1.8) { return clamp((v - 0.5) * 2 * k, -1, 1); }
NoiseSpec noise(double freq, int octaves, std::optional<NoiseWarp> warp = std::nullopt) {
  NoiseSpec n;
  n.freq = freq;
  n.octaves = octaves;
  n.warp = warp;
  return n;
}
NoiseWarp warp_of(double freq, double amp) {
  NoiseWarp w;
  w.freq = freq;
  w.amp = amp;
  return w;
}
int S(const std::string& seed, const char* label) { return seed_of(seed, std::string("overworld:") + label); }

}  // namespace

OverworldParams overworld_params_of(const Value& v) {
  OverworldParams p;
  const auto number = [&v](std::string_view key, double& to) {
    if (const Value* x = v.find(key); x && !x->is_null()) to = x->as_number();
  };
  const auto flag = [&v](std::string_view key, bool& to) {
    if (const Value* x = v.find(key); x && !x->is_null()) to = x->as_bool();
  };
  number("scale", p.scale);
  number("land", p.land);
  number("relief", p.relief);
  number("rivers", p.rivers);
  number("lakes", p.lakes);
  flag("structures", p.structures);
  flag("caves", p.caves);
  flag("ores", p.ores);
  flag("ramps", p.ramps);
  if (const Value* x = v.find("biomes"); x && !x->is_null()) p.biomes = detail::strings_of(*x);
  if (const Value* x = v.find("only"); x && !x->is_null()) p.only = x->as_string();
  return p;
}

Value to_json(const OverworldParams& p) {
  Value v(json::Object{});
  v.set("scale", p.scale);
  v.set("land", p.land);
  v.set("relief", p.relief);
  v.set("rivers", p.rivers);
  v.set("lakes", p.lakes);
  v.set("structures", p.structures);
  v.set("caves", p.caves);
  v.set("ores", p.ores);
  v.set("ramps", p.ramps);
  v.set("biomes", p.biomes ? detail::strings_json(*p.biomes) : Value());
  v.set("only", p.only ? Value(*p.only) : Value());
  return v;
}

Overworld::Overworld(std::string seed, OverworldOptions o)
    : seed_(std::move(seed)),
      table_(o.table ? o.table : default_biome_table()),
      types_(o.types ? o.types : terrain::default_terrain_table()),
      P_(o.params),
      defs_(o.structures ? *o.structures : structures()),
      cont_(S(seed_, "continent"), noise(1 / (560 * P_.scale), 4, warp_of(1 / (320 * P_.scale), 110 * P_.scale))),
      temp_(S(seed_, "temperature"), noise(1 / (720 * P_.scale), 3, warp_of(1 / (380 * P_.scale), 120 * P_.scale))),
      hum_(S(seed_, "humidity"), noise(1 / (460 * P_.scale), 3, warp_of(1 / (260 * P_.scale), 90 * P_.scale))),
      ero_(S(seed_, "erosion"), noise(1 / (300 * P_.scale), 3)),
      weird_(S(seed_, "weirdness"), noise(1 / (260 * P_.scale), 2, warp_of(1 / (150 * P_.scale), 40 * P_.scale))),
      river_f_(S(seed_, "river"), noise(1 / (210 * P_.scale), 2, warp_of(1 / (110 * P_.scale), 46 * P_.scale))),
      detail_(S(seed_, "detail")),
      river_s_(S(seed_, "river")),
      ground_(S(seed_, "ground")),
      lake_s_(S(seed_, "lake")),
      ore_s_(S(seed_, "ore")),
      cave_s_(S(seed_, "cave")),
      ramp_s_(S(seed_, "ramp")) {
  const bool only = P_.only && !P_.only->empty();
  allowed_ = only ? table_->allowed_for(std::vector<std::string>{*P_.only}) : table_->allowed_for(P_.biomes);
  for (const BiomeDef& b : table_->list()) {
    double total = 0;
    for (const BiomeGround& g : b.ground) total += g.weight;
    if (total == 0) total = 1;
    double acc = 0;
    std::vector<std::pair<int, double>> list;
    for (const BiomeGround& g : b.ground) {
      acc += g.weight / total;
      list.emplace_back(id(g.type), acc);
    }
    ground_of_.push_back(std::move(list));
    bed_of_.push_back(id(b.bed ? *b.bed : !b.ground.empty() ? b.ground[0].type : "sand"));
    steep_of_.push_back(b.steep ? id(*b.steep) : -1);
  }
  snow_ = id("snow");
  river_b_ = table_->of_kind("river", 0, allowed());
  lake_size_ = static_cast<int>(js_round(84 * P_.scale));
}

int Overworld::id(std::string_view name) const { return types_->has(name) ? types_->id(name) : types_->id("grass"); }

int Overworld::kind_in(std::string_view kind, double t) const {
  const int b = table_->of_kind(kind, t, allowed());
  return allowed() && !allowed()->has(b) ? -1 : b;
}
int Overworld::beach_for(double t) const {
  const int b = kind_in(t < -0.45 ? "shore" : "beach", t);
  if (b >= 0) return b;
  const int other = kind_in(t < -0.45 ? "beach" : "shore", t);
  return other >= 0 ? other : table_->of_kind("beach", t, allowed());
}
int Overworld::shore_for(double t) const {
  const int b = kind_in("shore", t);
  return b >= 0 ? b : beach_for(t);
}

Climate Overworld::climate_at(double i, double j) const {
  return {spread(temp_(i, j)), spread(hum_(i, j)), spread(cont_(i, j), 1.6) + P_.land, spread(ero_(i, j)), spread(weird_(i, j), 2)};
}

Overworld::Raw Overworld::raw_height(double i, double j, const Climate& c) const {
  const double C = c.continentalness;
  const Nearest near = table_->nearest(c, std::nullopt, allowed());
  const BiomeDef& b1 = table_->list()[at(near.first)];
  const BiomeDef& b2 = table_->list()[at(near.second)];
  const double w = 0.5 + 0.5 * near.edge;
  const double amp = lerp(b2.relief_amp.value_or(1), b1.relief_amp.value_or(1), w), base = lerp(b2.relief_base.value_or(0), b1.relief_base.value_or(0), w), mtn = lerp(b2.relief_mountains.value_or(1), b1.relief_mountains.value_or(1), w);
  double h;
  if (C < -0.38) h = -5 + ((C + 1) / 0.62) * 3;
  else if (C < -0.14) h = lerp(-2, -0.4, (C + 0.38) / 0.24);
  else if (C < 0.02) h = lerp(-0.4, 1.3, (C + 0.14) / 0.16);
  else h = 1.3 + C * 2.2;
  const double inland = smooth_(0.0, 0.3, C);
  const double pv = 1 - std::fabs(3 * std::fabs(c.weirdness) - 2);
  const double e = (c.erosion + 1) / 2;
  const double m = dpow(js::max(0, pv * 0.5 + 0.5), 1.4) * jsmath::pow(1 - e, 2) * 10 * P_.relief * mtn * inland;
  NoiseSpec hills = noise(1.0 / 120, 3);
  hills.gain = 0.45;
  const double hill = (fbm(hills, i, j, detail_) - 0.5) * 2.5 * amp * (0.35 + 0.65 * (1 - e));
  const double land_mask = C > -0.14 ? smooth_(-0.14, 0.06, C) : 0;
  const double shape = h;
  h += (m + hill) * land_mask + base * inland;
  const double rb = b1.rivers.value_or(1);
  const double width = 0.02 * P_.rivers * rb * (0.7 + 0.6 * (c.humidity + 1) / 2) * dpow(P_.scale, -0.3);
  double dv = 99, bank = 0;
  if (width > 0 && C > -0.12) {
    dv = std::fabs(river_f_(i, j) - 0.5) / width;
    bank = js::max(1, std::floor(shape + m * 0.3 * land_mask + base * inland) + 1);
    if (dv < 5 && h > bank) h = lerp(bank + 0.35, h, smooth_(1.1, 5, dv));
  }
  return {h, near, dv, bank};
}

std::optional<Overworld::Lake> Overworld::lake_of(double a, double b) const {
  const std::int32_t key = detail::to_int32(a * 73856093) ^ detail::to_int32(b * 19349663);
  const auto it = lake_cache_.find(key);
  if (it != lake_cache_.end()) return it->second;
  std::optional<Lake> out;
  const double LAKE = lake_size_;
  const double ci = std::floor((a + 0.2 + hash2(a, b, wrap(lake_s_, 1)) * 0.6) * LAKE), cj = std::floor((b + 0.2 + hash2(a, b, wrap(lake_s_, 2)) * 0.6) * LAKE);
  const Climate c = climate_at(ci, cj);
  const Raw hc = raw_height(ci, cj, c);
  const int bi = table_->nearest(c, std::floor(hc.h), allowed()).first;
  const double chance = 0.4 * P_.lakes * table_->list()[at(bi)].lakes.value_or(1) * (0.5 + 0.5 * (c.humidity + 1) / 2);
  if (hash2(a, b, wrap(lake_s_, 3)) < chance && hc.h >= 1.5 && hc.h < 7) {
    const double r = 5 + hash2(a, b, wrap(lake_s_, 4)) * 8;
    double level = std::numeric_limits<double>::infinity();
    for (int q = 0; q < 14; ++q) {
      const double ang = (static_cast<double>(q) / 14) * kPi * 2;
      const double x = js_round(ci + dcos(ang) * r * 1.15), z = js_round(cj + dsin(ang) * r * 1.15);
      level = js::min(level, std::floor(raw_height(x, z, climate_at(x, z)).h));
    }
    if (level >= 1) out = Lake{ci, cj, r, level};
  }
  if (lake_cache_.size() > 4096) lake_cache_.clear();
  lake_cache_[key] = out;
  return out;
}

std::optional<Overworld::LakeHit> Overworld::lake_at(double i, double j) const {
  const double LAKE = lake_size_;
  const double a0 = std::floor(i / LAKE), b0 = std::floor(j / LAKE);
  const NoiseSpec wobble = noise(1.0 / 9, 2);
  for (double b = b0 - 1; b <= b0 + 1; b += 1)
    for (double a = a0 - 1; a <= a0 + 1; a += 1) {
      const std::optional<Lake> L = lake_of(a, b);
      if (!L) continue;
      const double dx = i - L->ci, dz = j - L->cj;
      const double wob = 0.72 + 0.56 * fbm(wobble, i, j, wrap(lake_s_, 5));
      const double q = dhypot(dx, dz) / (L->r * wob);
      if (q < 1) return LakeHit{L->level, q < 0.5 ? 2 : 1};
    }
  return std::nullopt;
}

Column Overworld::column(double i, double j) const {
  const BiomeTable& table = *table_;
  const Climate c = climate_at(i, j);
  const Raw R = raw_height(i, j, c);
  int height = static_cast<int>(std::floor(R.h));
  int water = kWaterNone;
  const double lapse = js::max(0, height - 3) * 0.07;
  Climate cl = c;
  cl.temperature = c.temperature - lapse;
  int biome;
  double edge = R.near.edge;
  int river = 0;
  if (height < kSeaLevel) {
    biome = table.of_kind("ocean", cl.temperature, allowed());
    water = kSeaLevel;
    edge = 1;
  } else {
    const bool only = P_.only && !P_.only->empty();
    const Nearest nb = only ? Nearest{table.index(*P_.only), table.index(*P_.only), 1} : table.nearest(cl, height, allowed());
    biome = nb.first;
    edge = nb.edge;
    if (c.continentalness < 0.04 && height <= 1) {
      biome = c.erosion < -0.55 ? shore_for(cl.temperature) : beach_for(cl.temperature);
      height = std::min(height, 0);
      edge = 1;
    }
    if (R.dv < 2 && height < 9) river = R.dv < 1 ? (R.dv < 0.42 ? 3 : 2) : 1;
    const std::optional<LakeHit> lake = P_.lakes > 0 ? lake_at(i, j) : std::nullopt;
    if (lake && height <= lake->level + 1) {
      water = static_cast<int>(lake->level);
      height = std::min(height, static_cast<int>(lake->level) - lake->depth);
      river = 0;
    } else if (river >= 2) {
      const int w = static_cast<int>(js::max(kSeaLevel, height >= R.bank - 1 && height <= R.bank + 1 ? R.bank - 1 : height - 1));
      water = w;
      height = w - (river == 3 ? 2 : 1);
      if (river_b_ >= 0) biome = river_b_;
    }
  }
  const BiomeDef& bd = table.list()[at(biome)];
  int type;
  if (water != kWaterNone && water > height) {
    type = bed_of_[at(biome)];
  } else {
    const auto& g = ground_of_[at(biome)];
    const double n = fbm(noise(1.0 / 15, 2), i, j, wrap(ground_, biome * 7));
    const double x = clamp((n - 0.5) * 2.2 + 0.5, 0, 0.999);
    type = !g.empty() ? g.back().first : id("grass");
    for (const auto& [ty, acc] : g)
      if (x < acc) {
        type = ty;
        break;
      }
    if (river == 1 && river_b_ >= 0) type = hash2(i, j, wrap(river_s_, 9)) < 0.55 ? bed_of_[at(river_b_)] : type;
    const double line = bd.snowline ? *bd.snowline : js_round(10 - cl.temperature * 5);
    if (height >= line) type = snow_;
  }
  return {cl, R.h, height, water, biome, type, river, edge};
}

std::vector<Placed> Overworld::structures_near(int i0, int j0, int i1, int j1) const {
  if (!P_.structures) return {};
  return structures_in(defs_, seed_, i0, j0, i1, j1, [this](double i, double j) { return column(i, j); }, *table_, allowed());
}

std::vector<WorldThing> Overworld::things_in(int i0, int j0, int i1, int j1) const {
  std::vector<WorldThing> out;
  for (const Placed& st : structures_near(i0, j0, i1, j1))
    for (const WorldThing& th : st->things) {
      const double ti = std::floor(th.pos[0] / 2), tj = std::floor(th.pos[2] / 2);
      if (ti >= i0 && tj >= j0 && ti < i1 && tj < j1) out.push_back(th);
    }
  return out;
}

BlockSteps::BlockSteps(const Overworld& world, int i0, int j0, int w, int d) : o_(world), bi0_(i0), bj0_(j0), bw_(w), bd_(d) {
  constexpr int M = 10;
  i0_ = i0 - M;
  j0_ = j0 - M;
  w_ = w + 2 * M;
  d_ = d + 2 * M;
  L_ = create_layers(i0_, j0_, w_, d_, *o_.types_);
}

std::string_view BlockSteps::next() {
  const std::string_view stage = STAGES[at_];
  switch (at_) {
    case 0: columns(); break;
    case 1: smooth(); break;
    case 2: place(); break;
    case 3: steep(); break;
    case 4: ores(); break;
    case 5: ramps(); break;
    case 6: caves(); break;
    default: crop(); break;
  }
  at_ += 1;
  return stage;
}

TileLayers BlockSteps::take() {
  while (!done()) next();
  return std::move(out_);
}

void BlockSteps::columns() {
  for (int j = 0; j < d_; ++j)
    for (int i = 0; i < w_; ++i) {
      const Column c = o_.column(i0_ + i, j0_ + j);
      const std::size_t k = at(j * w_ + i);
      L_.height[k] = static_cast<std::int16_t>(c.height);
      L_.water[k] = static_cast<std::int16_t>(c.water);
      L_.type[k] = static_cast<std::uint8_t>(c.type);
      L_.biome[k] = static_cast<std::uint8_t>(c.biome);
      if (c.river >= 2) L_.flags[k] = kRiver;
    }
}

void BlockSteps::smooth() {
  const int w = w_, d = d_;
  for (int pass = 0; pass < 2; ++pass) {
    const std::vector<std::int16_t> H = L_.height;
    const auto wet = [this](int k) { return L_.water[at(k)] != kWaterNone; };
    for (int j = 1; j < d - 1; ++j)
      for (int i = 1; i < w - 1; ++i) {
        const int k = j * w + i;
        if (wet(k)) continue;
        const int h = H[at(k)];
        int same = 0, up = 0, down = 0;
        for (int dj = -1; dj <= 1; ++dj)
          for (int di = -1; di <= 1; ++di) {
            if (!di && !dj) continue;
            const int v = H[at(k + di + dj * w)];
            if (v == h) same += 1;
            else if (v > h) up += 1;
            else down += 1;
          }
        if (same >= 3) continue;
        int nh = h + (up > down ? 1 : -1);
        bool near = false;
        for (int dj = -1; dj <= 1 && !near; ++dj)
          for (int di = -1; di <= 1; ++di)
            if (wet(k + di + dj * w) && L_.water[at(k + di + dj * w)] >= nh) {
              near = true;
              break;
            }
        if (near) nh = h;
        L_.height[at(k)] = static_cast<std::int16_t>(nh);
      }
  }
}

void BlockSteps::place() {
  for (const Placed& st : o_.structures_near(i0_, j0_, i0_ + w_, j0_ + d_)) stamp_structure(*st, L_, *o_.types_);
}

void BlockSteps::steep() {
  const int w = w_, d = d_;
  const std::vector<std::int16_t> H0 = L_.height;
  for (int j = 1; j < d - 1; ++j)
    for (int i = 1; i < w - 1; ++i) {
      const int k = j * w + i;
      if (detail::is_wet(L_, k)) continue;
      if (L_.zone[at(k)]) continue;
      const int st = o_.steep_of_[L_.biome[at(k)]];
      if (st < 0) continue;
      const int h = H0[at(k)];
      if (std::abs(H0[at(k - 1)] - h) >= 2 || std::abs(H0[at(k + 1)] - h) >= 2 || std::abs(H0[at(k - w)] - h) >= 2 || std::abs(H0[at(k + w)] - h) >= 2) L_.type[at(k)] = static_cast<std::uint8_t>(st);
    }
}

void BlockSteps::ores() {
  if (!o_.P_.ores) return;
  const int w = w_, d = d_;
  const std::array<int, 5> rock{o_.id("rock"), o_.id("gravel"), o_.id("sandstone"), o_.id("snow"), o_.id("ash")};
  NoiseSpec vein = noise(1.0 / 26, 2);
  vein.ridged = true;
  const NoiseSpec kinds = noise(1.0 / 90, 1);
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const int k = j * w + i, wi = i0_ + i, wj = j0_ + j;
      if (std::find(rock.begin(), rock.end(), L_.type[at(k)]) == rock.end() || L_.water[at(k)] != kWaterNone) continue;
      const double v = fbm(vein, wi, wj, o_.ore_s_);
      if (v < 0.86) continue;
      const int kind = 1 + static_cast<int>(std::floor(fbm(kinds, wi, wj, wrap(o_.ore_s_, 1)) * 2.999));
      L_.ore[at(k)] = static_cast<std::uint8_t>(kind);
      if (kind == 2 && v > 0.93) L_.type[at(k)] = static_cast<std::uint8_t>(o_.id("crystal"));
    }
}

void BlockSteps::ramps() {
  if (!o_.P_.ramps) return;
  const int w = w_, d = d_, n = w * d;
  static constexpr std::array<int, 4> DX{0, 1, 0, -1}, DZ{1, 0, -1, 0};
  std::vector<std::int8_t> cand(at(n), -1);
  std::vector<float> pr(at(n));
  const std::vector<std::int16_t>& H = L_.height;
  const auto dry = [this](int k) { return L_.water[at(k)] == kWaterNone || L_.water[at(k)] <= L_.height[at(k)]; };
  for (int j = 1; j < d - 1; ++j)
    for (int i = 1; i < w - 1; ++i) {
      const int k = j * w + i;
      if (!dry(k) || L_.zone[at(k)]) continue;
      for (int dd = 0; dd < 4; ++dd) {
        const int t = k + DX[at(dd)] + DZ[at(dd)] * w, b = k - DX[at(dd)] - DZ[at(dd)] * w;
        if (H[at(t)] == H[at(k)] + 1 && H[at(b)] == H[at(k)] && dry(t) && dry(b) && !L_.zone[at(t)]) {
          cand[at(k)] = static_cast<std::int8_t>(dd);
          pr[at(k)] = static_cast<float>(hash2(i0_ + i, j0_ + j, wrap(o_.ramp_s_, dd)));
          break;
        }
      }
    }
  constexpr int R = 7;
  std::vector<std::uint8_t> take(at(n));
  for (int j = R; j < d - R; ++j)
    for (int i = R; i < w - R; ++i) {
      const int k = j * w + i;
      if (cand[at(k)] < 0) continue;
      bool best = true;
      for (int dj = -R; dj <= R && best; ++dj)
        for (int di = -R; di <= R; ++di) {
          const int q = k + di + dj * w;
          if (q != k && cand[at(q)] >= 0 && pr[at(q)] > pr[at(k)]) {
            best = false;
            break;
          }
        }
      if (best) take[at(k)] = 1;
    }
  for (int j = R; j < d - R; ++j)
    for (int i = R; i < w - R; ++i) {
      const int k = j * w + i;
      if (!take[at(k)]) continue;
      const int dd = cand[at(k)];
      L_.flags[at(k)] = static_cast<std::uint8_t>(L_.flags[at(k)] | kRamp);
      L_.dir[at(k)] = static_cast<std::uint8_t>(dd);
      const int ax = DZ[at(dd)], az = DX[at(dd)];
      for (const int sgn : {1, -1}) {
        const int q = k + ax * sgn + az * sgn * w;
        if (cand[at(q)] == dd) {
          L_.flags[at(q)] = static_cast<std::uint8_t>(L_.flags[at(q)] | kRamp);
          L_.dir[at(q)] = static_cast<std::uint8_t>(dd);
          break;
        }
      }
    }
}

void BlockSteps::caves() {
  if (!o_.P_.caves) return;
  const int w = w_, d = d_;
  std::vector<std::uint8_t> cur(at(w * d)), next(at(w * d));
  const NoiseSpec bias_noise = noise(1.0 / 60, 2);
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const int wi = i0_ + i, wj = j0_ + j;
      const double bias = fbm(bias_noise, wi, wj, o_.cave_s_) - 0.5;
      cur[at(j * w + i)] = hash2(wi, wj, wrap(o_.cave_s_, 1)) < 0.46 + bias * 0.5 ? 1 : 0;
    }
  for (int step = 0; step < 4; ++step) {
    for (int j = 0; j < d; ++j)
      for (int i = 0; i < w; ++i) {
        int n = 0;
        for (int dj = -1; dj <= 1; ++dj)
          for (int di = -1; di <= 1; ++di) {
            if (!di && !dj) continue;
            const int a = i + di, b = j + dj;
            n += a < 0 || b < 0 || a >= w || b >= d ? 1 : cur[at(b * w + a)];
          }
        const int k = j * w + i;
        next[at(k)] = cur[at(k)] ? (n >= 4 ? 1 : 0) : (n >= 5 ? 1 : 0);
      }
    cur.swap(next);
  }
  for (int k = 0; k < w * d; ++k) L_.under[at(k)] = cur[at(k)] ? 0 : L_.water[at(k)] != kWaterNone ? 2 : 1;
}

void BlockSteps::crop() { out_ = crop_layers(L_, bi0_, bj0_, bw_, bd_, *o_.types_); }

TileLayers Overworld::block(int i0, int j0, int w, int d) const { return BlockSteps(*this, i0, j0, w, d).take(); }

std::optional<TileLayers> Overworld::structure_alone(std::string_view id) const {
  // (Identity runs: its cell comes from the id, the column sampler decides whether it stands.)
  const std::size_t at_sign = id.find('@'), comma = id.find(',');
  if (at_sign == std::string_view::npos || comma == std::string_view::npos) return std::nullopt;
  const std::string name(id.substr(0, at_sign));
  const double a = std::stod(std::string(id.substr(at_sign + 1, comma - at_sign - 1))), b = std::stod(std::string(id.substr(comma + 1)));
  for (const auto& d : defs_) {
    if (d->id != name) continue;
    const int lo_i = static_cast<int>(a) * d->spacing, lo_j = static_cast<int>(b) * d->spacing;
    for (const Placed& st : structures_near(lo_i, lo_j, lo_i + d->spacing, lo_j + d->spacing))
      if (st->id == id) return block(st->rect[0], st->rect[1], st->rect[2] - st->rect[0], st->rect[3] - st->rect[1]);
  }
  return std::nullopt;
}

std::shared_ptr<const TileLayers> shared_block(const Overworld& world, int i0, int j0, int w, int d) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const TileLayers>> kept;
  const std::string key = world.seed() + '|' + json::canonical(to_json(world.params())) + '|' + std::to_string(reinterpret_cast<std::uintptr_t>(world.table().get())) + '|' + std::to_string(reinterpret_cast<std::uintptr_t>(world.types().get())) + '|' + std::to_string(i0) + ',' + std::to_string(j0) + ',' + std::to_string(w) + ',' + std::to_string(d);
  const std::lock_guard<std::mutex> guard(lock);
  std::weak_ptr<const TileLayers>& slot = kept[key];
  if (std::shared_ptr<const TileLayers> have = slot.lock()) return have;
  auto made = std::make_shared<const TileLayers>(world.block(i0, j0, w, d));
  slot = made;
  return made;
}

}  // namespace keel::worldgen
