// packages/level/src/generate.ts, a lap at a time: LevelSteps::next is one lap. Report times aren't kept: they are the only thing here that
// isn't the same every run.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/level.hpp"
#include "keel/noise.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_water.hpp"
#include "level_private.hpp"

namespace keel::level {

using namespace terrain;
using world::MaybeValue;

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = std::numbers::pi;
double clamp_i(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
int clamp_i(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
std::size_t at(int k) { return static_cast<std::size_t>(k); }
Value tile_json(const Tile& t) { return Value(json::Array{t[0], t[1]}); }
Tile tile_read(const Value& v) { return tile_value(v); }
std::vector<Value> text_values(std::span<const std::string_view> list) {
  std::vector<Value> out;
  for (const std::string_view s : list) out.emplace_back(std::string(s));
  return out;
}

// A binary min-heap of (priority, value) pairs: heap.ts.
class MinHeap {
 public:
  std::size_t size() const { return p_.size(); }
  void push(double pr, int val) {
    std::size_t i = p_.size();
    p_.push_back(pr);
    v_.push_back(val);
    while (i > 0) {
      const std::size_t up = (i - 1) >> 1;
      if (p_[up] <= pr) break;
      p_[i] = p_[up];
      v_[i] = v_[up];
      i = up;
    }
    p_[i] = pr;
    v_[i] = val;
  }
  std::pair<double, int> pop() {
    const std::pair<double, int> top{p_[0], v_[0]};
    const double lp = p_.back();
    const int lv = v_.back();
    p_.pop_back();
    v_.pop_back();
    if (!p_.empty()) {
      std::size_t i = 0;
      const std::size_t n = p_.size();
      for (;;) {
        const std::size_t l = 2 * i + 1, r = l + 1;
        std::size_t m = i;
        double mp = lp;
        if (l < n && p_[l] < mp) {
          m = l;
          mp = p_[l];
        }
        if (r < n && p_[r] < mp) {
          m = r;
          mp = p_[r];
        }
        if (m == i) break;
        p_[i] = p_[m];
        v_[i] = v_[m];
        i = m;
      }
      p_[i] = lp;
      v_[i] = lv;
    }
    return top;
  }

 private:
  std::vector<double> p_;
  std::vector<int> v_;
};

int peak_of(const Terrain& t, int i, int j) {
  const auto c = corner_levels(t, i, j);
  return *std::max_element(c.begin(), c.end());
}

// A river's way down: Dijkstra over heights (downhill cheap, uphill dear) from a source to the nearest water or a goal edge.
std::optional<std::vector<Tile>> river_path(const Terrain& t, const Tile& src, const std::function<bool(int, int)>& goal) {
  const int W = t.width, N = W * t.depth;
  std::vector<double> dist(at(N), kInf);
  std::vector<int> prev(at(N), -1);
  const int s = t.index(src[0], src[1]);
  dist[at(s)] = 0;
  MinHeap heap;
  heap.push(0, s);
  int end = -1;
  while (heap.size()) {
    const auto [dk, k] = heap.pop();
    if (dk > dist[at(k)]) continue;
    const int i = k % W, j = (k - i) / W;
    if (k != s && (goal ? goal(i, j) : t.water_depth(i, j) > 0 || i == 0 || j == 0 || i == W - 1 || j == t.depth - 1)) {
      end = k;
      break;
    }
    const int here = peak_of(t, i, j);
    for (std::size_t d = 0; d < 4; ++d) {
      const int ni = i + kDx4[d], nj = j + kDz4[d];
      if (!t.inside(ni, nj)) continue;
      const int nk = nj * W + ni;
      const int up = peak_of(t, ni, nj) - here;
      const double c = 1 + (up > 0 ? up * 30.0 : up < 0 ? 0 : 0.5) + t.height[at(nk)] * 0.5;
      if (dk + c < dist[at(nk)]) {
        dist[at(nk)] = dk + c;
        prev[at(nk)] = k;
        heap.push(dk + c, nk);
      }
    }
  }
  if (end < 0) return std::nullopt;
  std::vector<Tile> out;
  for (int k = end; k >= 0; k = prev[at(k)]) out.push_back({k % W, k / W});
  std::reverse(out.begin(), out.end());
  return out;
}

}  // namespace

// ---- the chooser

Chooser::Chooser(Seed seed, std::shared_ptr<Settings> settings, double attempt)
    : seed_(std::move(seed)), settings_(std::move(settings)), suffix_(attempt != 0 ? "#" + json::number_text(attempt) : "") {}
NamedStream Chooser::choice(std::string_view key, const MaybeThing& thing) const {
  return NamedStream(seed_, "choose:" + (thing ? thing->id : std::string()) + ":" + std::string(key) + suffix_);
}
Value Chooser::propose(std::string_view key, const Value& rolled, const MaybeThing& thing) const { return settings_->propose(key, rolled, thing).value_or(Value(nullptr)); }
Value Chooser::choose(std::string_view key, std::span<const Value> options, const MaybeThing& thing, std::optional<std::span<const double>> weights) const {
  NamedStream s = choice(key, thing);
  const std::size_t i = weights ? s.weighted_index(*weights) : s.pick_index(options.size());
  return propose(key, options[i], thing);
}
Value Chooser::int_(std::string_view key, double a, double b, const MaybeThing& thing) const { return propose(key, choice(key, thing).int_(a, b), thing); }
Value Chooser::between(std::string_view key, double a, double b, const MaybeThing& thing) const { return propose(key, choice(key, thing).between(a, b), thing); }
Value Chooser::chance(std::string_view key, double p, const MaybeThing& thing) const { return propose(key, choice(key, thing).chance(p), thing); }
NamedStream Chooser::stream(std::string_view label) const { return NamedStream(seed_, "gen:" + std::string(label) + suffix_); }

// ---- the laps

struct LevelSteps::Run {
  GenerateOptions opts;
  int W, D, N, players, team_size;
  std::shared_ptr<Settings> settings;
  std::unique_ptr<Level> level_;
  Terrain* tp = nullptr;
  std::optional<Chooser> C;
  std::vector<std::string> warnings;
  std::vector<std::string> houses_from;
  std::size_t stage = 0;

  std::string template_, symmetry;
  Value biome;
  double relief = 0, sea = 0, base_radius = 0;
  double rivers = 0, lakes = 0, towns = 0, foliage = 0;
  bool exact = false, imaged = false;
  double order = 1;
  double cx = 0, cz = 0, ox = 0, oz = 0, ph = 0;
  int ns = 0, accent_s = 0;
  std::vector<std::int16_t> lv;
  std::vector<float> moist, can_x, can_z;
  double n_sym = 0;
  std::vector<WaterFeature> water;
  std::vector<Spawn> spawns;
  double base_level = 0;
  Tile middle_t{};
  static constexpr int R0 = 5;
  double ramps = 0;
  std::vector<std::uint8_t> avoid;
  std::vector<Tile> town_at;
  std::vector<BridgeSpan> bridges;
  double built = 0;
  int road = 0;

  Terrain& t() { return *tp; }
  std::string text(const char* key) const { return biome[key].as_string(); }

  explicit Run(GenerateOptions o) : opts(std::move(o)), W(opts.width), D(opts.depth), N(W * D), players(opts.players), team_size(opts.team_size) {
    settings = opts.settings ? opts.settings : std::make_shared<Settings>();
    if (opts.locks)
      for (const world::LockText& l : world::parse_locks(*opts.locks)) {
        if (l.lock) settings->lock(l.scope, l.key, l.value);
        else settings->set(l.scope, l.key, l.value);
      }
    settings->clear_seed();
    LevelSpec spec;
    spec.id = opts.id.value_or("level");
    spec.name = opts.name.value_or("level " + opts.seed);
    spec.seed = opts.seed;
    spec.width = W;
    spec.depth = D;
    spec.tile_size = opts.tile_size;
    spec.step_height = opts.step_height;
    spec.chunk = opts.chunk;
    spec.settings = settings;
    level_ = std::make_unique<Level>(spec);
    tp = &level_->terrain;
    C.emplace(opts.seed, settings, opts.attempt);
    const ContentResolver content = opts.content ? *opts.content : placeholder_content();
    if (content.list) houses_from = content.list(std::string(BUILDINGS_PACK));
    else houses_from = content_houses();
  }

  void choices() {
    const std::vector<double> template_weights{3, 3, 2, 1}, biome_weights{4, 2, 2, 1.5, 1};
    template_ = C->choose("level.template", text_values(TEMPLATES), std::nullopt, std::span<const double>(template_weights)).as_string();
    const std::vector<std::string> names = biome_names();
    std::vector<Value> name_values;
    for (const std::string& n : names) name_values.emplace_back(n);
    const std::string biome_name = C->choose("level.biome", name_values, std::nullopt, std::span<const double>(biome_weights)).as_string();
    const Value* found = biomes().find(biome_name);
    biome = found ? *found : biomes()["temperate"];
    std::vector<Value> sym_options;
    if (players <= 1) sym_options = {"none"};
    else if (players == 2) sym_options = {"mirror", "rot2"};
    else if (players == 4 && W == D) sym_options = {"rot4", "wedges"};
    else sym_options = {"wedges"};
    symmetry = C->choose("level.symmetry", sym_options).as_string();
    relief = C->int_("level.relief", 3, 6).as_number();
    const bool low = template_ == "valley" || template_ == "highlands";
    sea = (low ? C->int_("level.sea", -2, 0) : C->int_("level.sea", 1, 2)).as_number();
    base_radius = C->between("level.baseRadius", 0.55, 0.72).as_number();
    const bool valley = template_ == "valley";
    rivers = (symmetry == "none" || symmetry == "mirror" ? C->int_("level.rivers", valley ? 1 : 0, valley ? 1 : 2) : C->int_("level.rivers", 0, 0)).as_number();
    lakes = (symmetry == "none" ? C->int_("level.lakes", 0, 3) : C->int_("level.lakes", 0, 0)).as_number();
    // (Exact symmetries: their maps are built for player 0 and copied to the others by the symmetry, tile for tile: ramps, resources, roads.)
    exact = (players == 2 && (symmetry == "mirror" || symmetry == "rot2")) || (players == 4 && symmetry == "rot4" && W == D);
    towns = (exact ? C->int_("level.towns", 0, 0) : C->int_("level.towns", players <= 2 ? 2 : 1, 3)).as_number();
    foliage = C->between("level.foliage", 0.7, 1.2).as_number();
    const Value& tint = biome["tint"];
    const Value& bw = biome["water"];
    level_->meta = Value(json::Object{{"template", template_}, {"biome", biome_name}, {"symmetry", symmetry}, {"players", players},
      {"palette", Value(json::Object{{"hue", tint["hue"]}, {"chroma", tint["chroma"]}, {"light", tint["light"]}, {"waterHue", bw["hue"]}, {"waterChroma", bw["chroma"]}})}});
  }

  void height() {
    Terrain& t = this->t();
    cx = W / 2.0;
    cz = D / 2.0;
    NamedStream noise = C->stream("noise");
    ox = noise.between(0, 1000);
    oz = noise.between(0, 1000);
    ph = noise.between(0, kPi * 2);
    ns = static_cast<int>(noise.int_(0, 1 << 20));
    lv.assign(at(N), 0);
    moist.assign(at(N), 0);
    can_x.assign(at(N), 0);
    can_z.assign(at(N), 0);
    n_sym = symmetry == "rot4" ? 4 : players;
    for (int j = 0; j < D; ++j)
      for (int i = 0; i < W; ++i) {
        const auto [x, z] = canonical(i + 0.5, j + 0.5, cx, cz, symmetry, n_sym);
        const auto k = at(j * W + i);
        can_x[k] = static_cast<float>(x);
        can_z[k] = static_cast<float>(z);
        const double r = dhypot(x - cx, z - cz) / js::min(cx, cz);
        const double n1 = fbm2(x * 0.045 + ox, z * 0.045 + oz, ns, 4);
        double e;
        if (template_ == "island") e = n1 * 1.1 + 0.62 - r * r * 1.15;
        else if (template_ == "archipelago") e = fbm2(x * 0.075 + ox, z * 0.075 + oz, ns + 9, 4) * 1.35 + 0.1 - r * r * 0.55;
        else if (template_ == "valley") {
          const double line = cz + dsin(x * 0.045 + ph) * D * 0.1;
          e = 0.12 + (std::fabs(z - line) / (D * 0.5)) * 1.25 + (n1 - 0.5) * 0.8;
        } else e = n1 * 1.5 - 0.25;
        lv[k] = static_cast<std::int16_t>(clamp_i(std::floor(e * relief), -1.0, relief + 1));
        moist[k] = static_cast<float>(fbm2(x * 0.03 + oz, z * 0.03 + ox, ns + 5, 3));
      }
    // Smoothing: a tile that few neighbours share takes the commonest level round it (no spikes, no one-tile pits).
    for (int pass = 0; pass < 3; ++pass) {
      std::vector<std::int16_t> next = lv;
      for (int j = 0; j < D; ++j)
        for (int i = 0; i < W; ++i) {
          const auto k = at(j * W + i);
          std::map<int, int> counts;
          int same = 0;
          for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
              if (!di && !dj) continue;
              const int a = clamp_i(i + di, 0, W - 1), b = clamp_i(j + dj, 0, D - 1);
              const int v = lv[at(b * W + a)];
              if (v == lv[k]) same += 1;
              counts[v] += 1;
            }
          if (same < 3) {
            int best = lv[k], bc = -1;
            for (const auto& [v, c] : counts)
              if (c > bc) {
                best = v;
                bc = c;
              }
            next[k] = static_cast<std::int16_t>(best);
          }
        }
      lv = std::move(next);
    }
    t.batch([&] {
      for (int k = 0; k < N; ++k) t.set_height(k % W, k / W, lv[at(k)]);
    });
  }

  std::string type_at(int k, double h) {
    if (opts.world) {
      if (auto w = opts.world->type_at(k % W, k / W, static_cast<int>(h)); w && !w->empty()) return *w;
    }
    if (h < sea) return text("bed");
    if (h == sea) return text("shore");
    if (h >= relief) return text("peak");
    if (h >= std::ceil(relief * 0.7)) return text("high");
    if (biome["accent"].is_string() && !biome["accent"].as_string().empty() && fbm2(static_cast<double>(can_x[at(k)]) * 0.09 + ox, static_cast<double>(can_z[at(k)]) * 0.09 + oz, accent_s, 2) > 0.7) return text("accent");
    return biome["low"][moist[at(k)] > 0.4 ? std::size_t{0} : std::size_t{1}].as_string();
  }

  void types() {
    Terrain& t = this->t();
    accent_s = ns + 21;
    t.batch([&] {
      for (int k = 0; k < N; ++k) {
        const int i = k % W, j = (k - i) / W;
        t.set_type(i, j, type_at(k, lv[at(k)]));
        if (lv[at(k)] < sea) t.set_water(i, j, static_cast<int>(sea));
      }
    });
    if (sea > -1 && std::any_of(lv.begin(), lv.end(), [&](std::int16_t h) { return h < sea; })) water.push_back({"sea", "sea", sea, std::nullopt, std::nullopt});
  }

  void world_stage() {
    Terrain& t = this->t();
    t.batch([&] { opts.world->fill(t, opts.seed, sea); });
    for (int k = 0; k < N; ++k) lv[at(k)] = t.height[at(k)];
    water.clear();
    level_->meta.set("world", opts.world->key());
  }

  // (A disk round a point -- a tile's middle, or the map's -- flattened to a level, its apron graded a step a ring.)
  void flatten(double fx, double fz, int r, double level, const std::string& type) {
    Terrain& t = this->t();
    const int ci = static_cast<int>(std::floor(fx)), cj = static_cast<int>(std::floor(fz));
    for (int dj = -r - 5; dj <= r + 5; ++dj)
      for (int di = -r - 5; di <= r + 5; ++di) {
        const int i = ci + di, j = cj + dj;
        if (!t.inside(i, j)) continue;
        const double d = js::max(0, std::ceil(dhypot(i + 0.5 - fx, j + 0.5 - fz) - 0.5) - r);
        const int k = t.index(i, j);
        const double h = d == 0 ? level : clamp_i(static_cast<double>(t.height[at(k)]), level - d, level + d);
        t.set_height(i, j, static_cast<int>(h));
        t.set_ramp(i, j, std::nullopt);
        if (d == 0) {
          t.set_water(i, j, std::nullopt);
          t.set_type(i, j, type);
        } else if (h >= sea) {
          t.set_water(i, j, std::nullopt);
          const std::string want = type_at(k, h);
          if (t.types->id(want) != t.type[at(k)]) t.set_type(i, j, want);
        }
      }
  }

  // Player p's image of a tile and a direction: exact for mirror, rot2 and rot4; for N wedges the tile turned round the middle and rounded.
  Tile image(int i, int j, int p) const {
    if (!p || !imaged) return {i, j};
    if (symmetry == "mirror") return {W - 1 - i, j};
    if (symmetry == "rot2") return {W - 1 - i, D - 1 - j};
    if (symmetry == "rot4") {
      int a = i, b = j;
      for (int q = 0; q < p; ++q) {
        const int na = b;
        b = W - 1 - a;
        a = na;
      }
      return {a, b};
    }
    const double al = (kPi * 2 * p) / players, ca = dcos(al), sa = dsin(al);
    const double dx = i + 0.5 - cx, dz = j + 0.5 - cz;
    return {static_cast<int>(clamp_i(std::floor(cx + dx * ca + dz * sa), 0.0, W - 1.0)), static_cast<int>(clamp_i(std::floor(cz - dx * sa + dz * ca), 0.0, D - 1.0))};
  }
  int image_dir(int d, int p) const {
    if (!p || !imaged) return d;
    if (symmetry == "mirror") return d == 1 ? 3 : d == 3 ? 1 : d;
    if (symmetry == "rot2") return (d + 2) & 3;
    if (symmetry == "rot4") return (d + p) & 3;
    const double al = (kPi * 2 * p) / players, x = kDx4[static_cast<std::size_t>(d)], z = kDz4[static_cast<std::size_t>(d)];
    const double rx = x * dcos(al) + z * dsin(al), rz = -x * dsin(al) + z * dcos(al);
    return std::fabs(rx) > std::fabs(rz) ? (rx > 0 ? 1 : 3) : (rz > 0 ? 0 : 2);
  }

  void bases() {
    Terrain& t = this->t();
    const double turn = symmetry == "wedges" && players > 0 ? C->stream("turn").between(0, kPi * 2) : 0;
    const std::vector<std::array<double, 2>> spots = players > 0 ? symmetric_positions(players, symmetry, W, D, base_radius, turn) : std::vector<std::array<double, 2>>{};
    base_level = js::max(sea + 1, js_round(relief * 0.4));
    middle_t = {static_cast<int>(std::floor(cx)), static_cast<int>(std::floor(cz))};
    imaged = exact || symmetry == "wedges";
    order = imaged ? players : 1;
    t.batch([&] {
      for (int p = 0; p < static_cast<int>(spots.size()); ++p) {
        const double x = spots[at(p)][0], z = spots[at(p)][1];
        const Tile a{static_cast<int>(clamp_i(std::floor(x), R0 + 2.0, W - R0 - 3.0)), static_cast<int>(clamp_i(std::floor(z), R0 + 2.0, D - R0 - 3.0))};
        // (The natural: a third of the way to the middle, turned a little -- the same for every player, by the symmetry.)
        const double ax = x - cx, az = z - cz;
        const double rot = symmetry == "mirror" ? (x < cx ? 0.45 : -0.45) : 0.45;
        const double nx = cx + (ax * dcos(rot) - az * dsin(rot)) * 0.62, nz = cz + (ax * dsin(rot) + az * dcos(rot)) * 0.62;
        const Tile natural{static_cast<int>(clamp_i(js_round(nx), 5.0, W - 6.0)), static_cast<int>(clamp_i(js_round(nz), 5.0, D - 6.0))};
        const std::string id = "spawn-" + std::to_string(p);
        const double team = std::floor(static_cast<double>(p) / team_size);
        // (Exact symmetries: every player's base is player 0's, turned or mirrored, to the tile.)
        if (exact && p > 0 && !spawns.empty()) {
          const Spawn& s0 = spawns[0];
          spawns.push_back({id, static_cast<double>(p), team, image(s0.at[0], s0.at[1], p), s0.natural ? std::optional<Tile>(image((*s0.natural)[0], (*s0.natural)[1], p)) : std::nullopt});
        } else spawns.push_back({id, static_cast<double>(p), team, a, natural});
      }
      for (const Spawn& s : spawns) flatten(s.at[0] + 0.5, s.at[1] + 0.5, R0, base_level, text("base"));
      for (const Spawn& s : spawns)
        if (s.natural) flatten((*s.natural)[0] + 0.5, (*s.natural)[1] + 0.5, 3, base_level, biome["low"][std::size_t{0}].as_string());
      if (players > 1) flatten(cx, cz, 3, base_level, text("base"));
    });
    level_->spawns = spawns;
  }

  bool near_base(double i, double j, double r) const {
    for (const Spawn& s : spawns)
      if (dhypot(s.at[0] - i, s.at[1] - j) < r || (s.natural && dhypot((*s.natural)[0] - i, (*s.natural)[1] - j) < r - 2)) return true;
    return players > 1 && dhypot(middle_t[0] - i, middle_t[1] - j) < r - 2;
  }

  void lakes_stage() {
    Terrain& t = this->t();
    for (double n = 0; n < lakes; n += 1) {
      const std::string id = "lake-" + json::number_text(n);
      const world::Thing thing(id, {"lake"});
      const int radius = static_cast<int>(C->int_("radius", 3, 7, thing).as_number());
      const Value x = C->int_("x", radius + 2, W - radius - 3, thing), z = C->int_("z", radius + 2, D - radius - 3, thing);
      const Tile a = tile_read(C->propose("at", Value(json::Array{x, z}), thing));
      if (near_base(a[0], a[1], R0 + radius + 6)) {
        warnings.push_back(id + ": too near a base, left out");
        continue;
      }
      double rim = kInf;
      for (int dj = -radius - 1; dj <= radius + 1; ++dj)
        for (int di = -radius - 1; di <= radius + 1; ++di)
          if (std::fabs(dhypot(di, dj) - radius - 0.5) < 0.8 && t.inside(a[0] + di, a[1] + dj)) rim = js::min(rim, t.height[at(t.index(a[0] + di, a[1] + dj))]);
      const double level_w = js::max(sea, rim == kInf ? base_level : rim);
      t.batch([&] {
        for (int dj = -radius; dj <= radius; ++dj)
          for (int di = -radius; di <= radius; ++di) {
            const int i = a[0] + di, j = a[1] + dj;
            const double d = dhypot(di, dj);
            if (!t.inside(i, j) || d > radius) continue;
            t.set_height(i, j, static_cast<int>(js::min(t.height[at(t.index(i, j))], level_w - (d < radius * 0.55 ? 2 : 1))));
            t.set_ramp(i, j, std::nullopt);
            t.set_type(i, j, text("bed"));
          }
      });
      FloodOptions fo;
      fo.max = jsmath::pow(radius * 2 + 3, 2) * 2;
      flood_water(t, a[0], a[1], static_cast<int>(level_w), fo);
      water.push_back({id, "lake", level_w, a, std::nullopt});
    }
  }

  void rivers_stage() {
    Terrain& t = this->t();
    for (double n = 0; n < rivers; n += 1) {
      const std::string id = "river-" + json::number_text(n);
      if (!is_truthy(C->chance("on", 0.9, world::Thing(id, {"river"})))) continue;
      NamedStream RS = C->stream(id);
      std::optional<std::vector<Tile>> path;
      if (symmetry == "mirror") {
        // (Down the middle line: the one river a mirrored map can have.)
        path.emplace();
        for (int j = 0; j < D; ++j) path->push_back({static_cast<int>(std::floor(cx)) - 1, j});
      } else {
        // From a high inland tile (or, in a valley, one end of it) down to the sea, a lake or the map's far side.
        Tile src;
        if (template_ == "valley") src = {0, static_cast<int>(clamp_i(js_round(cz + dsin(ph) * D * 0.1), 1.0, D - 2.0))};
        else {
          Tile best{static_cast<int>(std::floor(cx)), static_cast<int>(std::floor(cz))};
          double bh = -kInf;
          for (int tries = 0; tries < 60; ++tries) {
            const int i = static_cast<int>(RS.int_(4, W - 5)), j = static_cast<int>(RS.int_(4, D - 5));
            const double h = t.height[at(t.index(i, j))];
            if (h > bh && !near_base(i, j, R0 + 6)) {
              bh = h;
              best = {i, j};
            }
          }
          src = best;
        }
        path = river_path(t, src, template_ == "valley" ? std::function<bool(int, int)>([&](int i, int) { return i == W - 1; }) : std::function<bool(int, int)>());
      }
      if (!path || path->size() < 6) {
        warnings.push_back(id + ": no way down");
        continue;
      }
      double kept = 0;
      for (const Tile& p : *path)
        if (!near_base(p[0], p[1], R0 + 2)) kept += 1;
      if (kept < static_cast<double>(path->size()) * 0.8) {
        warnings.push_back(id + ": runs through a base, left out");
        continue;
      }
      RiverOptions ro;
      ro.width = symmetry == "mirror" ? 2 : static_cast<int>(template_ == "valley" ? RS.int_(2, 3) : RS.int_(1, 2));
      ro.depth = RS.chance(0.4) ? 2 : 1;
      ro.flag = kRiver;
      std::vector<std::pair<int, int>> tiles;
      for (const Tile& p : *path) tiles.emplace_back(p[0], p[1]);
      carve_river(t, tiles, ro);
      water.push_back({id, "river", static_cast<double>(t.water[at(t.index((*path)[0][0], (*path)[0][1]))]), std::nullopt, path});
    }
    level_->water = water;
  }

  static bool is_truthy(const Value& v) { return v.is_bool() ? v.as_bool() : !v.is_null() && !(v.is_number() && v.as_number() == 0) && !(v.is_string() && v.as_string().empty()); }

  // Ramps: join every plateau the ground can't reach.
  double join_plateaus(NamedStream& ramp_s) {
    Terrain& t = this->t();
    const PathGrid g = build_path_grid(t);
    const Regions reg = regions(g);
    std::vector<int> parent(static_cast<std::size_t>(reg.count));
    for (int i = 0; i < reg.count; ++i) parent[at(i)] = i;
    const auto find = [&](int x) {
      while (parent[at(x)] != x) {
        parent[at(x)] = parent[at(parent[at(x)])];
        x = parent[at(x)];
      }
      return x;
    };
    std::vector<RampSite> sites = ramp_sites(t);
    // (A shuffled order from the ramps' stream: the same seed, the same ramps.)
    for (int s = static_cast<int>(sites.size()) - 1; s > 0; --s) std::swap(sites[at(s)], sites[static_cast<std::size_t>(ramp_s.int_(0, s))]);
    double laid = 0;
    std::vector<Tile> placed;
    for (const RampSite& site : sites) {
      const auto d = static_cast<std::size_t>(site.dir);
      const int a = reg.label[at(t.index(site.i, site.j))], top = reg.label[at(t.index(site.i + kDx4[d], site.j + kDz4[d]))];
      if (a < 0 || top < 0) continue;
      const int ra = find(a), rb = find(top);
      const bool joins = ra != rb;
      bool spare = false;
      if (!joins && ramp_s.chance(0.06)) spare = std::all_of(placed.begin(), placed.end(), [&](const Tile& p) { return dhypot(p[0] - site.i, p[1] - site.j) > 14; });
      if (!joins && !spare) continue;
      if (!can_ramp(t, site.i, site.j, site.dir)) continue;
      // (On an exactly symmetric map a ramp goes in with its images, or not at all.)
      struct Copy {
        Tile at_;
        int dir;
      };
      std::vector<Copy> copies;
      for (int p = 0; p < order; ++p) copies.push_back({image(site.i, site.j, p), image_dir(site.dir, p)});
      if (!std::all_of(copies.begin(), copies.end(), [&](const Copy& c) { return can_ramp(t, c.at_[0], c.at_[1], c.dir); })) continue;
      bool any = false;
      for (const Copy& c : copies)
        if (!lay_ramp(t, c.at_[0], c.at_[1], c.dir, 2).empty()) any = true;
      if (any) {
        for (const Copy& c : copies) {
          const auto cd = static_cast<std::size_t>(c.dir);
          const int la = reg.label[at(t.index(c.at_[0], c.at_[1]))], lb = reg.label[at(t.index(c.at_[0] + kDx4[cd], c.at_[1] + kDz4[cd]))];
          if (la >= 0 && lb >= 0 && find(la) != find(lb)) parent[at(find(la))] = find(lb);
        }
        laid += 1;
        placed.push_back({site.i, site.j});
      }
    }
    return laid;
  }
  // (A symmetry can leave a plateau whose ramp's images don't all fit: is a base or the middle still cut off?)
  bool cut_off() {
    Terrain& t = this->t();
    const Regions reg = regions(build_path_grid(t));
    std::set<int> keys;
    for (const Spawn& s : spawns) keys.insert(reg.label[at(t.index(s.at[0], s.at[1]))]);
    if (players > 1) keys.insert(reg.label[at(t.index(middle_t[0], middle_t[1]))]);
    return keys.size() > 1;
  }
  void ramps_stage() {
    NamedStream ramp_s = C->stream("ramps");
    for (int pass = 0; pass < 3; ++pass) {
      const double n = join_plateaus(ramp_s);
      ramps += n;
      if (n == 0) break;
    }
    if (order > 1 && cut_off()) {
      const double keep = order;
      order = 1;
      for (int pass = 0; pass < 2; ++pass) {
        const double n = join_plateaus(ramp_s);
        ramps += n;
        if (n == 0) break;
      }
      order = keep;
      warnings.push_back("a plateau needed ramps its images couldn't take");
    }
  }

  void resources_stage() {
    Terrain& t = this->t();
    std::vector<Resource> resources;
    const auto free = [&](int i, int j) {
      if (!t.inside(i, j) || t.water_depth(i, j) != 0 || (t.flags[at(t.index(i, j))] & (kRamp | kBridge))) return false;
      return std::none_of(resources.begin(), resources.end(), [&](const Resource& r) { return r.at[0] == i && r.at[1] == j; });
    };
    const auto nudge = [&](int i, int j) -> std::optional<Tile> {
      for (int r = 0; r < 4; ++r)
        for (int dj = -r; dj <= r; ++dj)
          for (int di = -r; di <= r; ++di)
            if (free(i + di, j + dj)) return Tile{i + di, j + dj};
      return std::nullopt;
    };
    static constexpr std::array<std::string_view, 4> ADV{"crystal", "flux", "fertile", "wreck"};
    const auto add_base = [&](double owner, const Tile& a0, int mass, bool adv, const std::string& tag) {
      // (Laid out facing away from the middle: the same shape for every player, turned with it.)
      const double away = datan2(a0[0] - cx, a0[1] - cz);
      for (int m = 0; m < mass; ++m) {
        const double a = away + ((m - (mass - 1) / 2.0) / mass) * 2.2;
        const auto p = nudge(static_cast<int>(js_round(a0[0] + dsin(a) * 4.5)), static_cast<int>(js_round(a0[1] + dcos(a) * 4.5)));
        if (p) resources.push_back({tag + "-mass-" + std::to_string(m), "mass", *p, 1500, owner});
      }
      if (adv)
        for (int q = 0; q < 4; ++q) {
          const std::string kind(ADV[at(q)]);
          const double a = away + kPi / 2 + ((q - 1.5) / 4) * 2.8 + (q >= 2 ? kPi * 0.35 : -kPi * 0.35);
          const auto p = nudge(static_cast<int>(js_round(a0[0] + dsin(a) * 6.5)), static_cast<int>(js_round(a0[1] + dcos(a) * 6.5)));
          if (p) resources.push_back({tag + "-" + kind, kind, *p, kind == "wreck" ? 1500.0 : 3000.0, owner});
        }
    };
    if (imaged) {
      // Player 0's resources, and every player's images of them; the middle's with all their images.
      const Spawn& s0 = spawns.at(0);
      add_base(0, s0.at, 8, true, "base-0");
      if (s0.natural) add_base(0, *s0.natural, 6, false, "natural-0");
      add_base(-1, middle_t, 4, true, "middle");
      const std::vector<Resource> mine = resources;
      resources.clear();
      for (int p = 0; p < order; ++p)
        for (const Resource& r : mine) {
          const Tile a = image(r.at[0], r.at[1], p);
          if (std::any_of(resources.begin(), resources.end(), [&](const Resource& x) { return x.at == a; })) continue;
          Resource copy = r;
          const bool middle = *r.owner == -1;
          copy.id = middle ? r.id + "-" + std::to_string(p) : replaced(r.id, p);
          copy.at = a;
          copy.owner = middle ? -1 : p;
          resources.push_back(std::move(copy));
        }
    } else {
      for (const Spawn& s : spawns) {
        const std::string player = json::number_text(s.player);
        add_base(s.player, s.at, 8, true, "base-" + player);
        if (s.natural) add_base(s.player, *s.natural, 6, false, "natural-" + player);
      }
      if (players > 1) add_base(-1, middle_t, 4, true, "middle");
    }
    for (Resource& r : resources)
      if (*r.owner == -1) r.owner.reset();
    level_->resources = std::move(resources);
  }
  // id.replace(/-0(-|$)/, `-${p}$1`)
  static std::string replaced(const std::string& id, int p) {
    for (std::size_t i = 0; i + 1 < id.size(); ++i)
      if (id[i] == '-' && id[i + 1] == '0' && (i + 2 == id.size() || id[i + 2] == '-')) return id.substr(0, i) + "-" + std::to_string(p) + id.substr(i + 2);
    return id;
  }

  void roads_stage() {
    Terrain& t = this->t();
    avoid.assign(at(N), 0);
    for (const Resource& r : level_->resources) avoid[at(t.index(r.at[0], r.at[1]))] = 1;
    for (double n = 0; n < towns; n += 1) {
      const std::string town = "town-" + json::number_text(n);
      const world::Thing thing(town, {"town"});
      NamedStream TS = C->stream(town);
      std::optional<Tile> best;
      for (int tries = 0; tries < 80 && !best; ++tries) {
        const int i = static_cast<int>(TS.int_(8, W - 9)), j = static_cast<int>(TS.int_(8, D - 9));
        if (near_base(i, j, R0 + 10) || std::any_of(town_at.begin(), town_at.end(), [&](const Tile& a) { return dhypot(a[0] - i, a[1] - j) < 18; })) continue;
        bool ok = true;
        const int h0 = t.height[at(t.index(i, j))];
        for (int dj = -3; dj <= 3 && ok; ++dj)
          for (int di = -3; di <= 3; ++di) {
            const int k = t.index(i + di, j + dj);
            if (k < 0 || k >= N || t.height[at(k)] != h0 || t.water_depth(i + di, j + dj) > 0 || !t.types->get(t.type[at(k)]).buildable) {
              ok = false;
              break;
            }
          }
        if (ok) best = Tile{i, j};
      }
      const Tile a = tile_read(C->propose("at", tile_json(best.value_or(Tile{-1, -1})), thing));
      if (a[0] >= 0) town_at.push_back(a);
    }
    std::vector<Tile> hubs;
    for (const Spawn& s : spawns) hubs.push_back(s.at);
    if (players > 1) hubs.push_back(middle_t);
    hubs.insert(hubs.end(), town_at.begin(), town_at.end());
    std::vector<Road> roads;
    road = t.types->id("road");
    std::vector<std::array<int, 2>> pairs;
    if (players > 1)
      for (int p = 0; p < static_cast<int>(spawns.size()); ++p) pairs.push_back({p, static_cast<int>(spawns.size())});
    if (!exact)
      for (const auto& e : road_network(hubs, 1))
        if (std::none_of(pairs.begin(), pairs.end(), [&](const auto& q) { return (q[0] == e[0] && q[1] == e[1]) || (q[0] == e[1] && q[1] == e[0]); })) pairs.push_back(e);
    RoadOptions ro;
    ro.avoid = &avoid;
    ro.max_span = 8;
    std::optional<std::vector<Tile>> road0;
    if (exact) road0 = road_path(t, hubs[0], middle_t, ro);
    for (const auto& pair : pairs) {
      const int a = pair[0], b = pair[1];
      // (Exact symmetries: player 0's road, copied. Near ones: each player's own, the same way.)
      std::optional<std::vector<Tile>> path;
      if (exact) {
        if (road0) {
          path.emplace();
          for (const Tile& p : *road0) path->push_back(image(p[0], p[1], a));
        }
      } else path = road_path(t, hubs[at(a)], hubs[at(b)], ro);
      if (!path) {
        warnings.push_back("road " + std::to_string(a) + "-" + std::to_string(b) + ": no way");
        continue;
      }
      t.batch([&] {
        int in_water = -1;
        for (int n = 0; n < static_cast<int>(path->size()); ++n) {
          const int i = (*path)[at(n)][0], j = (*path)[at(n)][1];
          const bool wet = t.water_depth(i, j) > 0;
          if (wet && in_water < 0) in_water = n - 1;
          if (!wet && in_water >= 0) {
            const Tile from = (*path)[at(in_water)], to{i, j};
            const int axis = from[0] == to[0] ? 0 : 1;
            const bool from_low = axis == 0 ? from[1] < to[1] : from[0] < to[0];
            const Tile lo = from_low ? from : to, hi = from_low ? to : from;
            BridgeSpan span;
            span.from = lo;
            span.to = hi;
            span.axis = axis;
            span.length = std::abs(axis == 0 ? to[1] - from[1] : to[0] - from[0]) - 1;
            span.level = t.height[at(t.index(from[0], from[1]))];
            span.over_water = true;
            span.deep = 0;
            span.joins = true;
            span.score = 0;
            if (std::none_of(bridges.begin(), bridges.end(), [&](const BridgeSpan& s) { return s.from == span.from && s.axis == span.axis; })) {
              apply_bridge(t, span);
              bridges.push_back(span);
            }
            in_water = -1;
          }
          if (!wet && !(t.flags[at(t.index(i, j))] & kBridge)) t.set_type(i, j, road);
        }
      });
      roads.push_back({"road-" + std::to_string(roads.size()), "road", *path});
    }
    level_->roads = std::move(roads);
    const double ts = t.tile_size;
    for (std::size_t n = 0; n < bridges.size(); ++n) {
      const BridgeSpan& s = bridges[n];
      const double mi = (s.from[0] + s.to[0]) / 2.0 + 0.5, mj = (s.from[1] + s.to[1]) / 2.0 + 0.5;
      Thing thing;
      thing.id = "bridge-" + std::to_string(n);
      thing.layer = "bridges";
      thing.pack = std::string(BUILDINGS_PACK);
      thing.object = std::string(BRIDGE_OBJECT);
      thing.pins = Value(json::Object{{"length", (s.length + 1) * ts}, {"width", ts}});
      thing.tier = "ground";
      thing.pos = {mi * ts, s.level * t.step_height, mj * ts};
      thing.yaw = s.axis == 0 ? 0 : kPi / 2;
      thing.tags = {"bridge"};
      level_->put(std::move(thing));
    }
  }

  void buildings() {
    Terrain& t = this->t();
    std::vector<Value> houses;
    for (const std::string& o : houses_from)
      if (o != BRIDGE_OBJECT) houses.emplace_back(o);
    std::vector<std::uint8_t> taken(at(N), 0);
    const auto is_road = [&](int i, int j) { return t.inside(i, j) && (t.type[at(t.index(i, j))] == road || t.is_bridge(i, j)); };
    const std::array<double, 4> faces{0, kPi / 2, kPi, -kPi / 2};
    for (std::size_t n = 0; n < town_at.size(); ++n) {
      const Tile& a = town_at[n];
      const std::string town = "town-" + std::to_string(n);
      const double count = C->int_("houses", 3, 6, world::Thing(town, {"town"})).as_number();
      NamedStream HS = C->stream("houses-" + std::to_string(n));
      double h = 0;
      for (int tries = 0; h < count && tries < 120; ++tries) {
        const int i = a[0] + static_cast<int>(HS.int_(-7, 7)), j = a[1] + static_cast<int>(HS.int_(-7, 7));
        // A lot: 3 x 3 tiles, flat, buildable, free, dry, next to a road (not on it).
        bool ok = t.inside(i - 1, j - 1) && t.inside(i + 1, j + 1);
        const int h0 = ok ? t.height[at(t.index(i, j))] : 0;
        for (int dj = -1; dj <= 1 && ok; ++dj)
          for (int di = -1; di <= 1; ++di) {
            const auto k = at(t.index(i + di, j + dj));
            if (taken[k] || t.height[k] != h0 || t.water_depth(i + di, j + dj) > 0 || (t.flags[k] & (kRamp | kBridge)) || t.type[k] == road || !t.types->get(t.type[k]).buildable || avoid[k]) {
              ok = false;
              break;
            }
          }
        if (!ok) continue;
        int face = -1;
        for (int d = 0; d < 4 && face < 0; ++d)
          if (is_road(i + kDx4[at(d)] * 2, j + kDz4[at(d)] * 2)) face = d;
        if (face < 0) continue;
        const std::string id = "building-" + json::number_text(built);
        const std::string tag = "town:" + std::to_string(n);
        const world::Thing thing(id, {"building", tag});
        const Value object = C->choose("object", houses, thing);
        const Value yaw = C->propose("yaw", faces[at(face)], thing);
        for (int dj = -2; dj <= 2; ++dj)
          for (int di = -2; di <= 2; ++di)
            if (t.inside(i + di, j + dj)) taken[at(t.index(i + di, j + dj))] = 1;
        const double ts = t.tile_size;
        Thing house;
        house.id = id;
        house.layer = "buildings";
        house.pack = std::string(BUILDINGS_PACK);
        house.object = object.as_string();
        house.tier = "ground";
        house.pos = {(i + 0.5) * ts, h0 * t.step_height, (j + 0.5) * ts};
        house.yaw = yaw.as_number();
        house.tags = {"building", tag};
        house.footprint = Rect{i - 1, j - 1, i + 2, j + 2};
        level_->put(std::move(house));
        built += 1;
        h += 1;
      }
    }
  }

  void finish() {
    Terrain& t = this->t();
    const auto rules = [&](const char* key) {
      std::vector<ScatterRule> out;
      for (const Value& r : biome[key].as_array()) out.push_back(scatter_rule(r));
      return out;
    };
    const double flora_density = C->propose("density", foliage, world::Thing("flora", {"scatter"})).as_number();
    const double under_density = C->propose("density", foliage * 0.35, world::Thing("undergrowth", {"scatter"})).as_number();
    level_->scatter = {{"flora", {0, 0, W, D}, rules("flora"), flora_density, 1}, {"undergrowth", {0, 0, W, D}, rules("undergrowth"), under_density, 0}};
    std::vector<Region> list;
    for (const Spawn& s : spawns) {
      const std::string player = json::number_text(s.player);
      list.push_back({"base-" + player, "trigger", {s.at[0] - R0, s.at[1] - R0, s.at[0] + R0 + 1, s.at[1] + R0 + 1}, {"base", "player:" + player}, std::nullopt});
    }
    if (players > 1) list.push_back({"middle", "trigger", {middle_t[0] - 4, middle_t[1] - 4, middle_t[0] + 5, middle_t[1] + 5}, {"contested"}, std::nullopt});
    level_->regions = std::move(list);
    const double ts = t.tile_size;
    level_->markers.clear();
    if (!spawns.empty()) level_->markers.push_back({"camera-start", "camera", {(spawns[0].at[0] + 0.5) * ts, base_level * t.step_height, (spawns[0].at[1] + 0.5) * ts}, {"camera"}, Value(nullptr)});
    if (players > 1) level_->markers.push_back({"relic", "relic", {(middle_t[0] + 0.5) * ts, base_level * t.step_height, (middle_t[1] + 0.5) * ts}, {"objective"}, Value(nullptr)});
    level_->meta.set("ramps", ramps);
    level_->meta.set("bridges", static_cast<double>(bridges.size()));
    level_->meta.set("buildings", built);
    level_->meta.set("towns", static_cast<double>(town_at.size()));
    if (opts.world) opts.world->finish(*level_);
  }
};

LevelSteps::LevelSteps(GenerateOptions options) : run_(std::make_unique<Run>(std::move(options))) {}
LevelSteps::~LevelSteps() = default;
bool LevelSteps::done() const { return run_->stage >= STAGES.size(); }
std::string LevelSteps::next() {
  Run& r = *run_;
  if (STAGES[r.stage] == "world" && !r.opts.world) r.stage += 1;
  const std::string name(STAGES[r.stage]);
  switch (r.stage) {
    case 0: r.choices(); break;
    case 1: r.height(); break;
    case 2: r.types(); break;
    case 3: r.world_stage(); break;
    case 4: r.bases(); break;
    case 5: r.lakes_stage(); break;
    case 6: r.rivers_stage(); break;
    case 7: r.ramps_stage(); break;
    case 8: r.resources_stage(); break;
    case 9: r.roads_stage(); break;
    case 10: r.buildings(); break;
    default: r.finish(); break;
  }
  r.stage += 1;
  return name;
}
Generated LevelSteps::take() { return {std::move(run_->level_), std::move(run_->warnings)}; }

Generated generate_level(GenerateOptions options) {
  LevelSteps steps(std::move(options));
  while (!steps.done()) steps.next();
  return steps.take();
}

FairResult generate_fair(const GenerateOptions& options, const std::function<std::pair<bool, double>(const Level&)>& measure, double tries) {
  std::optional<FairResult> best;
  const std::optional<Value> locks = options.settings ? std::optional<Value>(options.settings->to_json()) : std::nullopt;
  for (double attempt = 0; attempt < tries; attempt += 1) {
    GenerateOptions o = options;
    if (locks) {
      o.settings = std::make_shared<Settings>();
      o.settings->load(*locks);
    }
    o.attempt = attempt;
    Generated r = generate_level(std::move(o));
    const auto [pass, spread] = measure(*r.level);
    const bool better = !best || spread < best->spread;
    if (better) best = FairResult{std::move(r), attempt, pass, spread};
    if (pass) break;
  }
  return std::move(*best);
}

}  // namespace keel::level
