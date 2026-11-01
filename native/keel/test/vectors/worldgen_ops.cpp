// The ops behind packages/worldgen: vectors/tools/worldgen-ops.ts, op for op. Chunks are asked for in reverse, and layers go through save and
// load before they're hashed, so an answer that matches shows both.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/terrain_palette.hpp"
#include "keel/worldgen.hpp"
#include "keel/worldgen_overworld.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::worldgen;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::string digest(const Value& v) { return s(sha256_hex(json::canonical(v))); }
Value parsed(const std::string& token) { return json::parse(s_of(token)); }
template <class T>
void append(std::vector<std::uint8_t>& out, const std::vector<T>& a) {
  const auto* p = reinterpret_cast<const std::uint8_t*>(a.data());
  out.insert(out.end(), p, p + a.size() * sizeof(T));
}
Tokens layers_out(const TileLayers& original) {
  const std::vector<std::uint8_t> saved = save_layers(original);
  const TileLayers L = load_layers(saved);
  std::vector<std::uint8_t> b;
  append(b, L.height);
  append(b, L.type);
  append(b, L.water);
  append(b, L.flags);
  append(b, L.dir);
  append(b, L.biome);
  append(b, L.light);
  append(b, L.under);
  append(b, L.ore);
  append(b, L.zone);
  return {sha(b), u(hash_layers(L, L.i0, L.j0, L.i0 + L.w, L.j0 + L.d))};
}
void add(Tokens& to, const Tokens& more) { to.insert(to.end(), more.begin(), more.end()); }
OverworldOptions options_of(const std::string& token) {
  OverworldOptions o;
  o.params = overworld_params_of(parsed(token));
  return o;
}
std::vector<NoiseSpec> noises() {
  std::vector<NoiseSpec> out(6);
  out[0].freq = 0.013;
  out[1].freq = 1.0 / 70;
  out[1].octaves = 5;
  out[1].gain = 0.45;
  out[1].lacunarity = 1.9;
  out[2].freq = 0.2;
  out[2].octaves = 2;
  out[2].ridged = true;
  out[3].freq = 0.05;
  out[3].value = true;
  out[3].octaves = 4;
  out[4].freq = 1.0 / 320;
  out[4].octaves = 4;
  out[4].warp = NoiseWarp{1.0 / 200, 60, std::nullopt};
  out[5].freq = 0.02;
  out[5].warp = NoiseWarp{0.01, 9, 3};
  return out;
}
template <class T>
Value json_list(const std::vector<T>& list) {
  json::Array a;
  for (const T& x : list) a.push_back(to_json(x));
  return Value(std::move(a));
}
Value placed_json(const std::vector<Placed>& list) {
  json::Array a;
  for (const Placed& p : list) a.push_back(to_json(*p));
  return Value(std::move(a));
}
template <class List>
std::string joined(const List& list) {
  std::string out;
  bool first = true;
  for (const auto& x : list) {
    if (!first) out += ',';
    first = false;
    out += std::to_string(x);
  }
  return out;
}

}  // namespace

void add_worldgen_ops(Table& t) {
  t["worldgen.seed"] = [](const Tokens& in) {
    const std::string seed = s_of(in.at(0)), label = s_of(in.at(1));
    double n = 0;
    try {
      n = seed.empty() ? 0 : std::stod(seed);
    } catch (const std::exception&) {
      n = std::nan("");
    }
    return Tokens{d(seed_of(seed, label)), d(seed_of(std::isnan(n) || n == 0 ? 7.5 : n, label))};
  };
  t["worldgen.noise"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const auto n = u(in.at(1));
    const std::vector<NoiseSpec> specs = noises();
    std::vector<double> out;
    for (unsigned long long k = 0; k < n; ++k) {
      const double x = (r() - 0.5) * 4000, z = (r() - 0.5) * 4000;
      const int sd = static_cast<int>(static_cast<std::uint32_t>(std::floor(r() * 4294967296.0)));
      out.push_back(hash_u32(std::floor(x), std::floor(z), sd));
      out.push_back(simplex2(x, z, sd));
      for (const NoiseSpec& spec : specs) {
        out.push_back(fbm(spec, x, z, sd));
        out.push_back(NoiseField(sd, spec)(x, z));
      }
    }
    return Tokens{sha(out)};
  };
  t["worldgen.rng"] = [](const Tokens& in) {
    Rng R(static_cast<int>(u(in.at(0))));
    std::vector<double> out, list;
    for (int i = 0; i < 20; ++i) list.push_back(i);
    for (unsigned long long k = 0, n = u(in.at(1)); k < n; ++k) {
      out.push_back(R.f());
      out.push_back(R.int_(-3, 40));
      out.push_back(R.between(-1, 9));
      out.push_back(R.chance(0.4) ? 1 : 0);
      out.push_back(R.pick(list));
      out.push_back(R.weighted(list, [](double x) { return std::fmod(x, 3) - 0.5; }));
    }
    return Tokens{sha(out), sha(R.shuffle(list))};
  };
  t["worldgen.data"] = [](const Tokens&) {
    const Biomes table = default_biome_table();
    json::Array biomes, surfaces, defs;
    for (const BiomeDef& b : default_biomes()) biomes.push_back(b.json);
    for (const BiomeDef& b : default_biomes()) {
      const terrain::SurfaceBiome sb = surface_biome_of(b);
      Value v(json::Object{});
      v.set("name", sb.name);
      if (const Value* x = b.json.find("surface"))
        for (const auto& [key, value] : x->as_object()) v.set(key, value);
      surfaces.push_back(std::move(v));
    }
    for (const auto& x : structures()) {
      Value v(json::Object{});
      v.set("id", x->id);
      v.set("spacing", x->spacing);
      v.set("separation", x->separation);
      v.set("radius", x->radius);
      v.set("salt", x->salt);
      if (x->biomes) {
        json::Array a;
        for (const std::string& b : *x->biomes) a.emplace_back(b);
        v.set("biomes", Value(std::move(a)));
      } else {
        v.set("biomes", nullptr);
      }
      v.set("maxRelief", *x->max_relief);
      v.set("chance", *x->chance);
      defs.push_back(std::move(v));
    }
    std::string ores, layers, draws;
    for (std::size_t i = 0; i < ORES.size(); ++i) ores += (i ? "," : "") + std::string(ORES[i]);
    for (std::size_t i = 0; i < FOLIAGE_LAYERS.size(); ++i) layers += (i ? "," : "") + std::string(name_of(FOLIAGE_LAYERS[i]));
    bool first = true;
    for (const double k : {0.5, 2.5, 3.0, 7.0}) {
      if (!first) draws += ';';
      first = false;
      const std::vector<FoliageLayer> list = draw_layers_for(k);
      for (std::size_t i = 0; i < list.size(); ++i) draws += (i ? "," : "") + std::string(name_of(list[i]));
    }
    return Tokens{digest(Value(std::move(biomes))), digest(json_list(default_acts())), digest(Value(std::move(surfaces))), digest(Value(std::move(defs))), s(ores), s(layers), s(draws)};
  };
  t["worldgen.table"] = [](const Tokens& in) {
    const Biomes table = default_biome_table();
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const std::string a = s_of(in.at(2));
    std::optional<BiomeSet> allowed;
    for (const ActDef& act : default_acts())
      if (act.id == a) allowed = table->allowed_for(act.biomes);
    const BiomeSet* set = allowed ? &*allowed : nullptr;
    std::vector<double> out;
    for (unsigned long long k = 0, n = u(in.at(1)); k < n; ++k) {
      Climate c;
      c.temperature = r() * 2 - 1;
      c.humidity = r() * 2 - 1;
      c.continentalness = r() * 2 - 1;
      c.erosion = r() * 2 - 1;
      c.weirdness = r() * 2 - 1;
      const std::optional<double> h = k % 3 == 0 ? std::nullopt : std::optional<double>(std::floor(r() * 14) - 2);
      const Nearest near = table->nearest(c, h, set);
      out.push_back(near.first);
      out.push_back(near.second);
      out.push_back(near.edge);
      for (const char* kind : {"ocean", "beach", "shore", "river", "underground"}) out.push_back(table->of_kind(kind, c.temperature, set));
    }
    return Tokens{sha(out)};
  };
  t["worldgen.layers"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)), options_of(in.at(1)));
    const int i0 = static_cast<int>(u(in.at(2))) - 1000, j0 = static_cast<int>(u(in.at(3))) - 1000;
    const TileLayers L = o.block(i0, j0, static_cast<int>(u(in.at(4))), static_cast<int>(u(in.at(5))));
    TileLayers a = create_layers(L.i0 + 3, L.j0 - 2, 12, 9, *o.types(), "sand", 2);
    const int n = blit(L, a, [](int k) { return k % 3 != 1; });
    const TileLayers c = crop_layers(L, L.i0 + 2, L.j0 + 1, 7, 6, *o.types());
    ToTerrainOptions to;
    to.chunk = 8;
    const terrain::Terrain tt = to_terrain(L, to);
    terrain::TerrainSpec spec;
    spec.width = 20;
    spec.depth = 16;
    spec.chunk = 8;
    spec.types = o.types();
    terrain::Terrain t2(spec);
    Tokens out = layers_out(a);
    out.push_back(u(static_cast<unsigned long long>(n)));
    add(out, layers_out(c));
    add(out, {sha(tt.height), sha(tt.type), sha(tt.water), sha(tt.flags), sha(tt.dir)});
    const int w1 = write_terrain(L, t2);
    add(out, {u(static_cast<unsigned long long>(w1)), sha(t2.height), sha(t2.type), sha(t2.water), sha(t2.flags), sha(t2.dir), u(t2.version())});
    out.push_back(u(static_cast<unsigned long long>(write_terrain(L, t2, [](int k) { return k % 2 == 0; }))));
    return out;
  };
  t["worldgen.column"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)), options_of(in.at(1)));
    Draw r = drawer(77);
    std::vector<double> out;
    for (unsigned long long k = 0, n = u(in.at(2)); k < n; ++k) {
      const double i = std::floor(r() * 3000) - 1500, j = std::floor(r() * 3000) - 1500;
      const Column c = o.column(i, j);
      for (const double v : {c.climate.temperature, c.climate.humidity, c.climate.continentalness, c.climate.erosion, c.climate.weirdness, c.raw, static_cast<double>(c.height), static_cast<double>(c.water), static_cast<double>(c.biome), static_cast<double>(c.type), static_cast<double>(c.river), c.edge}) out.push_back(v);
    }
    return Tokens{sha(out)};
  };
  t["worldgen.block"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)), options_of(in.at(1)));
    const int a = static_cast<int>(u(in.at(2))) - 1000, b = static_cast<int>(u(in.at(3))) - 1000, W = static_cast<int>(u(in.at(4))), H = static_cast<int>(u(in.at(5)));
    BlockSteps steps(o, a, b, W, H);
    std::string stages;
    while (!steps.done()) {
      if (!stages.empty()) stages += ',';
      stages += std::string(steps.next());
    }
    const TileLayers L = steps.take();
    if (*shared_block(o, a, b, W, H) != L) throw std::runtime_error("a block in steps isn't the whole");
    const auto held = shared_block(o, a, b, W, H);
    if (held != shared_block(o, a, b, W, H)) throw std::runtime_error("two pointers for one block");
    Tokens out = layers_out(L);
    add(out, {digest(json_list(o.things_in(a, b, a + W, b + H))), digest(placed_json(o.structures_near(a, b, a + W, b + H))), s(stages)});
    return out;
  };
  t["worldgen.chunks"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)), options_of(in.at(1)));
    const int n = static_cast<int>(u(in.at(3)));
    std::vector<std::array<int, 2>> list;
    std::stringstream parts(s_of(in.at(2)));
    std::string item;
    while (std::getline(parts, item, ';')) {
      const std::size_t c = item.find(',');
      list.push_back({std::stoi(item.substr(0, c)), std::stoi(item.substr(c + 1))});
    }
    std::vector<Tokens> done(list.size());
    for (std::size_t q = list.size(); q-- > 0;) done[q] = layers_out(o.block(list[q][0] * n, list[q][1] * n, n, n));
    Tokens out;
    for (const Tokens& x : done) add(out, x);
    return out;
  };
  t["worldgen.structure"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)), options_of(in.at(1)));
    const std::string kind = s_of(in.at(2));
    const int i0 = static_cast<int>(u(in.at(3))) - 2000, j0 = static_cast<int>(u(in.at(4))) - 2000, i1 = static_cast<int>(u(in.at(5))) - 2000, j1 = static_cast<int>(u(in.at(6))) - 2000;
    Placed st;
    for (const Placed& p : o.structures_near(i0, j0, i1, j1))
      if (p->def->id == kind) {
        st = p;
        break;
      }
    if (!st) return Tokens{s("none")};
    // (Asked for by name: the part alone.)
    const std::optional<TileLayers> L = o.structure_alone(st->id);
    if (!L) throw std::runtime_error("a structure that stands wasn't found alone");
    TileLayers m = create_layers(st->rect[0], st->rect[1], st->rect[2] - st->rect[0], st->rect[3] - st->rect[1], *o.types());
    stamp_structure(*st, m, *o.types());
    Tokens out{s(st->id), digest(to_json(*st))};
    add(out, layers_out(*L));
    add(out, layers_out(m));
    return out;
  };
  t["worldgen.scatter"] = [](const Tokens& in) {
    const std::string seed = s_of(in.at(0));
    const Overworld o(seed, options_of(in.at(1)));
    const Value q = parsed(in.at(6));
    const int a = static_cast<int>(u(in.at(2))) - 1000, b = static_cast<int>(u(in.at(3))) - 1000, W = static_cast<int>(u(in.at(4))), H = static_cast<int>(u(in.at(5)));
    const TileLayers L = o.block(a - 4, b - 4, W + 8, H + 8);
    ScatterOptions so;
    so.seed = seed;
    so.table = o.table();
    so.types = o.types();
    if (const Value* x = q.find("tileSize")) so.tile_size = x->as_number();
    if (const Value* x = q.find("density")) so.density = x->as_number();
    if (const Value* x = q.find("layers")) {
      std::vector<FoliageLayer> list;
      for (const Value& v : x->as_array()) list.push_back(*foliage_layer_named(v.as_string()));
      so.layers = list;
    }
    if (const Value* x = q.find("exclude"); x && x->as_bool()) so.exclude = [](int i, int j) { return (i + j) % 5 == 0; };
    if (const Value* x = q.find("swap")) {
      const int swap = o.table()->index(x->as_string());
      so.biome_of = [swap](int i, int, int bm) { return i % 2 ? swap : bm; };
    }
    const double ts = so.tile_size;
    return Tokens{digest(json_list(scatter_in(L, {a * ts, b * ts, (a + W) * ts, (b + H) * ts}, so)))};
  };
  t["worldgen.reskin"] = [](const Tokens& in) {
    const Overworld o(s_of(in.at(0)));
    TileLayers L = o.block(static_cast<int>(u(in.at(1))) - 1000, static_cast<int>(u(in.at(2))) - 1000, static_cast<int>(u(in.at(3))), static_cast<int>(u(in.at(4))));
    const std::string to = s_of(in.at(5));
    ReskinOptions ro;
    ro.keep_paved = u(in.at(6)) == 1;
    const int n = reskin(L, *o.table(), *o.types(), to, [](int i, int j) { return (i ^ j) % 7 != 3; }, ro);
    Tokens out{u(static_cast<unsigned long long>(n))};
    add(out, layers_out(L));
    out.push_back(u(static_cast<unsigned long long>(ground_type_at(*o.table(), *o.types(), o.table()->index(to), 12, -9, 4242))));
    return out;
  };
  t["worldgen.paint"] = [](const Tokens& in) {
    OverworldOptions oo;
    oo.params.only = "plains";
    oo.params.land = 1;
    oo.params.rivers = 0;
    oo.params.lakes = 0;
    oo.params.structures = false;
    const Overworld o(s_of(in.at(0)), oo);
    const TileLayers L = o.block(0, 0, 48, 40);
    ToTerrainOptions to;
    to.chunk = 8;
    terrain::Terrain tt = to_terrain(L, to);
    std::vector<std::uint8_t> map = L.biome;
    BiomePainter p(tt, map, o.table(), "paint-1");
    std::vector<int> tiles;
    for (int i = 0; i < 30; ++i) tiles.push_back(20 * 48 + 10 + i);
    const std::string biome = s_of(in.at(1));
    const std::vector<int> c0 = p.paint(tiles, biome);
    SpreadOptions a;
    a.steps = static_cast<int>(u(in.at(2)));
    a.rate = d(in.at(3));
    const std::vector<int> taken = p.spread(biome, a);
    SpreadOptions b;
    b.steps = 2;
    b.seeds = {5, 900};
    b.limit = 40;
    const std::vector<int> more = p.spread(biome, b);
    return Tokens{s(joined(c0)), s(joined(taken)), s(joined(more)), u(static_cast<unsigned long long>(p.count(biome))), sha(map), sha(tt.type)};
  };
  t["worldgen.season"] = [](const Tokens& in) {
    const terrain::GroundPalette p = season_palette_for(*terrain::default_terrain_table(), *default_biome_table(), s_of(in.at(0)));
    std::vector<double> flat;
    for (const auto& c : p.colours)
      for (const auto x : c) flat.push_back(x);
    return Tokens{sha(flat), s(p.key), u(static_cast<unsigned long long>(p.colours.size()))};
  };
  t["worldgen.profile"] = [](const Tokens& in) { return Tokens{s(foliage_profile(s_of(in.at(0)), s_of(in.at(1))))}; };
}

}  // namespace keel::vectors
