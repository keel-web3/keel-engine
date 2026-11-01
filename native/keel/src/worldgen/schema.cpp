// packages/worldgen/src/schema.ts.
#include "keel/codec.hpp"
#include "keel/worldgen_pipeline.hpp"

namespace keel::worldgen {

namespace {

using namespace schema;

json::Array names(std::initializer_list<const char*> list) {
  json::Array a;
  for (const char* s : list) a.emplace_back(s);
  return a;
}
Type rect_type() { return tuple({int_(24), int_(24), int_(24), int_(24)}); }

Type mask_type() {
  const Type me = self(0);
  return rec(union_("kind", {{"all", struct_({})},
                             {"rect", struct_({{"rect", rect_type()}, {"feather", optional(num())}})},
                             {"circle", struct_({{"at", tuple({int_(24), int_(24)})}, {"r", num()}, {"feather", optional(num())}})},
                             {"noise", struct_({{"freq", num()}, {"threshold", num()}, {"seed", optional(string())}})},
                             {"biome", struct_({{"biomes", array(ref("biomes"))}})},
                             {"height", struct_({{"min", optional(int_(12))}, {"max", optional(int_(12))}})},
                             {"not", struct_({{"mask", me}})},
                             {"and", struct_({{"masks", array(me)}})},
                             {"or", struct_({{"masks", array(me)}})}}));
}

Value wrapped(std::string_view key, const Value& list) {
  Value v(json::Object{});
  v.set(std::string(key), list);
  return v;
}

}  // namespace

const schema::Type& biome_table_schema() {
  static const Type type = [] {
    const Type foliage_rule = struct_({{"layer", enum_of(names({"canopy", "understory", "shrub", "grass", "flower", "rock"}))},
                                       {"object", ref("objects")},
                                       {"pack", optional(ref("packs"))},
                                       {"weight", num()},
                                       {"density", num()},
                                       {"on", optional(array(ref("types")))},
                                       {"scale", optional(tuple({num(), num()}))},
                                       {"grove", optional(num())},
                                       {"where", optional(enum_of(names({"core", "edge", "open", "any"})))},
                                       {"water", optional(num())},
                                       {"pins", optional(map(ref("pins"), dyn()))}},
                                      true);
    const Type biome = struct_({{"id", ref("biomes")},
                                {"kind", optional(enum_of(names({"land", "ocean", "beach", "shore", "river", "underground"}), 16))},
                                {"climate", struct_({{"temperature", num()}, {"humidity", num()}, {"erosion", optional(num())}, {"weirdness", optional(num())}})},
                                {"height", optional(struct_({{"min", optional(int_(12))}, {"max", optional(int_(12))}}))},
                                {"relief", optional(struct_({{"base", optional(num())}, {"amp", optional(num())}, {"mountains", optional(num())}}))},
                                {"ground", array(struct_({{"type", ref("types")}, {"weight", num()}}))},
                                {"bed", optional(ref("types"))},
                                {"shore", optional(ref("types"))},
                                {"steep", optional(ref("types"))},
                                {"snowline", optional(int_(12))},
                                {"forest", optional(num())},
                                {"foliage", array(foliage_rule)},
                                {"surface", optional(dyn())},
                                {"water", optional(struct_({{"hue", optional(num())}, {"chroma", optional(num())}}))},
                                {"rivers", optional(num())},
                                {"lakes", optional(num())},
                                {"ambient", optional(struct_({{"particles", optional(array(ref("fx")))}, {"sound", optional(array(ref("sounds")))}}))},
                                {"music", optional(ref("music"))},
                                {"tags", optional(array(ref("tags")))}},
                               true);
    return named("keel/worldgen/biomes", struct_({{"biomes", array(biome)}}), 1, "Biomes: a point in climate space each, ground materials, relief, foliage rules, the ground palette's look, water, ambient hooks and music.");
  }();
  return type;
}

const schema::Type& world_recipe_schema() {
  static const Type type = [] {
    const Type stage = struct_({{"id", ref("ids")}, {"use", ref("stages")}, {"seed", optional(string())}, {"params", optional(map(ref("params"), dyn()))}, {"mask", optional(mask_type())}});
    const Type pin = struct_({{"rect", rect_type()}, {"height", optional(int_(16))}, {"type", optional(ref("types"))}, {"water", optional(nullable(int_(16)))}, {"biome", optional(ref("biomes"))}});
    return named("keel/worldgen/recipe",
                 struct_({{"format", enum_of(names({"keel-worldgen"}))},
                          {"version", uint_(8)},
                          {"seed", string(0, true)},
                          {"width", uint_(24)},
                          {"depth", uint_(24)},
                          {"chunk", optional(uint_(9))},
                          {"tileSize", optional(num())},
                          {"stepHeight", optional(num())},
                          {"act", optional(nullable(ref("acts")))},
                          {"stages", array(stage)},
                          {"pins", optional(array(pin))},
                          {"locks", optional(string())}},
                         true),
                 1, "A world or level as a pipeline of generator stages: seed, stages (use, seed, params, mask), pins that override every stage, lock text for the stages' rolled params.");
  }();
  return type;
}

const schema::Type& tileset_rules_schema() {
  static const Type type = named("keel/worldgen/tileset",
                                 struct_({{"id", ref("ids")},
                                          {"layout", enum_of(names({"blob47", "wang16", "rpgmaker-a2"}))},
                                          {"tile", uint_(10)},
                                          {"materials", array(struct_({{"type", ref("types")}, {"at", tuple({uint_(12), uint_(12)})}, {"over", optional(ref("types"))}, {"variants", optional(uint_(4))}}))}},
                                         true),
                                 1, "A tileset atlas's rules: its layout (blob-47, Wang-16 corners, RPG Maker A2 autotiles), tile size in pixels, and where each material's block starts (in tiles).");
  return type;
}

const schema::Type& room_templates_schema() {
  static const Type type = named("keel/worldgen/rooms",
                                 struct_({{"rooms", array(struct_({{"id", ref("ids")}, {"roles", array(enum_of(names({"start", "room", "key", "boss", "exit", "treasure", "cave"})))}, {"rows", array(string())}, {"weight", optional(num())}}))}}),
                                 1, "Prefab dungeon rooms as rows of characters (# wall, . floor, D door anchor, T torch, C chest, P pillar, ~ water, o pit, r rubble, B K S E the boss, key, start and exit).");
  return type;
}

std::vector<std::uint8_t> encode_biomes(const Value& biomes) { return codec::encode(biome_table_schema(), wrapped("biomes", biomes)); }
Value decode_biomes(std::span<const std::uint8_t> bytes) { return codec::decode(biome_table_schema(), bytes)["biomes"]; }
std::vector<std::uint8_t> encode_recipe(const Value& recipe) { return codec::encode(world_recipe_schema(), recipe); }
Value decode_recipe(std::span<const std::uint8_t> bytes) { return codec::decode(world_recipe_schema(), bytes); }
std::vector<std::uint8_t> encode_tileset(const Value& rules) { return codec::encode(tileset_rules_schema(), rules); }
Value decode_tileset(std::span<const std::uint8_t> bytes) { return codec::decode(tileset_rules_schema(), bytes); }
std::vector<std::uint8_t> encode_rooms(const Value& rooms) { return codec::encode(room_templates_schema(), wrapped("rooms", rooms)); }
Value decode_rooms(std::span<const std::uint8_t> bytes) { return codec::decode(room_templates_schema(), bytes)["rooms"]; }

}  // namespace keel::worldgen
