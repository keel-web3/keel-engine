// The ops behind packages/tiles: vectors/tools/tiles-ops.ts, op for op. Grids, atlases and surfaces go through save and load, so a
// matching answer shows both; a tile paints alone where the TS reads it from the whole atlas.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/lit_shader.hpp"
#include "keel/sha256.hpp"
#include "keel/tiles.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::tiles;
using namespace keel::lit;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::string sha_text(std::string_view t) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size()))); }

struct GridSpec {
  int width, depth, edits;
  std::uint32_t seed;
  std::vector<std::string> materials;
};
GridSpec grid_spec(const Value& v) {
  GridSpec g{static_cast<int>(v["width"].as_number()), static_cast<int>(v["depth"].as_number()), static_cast<int>(v["edits"].as_number()), static_cast<std::uint32_t>(v["seed"].as_number()), {}};
  for (const Value& m : v["materials"].as_array()) g.materials.push_back(m.as_string());
  return g;
}
std::shared_ptr<TileGrid> grid_of(const GridSpec& spec) {
  TileGrid g(spec.width, spec.depth, spec.materials, static_cast<int>(spec.materials.size()) - 1);
  Draw r = drawer(spec.seed);
  g.fill(0);
  for (int m = 1; m < static_cast<int>(spec.materials.size()); m += 1) {
    const double cx = r() * spec.width, cz = r() * spec.depth, rad = 2 + r() * spec.width * 0.4;
    g.paint(m % 2 == 0 ? MaterialRef(spec.materials[m]) : MaterialRef(m), [&](double x, double z) { return (x - cx) * (x - cx) + (z - cz) * (z - cz) < rad * rad; });
  }
  for (int i = 0; i < spec.edits; i += 1) {
    const int x = static_cast<int>(std::floor(r() * (spec.width + 4))) - 2, z = static_cast<int>(std::floor(r() * (spec.depth + 4))) - 2, m = static_cast<int>(std::floor(r() * static_cast<double>(spec.materials.size())));
    g.set(x, z, m);
  }
  return std::make_shared<TileGrid>(TileGrid::load(g.save()));
}
PaintOptions paint_of(const Value& v) {
  PaintOptions o;
  if (const Value* x = v.find("tile")) o.tile = static_cast<int>(x->as_number());
  if (const Value* x = v.find("seed")) o.seed = x->as_number();
  if (const Value* x = v.find("rough")) o.rough = x->as_number();
  if (const Value* x = v.find("grow")) o.grow = x->as_number();
  if (const Value* x = v.find("round")) o.round = x->as_number();
  if (const Value* x = v.find("rim")) o.rim = x->as_bool();
  if (const Value* x = v.find("shadow")) o.shadow = x->as_number();
  return o;
}
PaintOptions paint_of(const std::string& token) { return paint_of(json::parse(s_of(token))); }
Tokens atlas_tokens(const TileAtlas& a) { return {s(a.system), u(a.tile), u(a.cols), u(a.rows), u(a.variants), u(a.width), u(a.height), s(a.mode), sha(a.rgba)}; }

std::string doubles_text(std::span<const double> v) {
  std::string out;
  for (std::size_t i = 0; i < v.size(); i += 1) out += (i ? "," : "") + d(v[i]);
  return out;
}
std::string uniform_text(const UniformValue& v) {
  if (const double* x = std::get_if<double>(&v)) return d(*x);
  if (const Vector4* x = std::get_if<Vector4>(&v)) {
    const double e[4] = {x->x, x->y, x->z, x->w};
    return doubles_text(e);
  }
  if (const TexturePtr* x = std::get_if<TexturePtr>(&v)) {
    const ImagePtr& i = (*x)->image();
    return js_number(i->width) + "x" + js_number(i->height) + ":" + sha(i->data->bytes);
  }
  return doubles_text(std::get<std::vector<double>>(v));
}

}  // namespace

void add_tiles_ops(Table& t) {
  t["tiles.systems"] = [](const Tokens&) -> Tokens {
    std::vector<double> out, hoods;
    for (int m = 0; m < 256; m += 1) {
      for (const int v : {reduce_blob(m), wang_index(m), cardinal_index(m), tile_for("blob47", m), tile_for("wang16", m), tile_for("cardinal16", m)}) out.push_back(v);
    }
    for (int i = 0; i < 16; i += 1) out.push_back(dual_index((i & 1) != 0, (i & 2) != 0, (i & 4) != 0, (i & 8) != 0));
    for (const char* system : {"blob47", "wang16", "cardinal16", "dual16"})
      for (int i = 0; i < (std::string_view(system) == "blob47" ? 48 : 16); i += 1)
        for (const bool b : tile_neighbourhood(system, i)) hoods.push_back(b ? 1 : 0);
    std::string blobs;
    for (std::size_t i = 0; i < blob47().size(); i += 1) blobs += (i ? "," : "") + std::to_string(blob47()[i]);
    const auto lut = blob_lut();
    return {sha(std::vector<std::uint8_t>(lut.begin(), lut.end())), s(blobs), sha(out), sha(hoods)};
  };
  t["tiles.grid"] = [](const Tokens& in) -> Tokens {
    const GridSpec spec = grid_spec(json::parse(s_of(in.at(0))));
    const auto g = grid_of(spec);
    std::vector<double> out;
    for (int z = -2; z < g->depth() + 2; z += 1)
      for (int x = -2; x < g->width() + 2; x += 1) {
        out.push_back(g->at(x, z));
        for (int l = 0; l < static_cast<int>(g->materials().size()); l += 1) {
          out.push_back(g->has(x, z, l) ? 1 : 0);
          out.push_back(g->mask(x, z, l));
          for (const char* sys : {"blob47", "wang16", "cardinal16", "dual16"}) out.push_back(g->tile(sys, x, z, l));
        }
      }
    return {sha(g->cells()), u(g->version()), sha(out), u(g->index(spec.materials.back()))};
  };
  t["tiles.atlas"] = [](const Tokens& in) -> Tokens { return atlas_tokens(load_tile_atlas(save_tile_atlas(paint_tile_atlas(s_of(in.at(0)), paint_of(in.at(1)))))); };
  t["tiles.tile"] = [](const Tokens& in) -> Tokens { return {sha(paint_tile(s_of(in.at(0)), static_cast<int>(u(in.at(1))), paint_of(in.at(2))))}; };
  t["tiles.steps"] = [](const Tokens& in) -> Tokens {
    TileAtlasSteps steps(s_of(in.at(0)), paint_of(in.at(1)));
    unsigned long long count = 0;
    double before = 0;
    bool more = true;
    while (more) {
      before = steps.progress();
      more = steps.step();
      count += 1;
    }
    return {u(count), d(before), sha(steps.finish().rgba)};
  };
  t["tiles.shared"] = [](const Tokens& in) -> Tokens {
    const auto a = shared_tile_atlas(s_of(in.at(0)), paint_of(in.at(1))), b = shared_tile_atlas(s_of(in.at(0)), paint_of(in.at(1)));
    return {sha(a->rgba), u(a == b ? 1 : 0)};
  };
  t["tiles.parts"] = [](const Tokens& in) -> Tokens {
    TileAtlas a;
    a.system = s_of(in.at(0));
    Tokens out;
    for (const TilePart& p : atlas_parts(a)) out.push_back(s(p.path + "|" + p.kind + "|" + std::to_string(p.id)));
    return out;
  };
  t["tiles.a2"] = [](const Tokens&) -> Tokens {
    std::string out;
    for (int q = 0; q < 4; q += 1)
      for (int m = 0; m < 8; m += 1) {
        const auto p = a2_quarter(q, (m & 1) != 0, (m & 2) != 0, (m & 4) != 0);
        out += (out.empty() ? "" : ";") + std::to_string(p[0]) + "," + std::to_string(p[1]);
      }
    return {s(out)};
  };
  t["tiles.import"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    AtlasImage image{static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2))), {}};
    image.rgba.resize(static_cast<std::size_t>(image.width) * image.height * 4);
    for (std::uint8_t& v : image.rgba) v = static_cast<std::uint8_t>(std::floor(r() * 256));
    SheetSpec spec;
    spec.layout = s_of(in.at(3));
    spec.tile = static_cast<double>(u(in.at(4)));
    spec.at = {static_cast<double>(u(in.at(5))), static_cast<double>(u(in.at(6)))};
    spec.variants = static_cast<double>(u(in.at(7)));
    const std::string list = s_of(in.at(8));
    for (std::size_t at = 0; !list.empty();) {
      const std::size_t comma = list.find(',', at);
      spec.order.push_back(std::stoi(list.substr(at, comma - at)));
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
    return atlas_tokens(import_tile_atlas(image, spec));
  };
  t["tiles.surface"] = [](const Tokens& in) -> Tokens {
    const Value spec = json::parse(s_of(in.at(0)));
    const GridSpec gs = grid_spec(spec["grid"]);
    const auto grid = grid_of(gs);
    TileSurfaceSpec o;
    for (const auto& [name, m] : spec["materials"].as_object()) {
      TileMaterialSpec look;
      const auto& ramp = m["ramp"].as_array();
      for (int k = 0; k < 4; k += 1) look.ramp[k].set(std::string_view(ramp[k].as_string()));
      if (const Value* x = m.find("system")) look.system = x->as_string();
      if (const Value* x = m.find("pattern")) look.pattern = x->as_string();
      if (const Value* x = m.find("scale")) look.scale = x->as_number();
      if (const Value* x = m.find("rough")) look.rough = x->as_number();
      if (const Value* x = m.find("rim")) look.rim = x->as_bool();
      if (const Value* x = m.find("shadow")) look.shadow = x->as_number();
      if (const Value* x = m.find("atlas")) look.atlas = std::make_shared<TileAtlas>(paint_tile_atlas(look.system, paint_of(*x)));
      o.materials[name] = std::move(look);
    }
    Draw r = drawer(gs.seed + 1);
    if (const Value* x = spec.find("cell")) o.cell = x->as_number();
    if (const Value* x = spec.find("origin")) o.origin = {x->as_array()[0].as_number(), x->as_array()[1].as_number()};
    if (const Value* x = spec.find("texels")) o.texels = x->as_number();
    if (const Value* x = spec.find("roughness")) o.roughness = x->as_number();
    if (const Value* x = spec.find("height")) {
      if (x->is_string()) {
        std::vector<float> h(static_cast<std::size_t>(gs.width + 1) * (gs.depth + 1));
        for (float& v : h) v = static_cast<float>(r() * 3);
        o.height = std::move(h);
      } else o.height = x->as_number();
    }
    const double c = o.cell;
    const auto origin = o.origin;
    const int W = gs.width, D = gs.depth;
    std::function<bool(double, double)> clip;
    if (const Value* x = spec.find("clip")) {
      const double radius = x->as_number();
      clip = [=](double px, double pz) {
        const double dx = px - origin[0] - (W * c) / 2, dz = pz - origin[1] - (D * c) / 2;
        return dx * dx + dz * dz < radius * radius;
      };
    }
    o.clip = clip;
    TileSurface first(grid, o);
    first.setTime(12.5);
    std::array<Color, 4> ramp{Color(std::string_view("#102030")), Color(std::string_view("#405060")), Color(std::string_view("#708090")), Color(std::string_view("#a0b0c0"))};
    first.setRamp(gs.materials.back(), ramp);
    grid->set(0, 0, gs.materials.back());
    grid->set(1, 0, gs.materials.back());
    first.update();
    TileSurface surface = TileSurface::load(first.save(), clip);
    std::string uniforms;
    for (const auto& [key, value] : surface.patch().uniforms) uniforms += (uniforms.empty() ? "" : "|") + key + "=" + uniform_text(value.value);
    std::string probe;
    for (int i = 0; i < 400; i += 1) {
      const auto v = take<2>(r);
      const double x = origin[0] + (v[0] * 1.2 - 0.1) * W * c, z = origin[1] + (v[1] * 1.2 - 0.1) * D * c;
      const auto at = surface.cellAt(x, z);
      probe += (i ? ";" : "") + surface.materialAt(x, z).value_or("-") + "/" + (at ? std::to_string((*at)[0]) + ":" + std::to_string((*at)[1]) : "-") + "/" + (surface.covers(x, z) ? "1" : "0");
    }
    const Geometry& g = *surface.data().geometry;
    return {sha(g.getAttribute("position")->array.bytes), sha(g.getAttribute("normal")->array.bytes), sha(g.getIndex()->array.bytes), s(uniforms), sha_text(patched_vertex(surface.patch(), shader_vertex_text("lit"))), sha_text(patched_fragment(surface.patch(), shader_fragment_text("lit"))), s(surface.patch().cacheKey), d(surface.material()->roughness), s(surface.mesh()->name), s(probe)};
  };
}

}  // namespace keel::vectors
