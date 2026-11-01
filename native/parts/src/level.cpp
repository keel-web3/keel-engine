// keel/level: a whole generated level, a document packed, and canonical, the small one. A live Settings, a content resolver or a world generator stay in JavaScript.
#include "keel/level.hpp"
#include "kp.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace lv = keel::level;
namespace json = keel::json;

namespace {
void put(std::string& s, const json::Value& v) {
  switch (v.type()) {
    case json::Type::null: s += "null"; break;
    case json::Type::boolean: s += v.as_bool() ? "true" : "false"; break;
    case json::Type::number: if (v.as_number() == 0 && std::signbit(v.as_number())) s += "-0"; else s += json::number_text(v.as_number()); break;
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
std::array<double, 2> canon;

lv::GenerateOptions options_of(const char* seed, std::size_t seed_len, int width, int depth, int players, int team_size, double tile_size, double step_height, int chunk, double attempt, const char* locks, std::size_t locks_len, const char* id, std::size_t id_len, const char* name, std::size_t name_len, int have) {
  lv::GenerateOptions o;
  o.seed.assign(seed, seed_len);
  o.width = width; o.depth = depth; o.players = players; o.team_size = team_size; o.tile_size = tile_size; o.step_height = step_height; o.chunk = chunk; o.attempt = attempt;
  if (have & 1) o.locks = std::string(locks, locks_len);
  if (have & 2) o.id = std::string(id, id_len);
  if (have & 4) o.name = std::string(name, name_len);
  return o;
}
lv::GenerateOptions held_options;
json::Value held_doc;
keel::codec::HeaderMode held_header = keel::codec::HeaderMode::id;
std::vector<unsigned char> buffer;
}  // namespace

KP_EXPORT const double* kp_canonical(double x, double z, double cx, double cz, int sym, double n) {
  canon = lv::canonical(x, z, cx, cz, lv::SYMMETRIES[static_cast<std::size_t>(sym)], n);
  return canon.data();
}
KP_EXPORT double kp_canonical_repeat(int n, double x, double z, double cx, double cz, int sym, double count) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += lv::canonical(x + i * 1e-9, z, cx, cz, lv::SYMMETRIES[static_cast<std::size_t>(sym)], count)[0];
  return sum;
}

/** The result: u32 text length; JSON { doc, placed, warnings, stages } with the terrain's arrays left empty; then height, water, deck as int16; type, flags, dir as bytes. */
KP_EXPORT int kp_generate(const char* seed, std::size_t seed_len, int width, int depth, int players, int team_size, double tile_size, double step_height, int chunk, double attempt, const char* locks, std::size_t locks_len, const char* id, std::size_t id_len, const char* name, std::size_t name_len, int have) {
  KP_GUARD(
      lv::LevelSteps steps(options_of(seed, seed_len, width, depth, players, team_size, tile_size, step_height, chunk, attempt, locks, locks_len, id, id_len, name, name_len, have));
      json::Array stages;
      while (!steps.done()) stages.emplace_back(steps.next());
      const lv::Generated g = steps.take();
      const keel::terrain::Terrain& t = g.level->terrain;
      json::Value doc = g.level->to_document();
      json::Object& r = const_cast<json::Value&>(doc["terrain"]).as_object();
      for (auto& [k, v] : r)
        if (k == "height" || k == "type" || k == "flags" || k == "dir" || k == "water" || k == "deck") v = json::Value(json::Array{});
      json::Array placed, warnings;
      for (const lv::Thing& x : g.level->things) placed.emplace_back(x.id);
      for (const std::string& w : g.warnings) warnings.emplace_back(w);
      std::string text = "{\"doc\":";
      put(text, doc);
      text += ",\"placed\":"; put(text, json::Value(std::move(placed)));
      text += ",\"warnings\":"; put(text, json::Value(std::move(warnings)));
      text += ",\"stages\":"; put(text, json::Value(std::move(stages)));
      text += '}';
      const auto n = t.height.size();
      const auto len = static_cast<std::uint32_t>(text.size());
      // The int16 layers start on an even byte.
      const std::size_t pad = (4 + text.size()) & 1;
      buffer.resize(4 + text.size() + pad + n * 9);
      unsigned char* p = buffer.data();
      std::memcpy(p, &len, 4); p += 4;
      std::memcpy(p, text.data(), text.size()); p += text.size() + pad;
      std::memcpy(p, t.height.data(), n * 2); p += n * 2;
      std::memcpy(p, t.water.data(), n * 2); p += n * 2;
      std::memcpy(p, t.deck.data(), n * 2); p += n * 2;
      std::memcpy(p, t.type.data(), n); p += n;
      std::memcpy(p, t.flags.data(), n); p += n;
      std::memcpy(p, t.dir.data(), n);
      kp::out(buffer);)
}
KP_EXPORT void kp_generate_prepare(const char* seed, std::size_t seed_len, int width, int depth, int players, int team_size, double tile_size, double step_height, int chunk, double attempt, const char* locks, std::size_t locks_len, const char* id, std::size_t id_len, const char* name, std::size_t name_len, int have) {
  held_options = options_of(seed, seed_len, width, depth, players, team_size, tile_size, step_height, chunk, attempt, locks, locks_len, id, id_len, name, name_len, have);
}
KP_EXPORT double kp_generate_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(lv::generate_level(held_options).level->things.size());
  return sum;
}

/** header: 0 id, 1 self, 2 none. */
KP_EXPORT int kp_encode(const char* doc, std::size_t bytes, int header) {
  KP_GUARD(kp::out(lv::encode_level(json::parse(kp::text(doc, bytes)), static_cast<keel::codec::HeaderMode>(header)));)
}
KP_EXPORT void kp_encode_prepare(const char* doc, std::size_t bytes, int header) {
  held_doc = json::parse(kp::text(doc, bytes));
  held_header = static_cast<keel::codec::HeaderMode>(header);
}
KP_EXPORT double kp_encode_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(lv::encode_level(held_doc, held_header).size());
  return sum;
}
