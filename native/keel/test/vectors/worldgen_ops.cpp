// The ops behind packages/worldgen: vectors/tools/worldgen-ops.ts, op for op. Chunks are asked for in reverse, and layers go through save and
// load before they're hashed, so an answer that matches shows both.
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/codec.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/terrain_palette.hpp"
#include "keel/worldgen.hpp"
#include "keel/worldgen_crawl.hpp"
#include "keel/worldgen_dungeon.hpp"
#include "keel/worldgen_overworld.hpp"
#include "keel/worldgen_pipeline.hpp"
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

Tokens wfc_out(const WfcResult& r) { return {sha(r.grid), u(r.ok ? 1 : 0), s(r.reason), u(static_cast<unsigned long long>(r.contradictions)), u(static_cast<unsigned long long>(r.backtracks)), u(static_cast<unsigned long long>(r.decisions))}; }
Value tile_json(const WfcTile& t) {
  Value v(json::Object{});
  json::Array edges, rows;
  for (const std::string& e : t.edges) edges.emplace_back(e);
  for (const std::string& r : t.rows) rows.emplace_back(r);
  v.set("name", t.name);
  v.set("weight", t.weight);
  v.set("edges", Value(std::move(edges)));
  v.set("rows", Value(std::move(rows)));
  return v;
}
Value tiles_json(const std::vector<WfcTile>& list) {
  json::Array a;
  for (const WfcTile& t : list) a.push_back(tile_json(t));
  return Value(std::move(a));
}

DungeonDressing dress_of(const Tokens& in, const Value& opts) {
  const Dungeon x = generate_dungeon(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))), dungeon_params_of(parsed(in.at(3))));
  return dress_dungeon(x, crawl_theme(s_of(in.at(4))), dress_options_of(opts));
}
Tokens scene_out(const DungeonDressing& S, bool all) {
  const auto held = shared_scene(S, all);
  if (held != shared_scene(S, all)) throw std::runtime_error("two pointers for one scene");
  std::size_t quads = 0;
  std::vector<std::int32_t> ids{-1};
  for (const DressedRoom& r : S.rooms) ids.push_back(r.id);
  for (const int id : ids) quads += scene_part(*held, id).size();
  if (quads != held->quads.size()) throw std::runtime_error("parts aren't the whole");
  const DungeonScene c = scene_of(json::parse(json::canonical(to_json(*held))));  // (Saved and reloaded.)
  std::vector<std::uint8_t> walks;
  for (double z = -1; z < c.d * c.tile + 1; z += 0.37)
    for (double x = -1; x < c.w * c.tile + 1; x += 0.37) walks.push_back(walkable_at(c, x, z) ? 1 : 0);
  const Value saved = to_json(c);
  return {sha(c.fine), sha(c.height), sha(c.walk), sha(c.quads), u(static_cast<unsigned long long>(c.count)), digest(saved["flames"]), digest(saved["doors"]), digest(Value(c.abyss)), digest(c.stats), sha(walks)};
}
Value mask_head(const LightMask& m) { return Value(json::Array{m.size, m.x0, m.z0}); }


Tokens map_out(const WorldMap& original) {
  const WorldMap m = world_map_of(to_json(original), original.types);
  Tokens out = layers_out(m);
  json::Array things, regions;
  for (const WorldThing& t : m.things) things.push_back(to_json(t));
  for (const MapRegion& r : m.regions) regions.push_back(to_json(r));
  out.push_back(digest(Value(std::move(things))));
  out.push_back(digest(Value(std::move(regions))));
  out.push_back(digest(m.meta));
  return out;
}
std::string bytes_sha(std::span<const std::uint8_t> b) { return s(sha256_hex(b)); }
std::string failure(const std::function<void()>& f) {
  try {
    f();
    return "ok";
  } catch (const std::exception& e) {
    return e.what();
  }
}
Tokens baked_out(const WorldBaker& b) {
  Tokens out;
  for (const WorldLayerToDraw& x : b.layers()) {
    out.push_back(s(x.key));
    out.push_back(sha(x.layer->data()));
    out.push_back(d(x.chunk));
    out.push_back(d(x.k));
  }
  return out;
}
Tokens baker_stats(const WorldBaker& b) {
  const WorldBakerStats st = b.stats();
  return {u(st.generated), u(st.baked), u(st.queued), u(st.layers), u(st.painted)};
}
Value tiles_json(const std::vector<std::array<int, 2>>& list) {
  json::Array a;
  for (const auto& [x, y] : list) a.push_back(Value(json::Array{Value(x), Value(y)}));
  return Value(std::move(a));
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
  t["worldgen.wfc.tiles"] = [](const Tokens&) {
    const std::vector<WfcPattern> p{{"a", {"ab", "cd"}, 2, true}, {"b", {"aa", "aa"}, 3, true}};
    return Tokens{digest(tiles_json(dungeon_tiles())), digest(tiles_json(town_tiles())), digest(tiles_json(edge_tiles(p)))};
  };
  t["worldgen.wfc.tiled"] = [](const Tokens& in) {
    WfcOptions o;
    o.width = static_cast<int>(u(in.at(1)));
    o.height = static_cast<int>(u(in.at(2)));
    o.seed = seed_of(s_of(in.at(0)), "wfc");
    if (u(in.at(3))) o.steps = static_cast<int>(u(in.at(3)));
    return wfc_out(solve_wfc(tiled_model(u(in.at(4)) ? town_tiles() : dungeon_tiles()), o));
  };
  t["worldgen.wfc.overlap"] = [](const Tokens& in) {
    std::vector<std::uint8_t> list;
    std::stringstream parts(s_of(in.at(1)));
    std::string item;
    while (std::getline(parts, item, ',')) list.push_back(static_cast<std::uint8_t>(std::stoi(item)));
    OverlapOptions oo;
    oo.N = static_cast<int>(u(in.at(4)));
    oo.symmetry = static_cast<int>(u(in.at(5)));
    oo.periodic = u(in.at(6)) == 1;
    const WfcModel m = overlapping_model(list, static_cast<int>(u(in.at(2))), static_cast<int>(u(in.at(3))), oo);
    std::string names;
    for (std::size_t i = 0; i < m.names.size(); ++i) names += (i ? "," : "") + m.names[i];
    json::Array patterns;
    for (const auto& p : m.patterns) {
      json::Array one;
      for (const std::uint8_t x : p) one.emplace_back(static_cast<int>(x));
      patterns.emplace_back(std::move(one));
    }
    WfcOptions o;
    o.width = static_cast<int>(u(in.at(7)));
    o.height = static_cast<int>(u(in.at(8)));
    o.seed = seed_of(s_of(in.at(0)), "wfc");
    Tokens out{u(static_cast<unsigned long long>(m.count)), s(names), sha(m.weights), digest(Value(std::move(patterns)))};
    add(out, wfc_out(solve_wfc(m, o)));
    return out;
  };
  t["worldgen.wfc.fail"] = [](const Tokens& in) {
    const std::vector<WfcTile> list{{"a", 1, {"x", "y", "z", "w"}, {}}, {"b", 1, {"p", "q", "r", "s"}, {}}};
    WfcOptions a;
    a.width = 4;
    a.height = 4;
    a.seed = 3;
    Tokens out = wfc_out(solve_wfc(tiled_model(list), a));
    WfcOptions b;
    b.width = 12;
    b.height = 9;
    b.seed = seed_of(s_of(in.at(0)), "wfc");
    b.steps = 5;
    b.constrain = [](int x, int y) -> std::optional<std::vector<int>> {
      if (x == 0 && y == 0) return std::vector<int>{1};
      return std::nullopt;
    };
    add(out, wfc_out(solve_wfc(tiled_model(town_tiles()), b)));
    return out;
  };
  t["worldgen.wfc.dungeon"] = [](const Tokens& in) { return Tokens{sha(wfc_dungeon_cells(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2)))))}; };
  t["worldgen.wfc.town"] = [](const Tokens& in) {
    const WfcTown town = wfc_town(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))));
    std::string plan;
    for (std::size_t i = 0; i < town.plan.size(); ++i) plan += (i ? "/" : "") + town.plan[i];
    Tokens out{s(plan)};
    add(out, wfc_out(town.result));
    return out;
  };
  t["worldgen.data2"] = [](const Tokens&) {
    Value props(json::Object{});
    for (const char c : std::string("bsatwcuxyhizlqknmgfv")) props.set(std::string(1, c), template_prop(c));
    Value th(json::Object{});
    for (const auto& [name, x] : themes()) th.set(name, to_json(x));
    return Tokens{digest(json_list(room_templates())), digest(props), digest(th)};
  };
  t["worldgen.yaw"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out;
    for (unsigned long long k = 0, n = u(in.at(1)); k < n; ++k) out.push_back(wrap_yaw((r() - 0.5) * 40));
    return Tokens{sha(out)};
  };
  t["worldgen.dungeon"] = [](const Tokens& in) {
    const int W = static_cast<int>(u(in.at(1))), H = static_cast<int>(u(in.at(2)));
    const Value params = parsed(in.at(3));
    const auto first = shared_dungeon(s_of(in.at(0)), W, H, params);
    if (first != shared_dungeon(s_of(in.at(0)), W, H, params)) throw std::runtime_error("two pointers for one dungeon");
    DungeonSteps steps(s_of(in.at(0)), W, H, dungeon_params_of(params));
    while (!steps.done()) steps.next();
    const Dungeon stepped = steps.take();
    if (json::canonical(to_json(stepped)) != json::canonical(to_json(*first))) throw std::runtime_error("steps aren't the whole");
    const Dungeon x = dungeon_of(to_json(*first));  // (Saved and reloaded.)
    LayerOptions lo;
    lo.i0 = 3;
    lo.j0 = -2;
    lo.level = 2;
    lo.theme = &theme_named(s_of(in.at(4)));
    lo.biome = 4;
    const DungeonLayers dl = dungeon_layers(x, *terrain::default_terrain_table(), lo);
    Tokens out{digest(to_json(x)), digest(to_json(check_dungeon(x))), sha(distances(x.cells, W, H, x.start))};
    add(out, layers_out(dl.layers));
    add(out, {digest(json_list(dl.things)), s(json::number_text(x.stats["attempt"].as_number()))});
    return out;
  };
  t["worldgen.room"] = [](const Tokens& in) {
    const Dungeon x = generate_dungeon(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))), dungeon_params_of(parsed(in.at(3))));
    Tokens out;
    for (const Room& r : x.rooms) {
      out.push_back(u(static_cast<unsigned long long>(r.id)));
      add(out, layers_out(room_alone(x, *terrain::default_terrain_table(), r.id)));
    }
    return out;
  };
  t["worldgen.crawl"] = [](const Tokens&) {
    Value th(json::Object{});
    for (const auto& [name, x] : crawl_themes()) th.set(name, to_json(x));
    json::Array acts;
    for (const std::string_view a : CRAWL_ACTS) acts.emplace_back(a);
    Value rules(json::Object{});
    for (const auto& [name, r] : dungeon_prop_rules()) {
      Value v(json::Object{});
      v.set("radius", r.radius);
      v.set("place", r.place);
      v.set("block", r.block);
      v.set("destructible", r.destructible);
      v.set("openable", r.openable);
      v.set("light", r.light ? Value(*r.light) : Value());
      if (r.back) v.set("back", true);
      rules.set(name, std::move(v));
    }
    Tokens out{digest(th), digest(Value(std::move(acts))), digest(rules)};
    for (const std::string_view a : CRAWL_ACTS) out.push_back(sha(crawl_palette(crawl_theme(a)).rgba));
    json::Array ramp;
    RampSpec spec;
    spec.h = 40;
    spec.c = 0.1;
    spec.L = {0.2, 0.8};
    for (const RGB& c : crawl_ramp(spec, 5)) ramp.emplace_back(json::Array{c[0], c[1], c[2]});
    out.push_back(digest(Value(std::move(ramp))));
    return out;
  };
  t["worldgen.dress"] = [](const Tokens& in) {
    const Dungeon x = generate_dungeon(s_of(in.at(0)), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))), dungeon_params_of(parsed(in.at(3))));
    const Value opts = parsed(in.at(5));
    const auto first = shared_dressing(x, s_of(in.at(4)), opts);
    if (first != shared_dressing(x, s_of(in.at(4)), opts)) throw std::runtime_error("two pointers for one dressing");
    DressSteps steps(x, crawl_theme(s_of(in.at(4))), dress_options_of(opts));
    int ran = 0;
    while (!steps.done()) {
      steps.next();
      ran += 1;
    }
    if (ran != static_cast<int>(first->rooms.size()) + 11) throw std::runtime_error("a dressing's steps are its stages and rooms");
    const DungeonDressing stepped = steps.take();
    if (json::canonical(to_json(stepped)) != json::canonical(to_json(*first))) throw std::runtime_error("steps aren't the whole");
    const DungeonDressing back = dressing_of(to_json(*first));  // (Saved and reloaded.)
    return Tokens{digest(to_json(back))};
  };
  t["worldgen.dress.room"] = [](const Tokens& in) {
    const DungeonDressing S = dress_of(in, parsed(in.at(5)));
    Tokens out;
    for (const DressedRoom& r : S.rooms) {
      out.push_back(u(static_cast<unsigned long long>(r.id)));
      out.push_back(s(room_part_name(r)));
      out.push_back(digest(dressed_room_alone(S, r.id)));
    }
    return out;
  };
  t["worldgen.scene"] = [](const Tokens& in) { return scene_out(dress_of(in, parsed(in.at(5))), u(in.at(6)) == 1); };
  t["worldgen.light"] = [](const Tokens& in) {
    const DungeonDressing S = dress_of(in, Value(json::Object{}));
    const DungeonScene c = build_dungeon_scene(S);
    Tokens out;
    for (std::size_t n = 0; n < std::min<std::size_t>(6, S.lights.size()); ++n) {
      const DressedLight& L = S.lights[n];
      const LightMask m = light_mask(c, L.x, L.z, L.radius);
      out.push_back(digest(mask_head(m)));
      out.push_back(sha(m.data));
    }
    const LightMask hero = light_mask(c, (S.start[0] + 0.5) * S.tile, (S.start[1] + 0.5) * S.tile, 4.6);
    out.push_back(digest(mask_head(hero)));
    out.push_back(sha(hero.data));
    return out;
  };
  t["worldgen.fog"] = [](const Tokens& in) {
    const DungeonDressing S = dress_of(in, Value(json::Object{}));
    Fog F(S, static_cast<double>(u(in.at(5))), static_cast<double>(u(in.at(6))) / 100);
    Tokens out;
    const auto state = [&] {
      out.push_back(sha(F.shown));
      out.push_back(sha(F.seen));
      out.push_back(u(static_cast<unsigned long long>(F.seen_count)));
      out.push_back(u(static_cast<unsigned long long>(F.visible_count)));
    };
    F.look((S.start[0] + 0.5) * S.tile, (S.start[1] + 0.5) * S.tile);
    state();
    for (int k = 0; k < 12; ++k) out.push_back(u(F.ease(0.05) ? 1 : 0));
    state();
    F.look((S.exit[0] + 0.5) * S.tile, (S.exit[1] + 0.5) * S.tile, [&S](int c) { return c >= 0 && static_cast<std::size_t>(c) < S.cells.size() && S.cells[static_cast<std::size_t>(c)] == kLocked; });
    for (int k = 0; k < 6; ++k) out.push_back(u(F.ease(0.4) ? 1 : 0));
    state();
    F.look(-5, -5);
    F.ease(1);
    state();
    F.reveal_all();
    state();
    return out;
  };
  t["worldgen.runner"] = [](const Tokens& in) {
    const Runner made = generate_runner(s_of(in.at(0)), runner_params_of(parsed(in.at(1))));
    const Runner R = runner_of(to_json(made));  // (Saved and reloaded.)
    DressOptions o;
    o.seed = s_of(in.at(0));
    Tokens out{digest(to_json(R))};
    add(out, scene_out(dress_dungeon(R.dungeon, crawl_theme(s_of(in.at(2))), o), false));
    return out;
  };
  t["worldgen.recipe"] = [](const Tokens& in) {
    const WorldRecipe r = define_recipe(parsed(in.at(0)));
    const std::vector<std::uint8_t> bytes = encode_recipe(r.json);
    return Tokens{digest(r.json), sha(bytes), digest(decode_recipe(bytes))};
  };
  t["worldgen.recipe_bad"] = [](const Tokens& in) { return Tokens{s(failure([&] { define_recipe(parsed(in.at(0))); }))}; };
  t["worldgen.schema"] = [](const Tokens&) {
    Tokens out;
    for (const schema::Type* x : {&biome_table_schema(), &world_recipe_schema(), &tileset_rules_schema(), &room_templates_schema()}) {
      out.push_back(sha(schema::encode_schema(*x)));
      out.push_back(s(schema::schema_id(*x)));
    }
    return out;
  };
  t["worldgen.codec"] = [](const Tokens& in) {
    json::Array biomes, rooms;
    for (const BiomeDef& b : default_biomes()) biomes.push_back(b.json);
    for (const RoomTemplate& r : room_templates()) rooms.push_back(to_json(r));
    const Value bv(std::move(biomes)), rv(std::move(rooms));
    const auto a = encode_biomes(bv), b = encode_rooms(rv), c = encode_tileset(parsed(in.at(0)));
    return Tokens{sha(a), digest(decode_biomes(a)), sha(b), digest(decode_rooms(b)), sha(c), digest(decode_tileset(c))};
  };
  t["worldgen.mask"] = [](const Tokens& in) {
    const WorldMap m = run_pipeline(define_recipe(parsed(in.at(0))));
    const Value spec = parsed(in.at(1));
    const Rect box{static_cast<int>(u(in.at(3))), static_cast<int>(u(in.at(4))), static_cast<int>(u(in.at(5))), static_cast<int>(u(in.at(6)))};
    const MaskFn f = mask_fn(spec, s_of(in.at(2)), m, *default_biome_table());
    std::vector<std::uint8_t> bits;
    for (int j = box[1]; j < box[3]; ++j)
      for (int i = box[0]; i < box[2]; ++i) bits.push_back(f(i, j) ? 1 : 0);
    Tokens out{sha(bits)};
    for (const int x : mask_bounds(spec, box)) out.push_back(d(x));
    return out;
  };
  t["worldgen.stages"] = [](const Tokens&) {
    Tokens out;
    for (const std::string& x : stage_kinds()) out.push_back(s(x));
    for (const std::string& x : stage_kinds()) out.push_back(s(stage_of(x)->describe));
    for (const std::string& x : stage_kinds()) out.push_back(u(stage_of(x)->local ? 1 : 0));
    return out;
  };
  t["worldgen.templates"] = [](const Tokens& in) {
    Tokens out;
    for (const RoomTemplate* r : choose_templates(template_pool(std::nullopt), parsed(in.at(0)))) out.push_back(s(r->id));
    return out;
  };
  t["worldgen.pipeline"] = [](const Tokens& in) {
    const WorldRecipe r = define_recipe(parsed(in.at(0)));
    PipelineSteps steps(r);
    std::size_t n = 0;
    while (!steps.done()) {
      if (steps.next() != r.stages.at(n).id) throw std::runtime_error("a step ran out of order");
      n += 1;
    }
    const WorldMap m = steps.take();
    const std::shared_ptr<const WorldMap> one = shared_world(r), two = shared_world(r);
    if (one != two) throw std::runtime_error("one recipe made two worlds");
    if (map_out(*one) != map_out(m)) throw std::runtime_error("stepped and whole differ");
    return map_out(m);
  };
  t["worldgen.region"] = [](const Tokens& in) {
    const WorldMap m = run_pipeline(define_recipe(parsed(in.at(0))));
    Tokens out;
    for (const MapRegion& r : m.regions) {
      out.push_back(s(r.id));
      add(out, layers_out(region_alone(m, r.id)));
    }
    return out;
  };
  t["worldgen.stream"] = [](const Tokens& in) {
    const int n = static_cast<int>(u(in.at(1)));
    const WorldRecipe r = define_recipe(parsed(in.at(0)));
    WorldStream st(r);
    std::vector<WorldChunk> got;
    for (int k = n - 1; k >= 0; --k) got.push_back(st.chunk(k - 1, 1 - k));
    Tokens out{u(st.chunk_size())};
    for (int k = n - 1; k >= 0; --k) {
      const WorldChunk& c = got[static_cast<std::size_t>(k)];
      add(out, map_out(c.layers));
      json::Array things;
      for (const WorldThing& x : c.things) things.push_back(to_json(x));
      out.push_back(digest(Value(std::move(things))));
    }
    return out;
  };
  t["worldgen.world_level"] = [](const Tokens& in) {
    WorldLevelOptions o;
    o.players = static_cast<int>(u(in.at(1)));
    const WorldLevel r = generate_world_level(define_recipe(parsed(in.at(0))), o);
    Tokens out = map_out(r.map);
    const Value doc = r.level->to_document();
    for (const auto& [key, x] : doc.as_object()) {
      out.push_back(s(key));
      out.push_back(digest(x));
    }
    return out;
  };
  t["worldgen.surface"] = [](const Tokens& in) {
    const WorldMap m = run_pipeline(define_recipe(parsed(in.at(0))));
    const WorldSurface r = world_surface(m, *default_biome_table());
    return Tokens{s(r.palette.key), s(r.surface.key)};
  };
  t["worldgen.interior"] = [](const Tokens& in) {
    const Value act = parsed(in.at(2));
    return Tokens{digest(interior_recipe(s_of(in.at(0)), parsed(in.at(1)), act.is_null() ? std::nullopt : std::optional<std::string>(act.as_string()), d(in.at(3))))};
  };
  t["worldgen.pack"] = [](const Tokens& in) {
    const Value v = parsed(in.at(0));
    WorldPack p;
    p.id = v["id"].as_string();
    p.version = v["version"].as_string();
    if (const Value* x = v.find("biomes"))
      for (const Value& b : x->as_array()) p.biomes.push_back(biome_of(b));
    if (const Value* x = v.find("tilesets"))
      for (const Value& b : x->as_array()) p.tilesets.push_back(b);
    if (const Value* x = v.find("rooms"))
      for (const Value& b : x->as_array()) p.rooms.push_back(room_template_of(b));
    if (const Value* x = v.find("acts"))
      for (const Value& b : x->as_array()) p.acts.push_back(act_of(b));
    try {
      p = define_world_pack(std::move(p));
    } catch (const std::exception& e) {
      return Tokens{s(e.what())};
    }
    const std::array<WorldPack, 1> packs{p};
    const WorldContent o = world_options(packs);
    Tokens out{s("ok")};
    for (const std::string& x : p.contracts()) out.push_back(s(x));
    out.push_back(digest(world_pack_manifest(p, "A title")));
    json::Array a, b, c, ts;
    for (const BiomeDef& x : *o.options.biomes) a.emplace_back(x.id);
    for (const ActDef& x : *o.options.acts) b.emplace_back(x.id);
    for (const RoomTemplate& x : *o.options.templates) c.emplace_back(x.id);
    for (const Value& x : o.tilesets) ts.push_back(x);
    out.push_back(digest(Value(std::move(a))));
    out.push_back(digest(Value(std::move(b))));
    out.push_back(digest(Value(std::move(c))));
    out.push_back(digest(Value(std::move(ts))));
    return out;
  };
  t["worldgen.baker"] = [](const Tokens& in) {
    const Value v = parsed(in.at(1)), f = parsed(in.at(2));
    terrain::PlanView view;
    view.yaw = v["yaw"].as_number();
    view.pitch = v["pitch"].as_number();
    view.pixels_per_metre = v["k"].as_number();
    view.center = {v["center"][std::size_t{0}].as_number(), v["center"][std::size_t{1}].as_number(), v["center"][std::size_t{2}].as_number()};
    view.width = v["width"].as_number();
    view.height = v["height"].as_number();
    WorldBakerOptions o;
    o.stream = std::make_shared<WorldStream>(define_recipe(parsed(in.at(0))));
    if (f.is_number()) o.floor = f.as_number();
    o.prefetch = 0;
    const int size = o.stream->chunk_size();
    WorldBaker b(std::move(o));
    const std::vector<std::array<int, 2>> planned = b.plan(view);
    Tokens out{digest(tiles_json(planned))};
    add(out, baker_stats(b));
    add(out, baked_out(b));
    b.bake(1e9);
    out.push_back(u(b.ready() ? 1 : 0));
    add(out, baker_stats(b));
    add(out, baked_out(b));
    const std::array<int, 2> c = planned.at(0);
    std::vector<std::array<int, 2>> tiles;
    for (int q = 0; q < 6; ++q) tiles.push_back({c[0] * size + q + 3, c[1] * size + 5});
    const std::vector<std::array<int, 2>> touched = b.paint(tiles, "desert");
    out.push_back(digest(tiles_json(touched)));
    out.push_back(d(b.biome_at(tiles[0][0], tiles[0][1])));
    out.push_back(d(b.biome_at(c[0] * size + 20, c[1] * size + 20)));
    out.push_back(u(b.ready() ? 1 : 0));
    b.bake(1e9);
    out.push_back(u(b.ready() ? 1 : 0));
    add(out, baker_stats(b));
    add(out, baked_out(b));
    WorldChunkState& again = b.chunk(c[0], c[1]);
    out.push_back(u(static_cast<unsigned long long>(again.version)));
    out.push_back(u(again.hash));
    add(out, layers_out(again.layers));
    json::Array things;
    for (const WorldThing& x : again.things) things.push_back(to_json(x));
    out.push_back(digest(Value(std::move(things))));
    return out;
  };
  t["worldgen.profile"] = [](const Tokens& in) { return Tokens{s(foliage_profile(s_of(in.at(0)), s_of(in.at(1))))}; };
}

}  // namespace keel::vectors
