// packages/worldgen/src/packs.ts.
#include <algorithm>
#include <set>
#include <stdexcept>

#include "keel/worldgen_pipeline.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

namespace {
bool id_ok(std::string_view id) {
  if (id.empty() || id[0] == '-') return false;
  return std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
}  // namespace

std::vector<std::string> WorldPack::contracts() const {
  std::vector<std::string> out;
  for (const BiomeDef& b : biomes) out.push_back("biome/" + b.id + "@" + version);
  for (const Value& t : tilesets) out.push_back("tileset/" + t["id"].as_string() + "@" + version);
  if (!rooms.empty()) out.push_back("rooms/" + id.substr(id.rfind('/') + 1) + "@" + version);
  for (const ActDef& a : acts) out.push_back("act/" + a.id + "@" + version);
  return out;
}

WorldPack define_world_pack(WorldPack pack) {
  const auto bad = [&pack](const std::string& why) { throw std::invalid_argument("World pack " + pack.id + ": " + why); };
  std::set<std::string> seen;
  for (const BiomeDef& b : pack.biomes) {
    if (!id_ok(b.id)) bad("biome id \"" + b.id + "\" must be lower-case words and dashes.");
    if (seen.count(b.id)) bad("two biomes called " + b.id + ".");
    seen.insert(b.id);
    if (b.ground.empty()) bad("biome " + b.id + " has no ground.");
  }
  for (const Value& t : pack.tilesets)
    if (!id_ok(t["id"].as_string())) bad("tileset id \"" + t["id"].as_string() + "\" must be lower-case words and dashes.");
  for (const RoomTemplate& r : pack.rooms) {
    const std::size_t w = r.rows.empty() ? 0 : utf16_units(r.rows[0]).size();
    const bool uneven = std::any_of(r.rows.begin(), r.rows.end(), [w](const std::string& row) { return utf16_units(row).size() != w; });
    if (r.rows.empty() || uneven) bad("room " + r.id + ": its rows must be the same length.");
    if (std::none_of(r.rows.begin(), r.rows.end(), [](const std::string& row) { return row.find('D') != std::string::npos; })) bad("room " + r.id + " has no door anchor (D).");
  }
  return pack;
}

Value world_pack_manifest(const WorldPack& pack, const std::optional<std::string>& title, const std::optional<std::string>& description) {
  Value v(json::Object{});
  v.set("id", pack.id);
  v.set("version", pack.version);
  v.set("kind", "pack");
  v.set("needs", Value(json::Array{Value("keel/worldgen@^0.1")}));
  v.set("provides", detail::strings_json(pack.contracts()));
  if (title && !title->empty()) v.set("title", *title);
  if (description && !description->empty()) v.set("description", *description);
  return v;
}

WorldContent world_options(std::span<const WorldPack> packs) {
  std::vector<BiomeDef> biomes = default_biomes();
  std::vector<ActDef> acts = default_acts();
  std::vector<RoomTemplate> rooms = room_templates();
  WorldContent out;
  const auto over = [](auto& list, const auto& item) {
    const auto it = std::find_if(list.begin(), list.end(), [&item](const auto& x) { return x.id == item.id; });
    if (it != list.end()) *it = item;
    else list.push_back(item);
  };
  for (const WorldPack& p : packs) {
    for (const BiomeDef& b : p.biomes) over(biomes, b);
    for (const ActDef& a : p.acts) over(acts, a);
    rooms.insert(rooms.end(), p.rooms.begin(), p.rooms.end());
    out.tilesets.insert(out.tilesets.end(), p.tilesets.begin(), p.tilesets.end());
  }
  out.options.biomes = std::move(biomes);
  out.options.acts = std::move(acts);
  out.options.templates = std::move(rooms);
  return out;
}

}  // namespace keel::worldgen
