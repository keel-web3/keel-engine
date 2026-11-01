#include <algorithm>
#include <memory>

#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/sha256.hpp"

namespace keel::generate {
namespace {

struct Table {
  json::Value value;
  ReadFile read;
  /** One read and one hash a file, the first time it's needed. */
  std::map<std::string, std::vector<MeshPart>> parsed;
};

const std::vector<MeshPart>& parsed_file(Table& t, const std::string& name) {
  const auto hit = t.parsed.find(name);
  if (hit != t.parsed.end()) return hit->second;
  const json::Value* files = t.value.find("files");
  const json::Value* want = files == nullptr ? nullptr : files->find(name);
  if (want == nullptr) fail("GEN210", name + " has no digest in the table");
  const Bytes bytes = t.read(name);
  if ("0x" + sha256_hex(std::span<const std::uint8_t>(bytes)) != want->as_string()) fail("GEN210", name);
  return t.parsed.emplace(name, read_glb(bytes)).first->second;
}

std::string text_arg(const json::Value& level, const Request& r, std::string_view name, std::string_view fallback) {
  const std::string over = r.arg(name);
  if (!over.empty()) return over;
  if (const json::Value* v = level.find(name)) return v->is_string() ? v->as_string() : json::number_text(v->as_number());
  return std::string(fallback);
}
double number_arg(const json::Value& level, const Request& r, std::string_view name, double fallback) {
  if (!r.arg(name).empty()) return r.number(name);
  if (const json::Value* v = level.find(name)) return v->as_number();
  return fallback;
}

const json::Value& level_of(const Table& t, std::string_view part, std::string_view level) {
  const json::Value* parts = t.value.find("parts");
  const json::Value* one = parts == nullptr ? nullptr : parts->find(part);
  const json::Value* levels = one == nullptr ? nullptr : one->find("levels");
  const json::Value* found = levels == nullptr ? nullptr : levels->find(level);
  if (found == nullptr || found->is_null()) fail("GEN212", std::string(part) + "." + std::string(level));
  return *found;
}

Bytes make_level(Table& t, const std::string& part, const std::string& level, const Request& r, int depth);

MeshPart mesh_of(Table& t, const std::string& part, const std::string& level, const Request& r, int depth) {
  return load_mesh(make_level(t, part, level, r, depth));
}

Bytes make_level(Table& t, const std::string& part, const std::string& name, const Request& r, int depth) {
  if (depth > 8) fail("GEN213", "levels that derive from each other in a ring");
  const json::Value& level = level_of(t, part, name);
  if (const json::Value* file = level.find("file")) {
    const std::string& spec = file->as_string();
    const std::size_t hash = spec.find('#');
    const std::string node = hash == std::string::npos ? "part" : spec.substr(hash + 1);
    const std::vector<MeshPart>& parts = parsed_file(t, spec.substr(0, hash));
    const auto it = std::find_if(parts.begin(), parts.end(), [&](const MeshPart& p) { return p.name == node; });
    if (it == parts.end()) fail("GEN211", "no node " + node + " in " + spec);
    return save_mesh(*it);
  }
  const json::Value* derive = level.find("derive");
  if (derive == nullptr) fail("GEN212", part + "." + name);
  const std::string& kind = derive->as_string();
  const std::string from = level["from"].as_string();
  // Only the level asked for takes a fix. The levels it reads are as the table has them, so a fix on tiles leaves full's bits alone.
  if (kind == "lod") return save_mesh(derive_lod(mesh_of(t, part, from, Request{}, depth + 1), number_arg(level, r, "ratio", 0.5)));
  if (kind == "sprite") return save_sheet(derive_sprite(mesh_of(t, part, from, Request{}, depth + 1), text_arg(level, r, "view", "one"), static_cast<int>(number_arg(level, r, "size", 32))));
  if (kind == "tiles") {
    const Bytes sheet = make_level(t, part, from, Request{}, depth + 1);
    return save_tiles(derive_tiles(load_sheet(sheet), static_cast<int>(number_arg(level, r, "size", 16)), static_cast<int>(number_arg(level, r, "colours", 4))));
  }
  fail("GEN213", "derive " + kind);
}

MeshPart merged(Table& t, const std::string& level, const Request& r) {
  MeshPart whole;
  for (const auto& [name, part] : t.value["parts"].as_object()) {
    const MeshPart one = mesh_of(t, name, level, r, 0);
    const std::uint32_t base = static_cast<std::uint32_t>(whole.positions.size() / 3);
    whole.colour = one.colour;
    whole.positions.insert(whole.positions.end(), one.positions.begin(), one.positions.end());
    whole.normals.insert(whole.normals.end(), one.normals.begin(), one.normals.end());
    for (const std::uint32_t i : one.indices) whole.indices.push_back(i + base);
  }
  return whole;
}

}  // namespace

void add_levels(Engine& engine, std::string_view text, ReadFile read) {
  auto table = std::make_shared<Table>();
  table->value = json::parse(text);
  table->read = std::move(read);
  if (const json::Value* f = table->value.find("format"); f == nullptr || f->as_string() != "keel-levels@1") fail("GEN212", "not a level table");
  Source source;
  source.start = [table](const Request& r) {
    return once([table, r] {
      const std::string level = r.level().empty() ? "full" : r.level();
      for (const Segment& s : r.path.segments) {
        if (table->value["parts"].find(s.name) != nullptr) return make_level(*table, s.name, level, r, 0);
      }
      return save_mesh(merged(*table, level, r));
    });
  };
  engine.add(table->value["thing"].as_string(), std::move(source));
}

json::Value check_levels(std::string_view text, std::span<const std::string> wanted) {
  const json::Value table = json::parse(text);
  json::Array missing, sources;
  for (const auto& [part, body] : table["parts"].as_object()) {
    const json::Value* levels = body.find("levels");
    for (const std::string& level : wanted) {
      const json::Value* one = levels == nullptr ? nullptr : levels->find(level);
      if (one == nullptr || one->is_null()) missing.emplace_back(part + "." + level);
    }
    if (levels == nullptr) continue;
    for (const auto& [name, one] : levels->as_object()) {
      if (one.is_null()) continue;
      sources.emplace_back(json::Object{{"part", part}, {"level", name}, {"source", one.find("file") != nullptr ? "file" : one.find("derive") != nullptr ? "derive" : "none"}});
    }
  }
  return json::Object{{"missing", std::move(missing)}, {"sources", std::move(sources)}};
}

}  // namespace keel::generate
