// keel/worldgen: simplex2, the per-tile call, and the two heavy ones: an overworld's block and a dungeon. A table, terrain types or structures of the caller's stay in JavaScript.
#include "keel/worldgen.hpp"
#include "keel/worldgen_dungeon.hpp"
#include "keel/worldgen_overworld.hpp"
#include "kp.hpp"

#include <cmath>
#include <cstring>
#include <string>

namespace wg = keel::worldgen;
namespace json = keel::json;

namespace {
void put_number(std::string& s, double x) {
  if (x == 0 && std::signbit(x)) s += "-0";
  else s += json::number_text(x);
}
// JSON in the value's own key order.
void put(std::string& s, const json::Value& v) {
  switch (v.type()) {
    case json::Type::null: s += "null"; break;
    case json::Type::boolean: s += v.as_bool() ? "true" : "false"; break;
    case json::Type::number: put_number(s, v.as_number()); break;
    case json::Type::string: json::write_quoted(s, v.as_string()); break;
    case json::Type::array: {
      s += '[';
      bool first = true;
      for (const json::Value& x : v.as_array()) { if (!first) s += ','; first = false; put(s, x); }
      s += ']';
      break;
    }
    case json::Type::object: {
      s += '{';
      bool first = true;
      for (const auto& [k, x] : v.as_object()) { if (!first) s += ','; first = false; json::write_quoted(s, k); s += ':'; put(s, x); }
      s += '}';
      break;
    }
  }
}
void put_cell(std::string& s, const wg::Cellat& c) { s += '['; s += std::to_string(c[0]); s += ','; s += std::to_string(c[1]); s += ']'; }

// A dungeon as text, without its cells: those follow as bytes.
std::string dungeon_text(const wg::Dungeon& D) {
  std::string s = "{\"rooms\":[";
  bool first = true;
  for (const wg::Room& r : D.rooms) {
    if (!first) s += ',';
    first = false;
    s += "{\"id\":" + std::to_string(r.id) + ",\"x\":" + std::to_string(r.x) + ",\"y\":" + std::to_string(r.y) + ",\"w\":" + std::to_string(r.w) + ",\"h\":" + std::to_string(r.h) + ",\"kind\":";
    json::write_quoted(s, r.kind);
    s += ",\"template\":";
    if (r.template_id) json::write_quoted(s, *r.template_id); else s += "null";
    s += '}';
  }
  s += "],\"start\":"; put_cell(s, D.start);
  s += ",\"exit\":"; put_cell(s, D.exit);
  s += ",\"key\":"; if (D.key) put_cell(s, *D.key); else s += "null";
  s += ",\"boss\":"; if (D.boss) put_cell(s, *D.boss); else s += "null";
  s += ",\"props\":[";
  first = true;
  for (const wg::DungeonProp& p : D.props) {
    if (!first) s += ',';
    first = false;
    s += "{\"x\":" + std::to_string(p.x) + ",\"y\":" + std::to_string(p.y) + ",\"kind\":";
    json::write_quoted(s, p.kind);
    s += '}';
  }
  s += "],\"lights\":[";
  first = true;
  for (const auto& l : D.lights) {
    if (!first) s += ',';
    first = false;
    s += '[' + std::to_string(l[0]) + ',' + std::to_string(l[1]) + ',' + std::to_string(l[2]) + ']';
  }
  s += "],\"algorithm\":"; json::write_quoted(s, D.algorithm);
  s += ",\"seed\":"; json::write_quoted(s, D.seed);
  s += ",\"stats\":"; put(s, D.stats);
  return s + '}';
}

std::vector<unsigned char> buffer;
void layers_out(const wg::TileLayers& L) {
  const std::size_t n = L.height.size();
  buffer.resize(n * 12);
  unsigned char* p = buffer.data();
  const auto add = [&p](const void* from, std::size_t bytes) { if (bytes) std::memcpy(p, from, bytes); p += bytes; };
  add(L.height.data(), n * 2); add(L.water.data(), n * 2);
  add(L.type.data(), n); add(L.flags.data(), n); add(L.dir.data(), n); add(L.biome.data(), n); add(L.light.data(), n); add(L.under.data(), n); add(L.ore.data(), n); add(L.zone.data(), n);
  kp::out(buffer);
}

std::unique_ptr<wg::Overworld> held;
int held_i = 0, held_j = 0, held_w = 0, held_d = 0;
std::string held_seed;
int held_dw = 0, held_dd = 0;
wg::DungeonParams held_params;
}  // namespace

KP_EXPORT double kp_simplex2(double x, double y, int s) { return wg::simplex2(x, y, s); }
KP_EXPORT double kp_simplex_repeat(int n, double x, double y, int s) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += wg::simplex2(x + i * 1e-3, y, s);
  return sum;
}

/** params: an OverworldParams as JSON. */
KP_EXPORT wg::Overworld* kp_overworld_new(const char* seed, std::size_t seed_len, const char* params, std::size_t params_len) {
  try {
    wg::OverworldOptions o;
    o.params = wg::overworld_params_of(json::parse(kp::text(params, params_len)));
    return new wg::Overworld(std::string(seed, seed_len), std::move(o));
  } catch (const std::exception& e) {
    kp::fail(e.what());
    return nullptr;
  }
}
KP_EXPORT void kp_overworld_free(wg::Overworld* o) { delete o; }
/** The result: height, water as int16 and the eight byte layers, each w * d long. */
KP_EXPORT int kp_overworld_block(wg::Overworld* o, int i0, int j0, int w, int d) { KP_GUARD(layers_out(o->block(i0, j0, w, d));) }
KP_EXPORT void kp_block_prepare(const char* seed, std::size_t seed_len, int i0, int j0, int w, int d) {
  held = std::make_unique<wg::Overworld>(std::string(seed, seed_len));
  held_i = i0; held_j = j0; held_w = w; held_d = d;
}
KP_EXPORT double kp_block_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += wg::hash_layers(held->block(held_i, held_j, held_w, held_d), held_i, held_j, held_i + 4, held_j + 4);
  return sum;
}

/** The result: a u32 length, the dungeon as JSON, then its cells. */
KP_EXPORT int kp_dungeon(const char* seed, std::size_t seed_len, int w, int d, const char* params, std::size_t params_len) {
  KP_GUARD(
      const wg::Dungeon D = wg::generate_dungeon(std::string(seed, seed_len), w, d, wg::dungeon_params_of(json::parse(kp::text(params, params_len))));
      const std::string text = dungeon_text(D);
      const auto n = static_cast<std::uint32_t>(text.size());
      buffer.resize(4 + text.size() + D.cells.size());
      std::memcpy(buffer.data(), &n, 4);
      std::memcpy(buffer.data() + 4, text.data(), text.size());
      if (!D.cells.empty()) std::memcpy(buffer.data() + 4 + text.size(), D.cells.data(), D.cells.size());
      kp::out(buffer);)
}
KP_EXPORT void kp_dungeon_prepare(const char* seed, std::size_t seed_len, int w, int d, const char* params, std::size_t params_len) {
  held_seed.assign(seed, seed_len); held_dw = w; held_dd = d;
  held_params = wg::dungeon_params_of(json::parse(kp::text(params, params_len)));
}
KP_EXPORT double kp_dungeon_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += wg::generate_dungeon(held_seed, held_dw, held_dd, held_params).rooms.size();
  return sum;
}
