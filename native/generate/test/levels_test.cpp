// `file` and `derive` level sources, on a small .glb built here: two named nodes, one with a parent and a transform, and one unnamed mesh.
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <random>

#include "check.hpp"
#include "keel/generate/levels.hpp"
#include "keel/generate/sources.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"

using namespace keel;
using namespace keel::generate;

namespace keel::generate::test {
Bytes fixture_glb();
}

namespace {

/** A box as a glb accessor pair: 8 corners, 12 triangles. */
void box(Bytes& bin, double size) {
  const float s = static_cast<float>(size);
  const float v[24] = {-s, -s, -s, s, -s, -s, s, s, -s, -s, s, -s, -s, -s, s, s, -s, s, s, s, s, -s, s, s};
  const std::size_t at = bin.size();
  bin.resize(at + sizeof v);
  std::memcpy(bin.data() + at, v, sizeof v);
}

const std::uint16_t kBox[36] = {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5};

std::string table_for(const Bytes& file) {
  const std::string digest = "0x" + sha256_hex(std::span<const std::uint8_t>(file));
  return R"({"format":"keel-levels@1","thing":"chair","files":{"chair.glb":")" + digest + R"("},"parts":{
    "seat":{"levels":{"full":{"file":"chair.glb#seat"},"low":{"derive":"lod","from":"full","ratio":0.1},"sprite":{"derive":"sprite","from":"full","view":"four","size":32},"tiles":{"derive":"tiles","from":"sprite","size":8,"colours":3},"gap":null}},
    "legs":{"levels":{"full":{"file":"chair.glb#legs"},"low":{"derive":"lod","from":"full","ratio":0.1}}}}})";
}

std::unique_ptr<Engine> engine_for(const Bytes& file, std::string_view profile, Store* store = nullptr, const Pack* pack = nullptr, const std::string* table = nullptr) {
  Config c;
  c.target = parse_target(profile);
  c.cache = store;
  c.pack = pack;
  auto e = std::make_unique<Engine>(std::move(c));
  add_levels(*e, table != nullptr ? *table : table_for(file), [file](std::string_view) { return file; });
  return e;
}

const char* kLive = R"({"format":"keel-target@1","id":"t","route":"offchain","generate":"live","forms":["wasm"]})";
const char* kFirst = R"({"format":"keel-target@1","id":"t","route":"offchain","generate":"first_run","forms":["wasm"]})";
const char* kBuild = R"({"format":"keel-target@1","id":"t","route":"offchain","generate":"build","forms":["wasm"]})";

// Pinned from the first native run. Every host has to give these bytes: Mac, PC, WebAssembly.
const std::map<std::string, std::string> kPins{
#include "levels_pins.inc"
};

void pin(const std::string& name, std::span<const std::uint8_t> bytes) {
  const std::string got = sha256_hex(bytes);
  const auto it = kPins.find(name);
  if (it == kPins.end() || it->second != got) throw std::runtime_error("pin " + name + " = " + got);
}

CASE("levels.file.named_nodes_become_parts") {
  const std::vector<MeshPart> parts = read_glb(test::fixture_glb());
  REQUIRE(parts.size() == 3);
  REQUIRE(parts[0].name == "seat");
  REQUIRE(parts[1].name == "legs");
  REQUIRE(parts[2].name == "part");  // an unnamed mesh is one part
  REQUIRE(parts[0].indices.size() == 36);
  REQUIRE(parts[0].normals.size() == parts[0].positions.size());
  REQUIRE(parts[1].positions[1] < -0.9f);  // its parent's and its own translation both applied
  REQUIRE(parts[0].colour[0] == 255);
});

CASE("levels.file.tampered_file_refused") {
  Bytes file = test::fixture_glb();
  const std::string table = table_for(file);
  file.back() ^= 1;
  auto e = engine_for(file, kLive, nullptr, nullptr, &table);
  test::refuses("GEN210", [&] { e->get("chair.seat.art.level[full]"); });
});

CASE("levels.file.compressed_or_broken_refused") {
  test::refuses("GEN211", [] { read_glb(Bytes{1, 2, 3}); });
  const std::string json = R"({"extensionsRequired":["KHR_draco_mesh_compression"]})";
  Bytes file{'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
  const std::uint32_t n = static_cast<std::uint32_t>(json.size());
  for (int i = 0; i < 4; i += 1) file.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  for (const char c : std::string("JSON")) file.push_back(static_cast<std::uint8_t>(c));
  file.insert(file.end(), json.begin(), json.end());
  test::refuses("GEN211", [&] { read_glb(file); });
});

CASE("levels.derive.lod_is_smaller") {
  // A grid of 33 by 33 points, curved so its normals differ.
  MeshPart full;
  full.name = "sheet";
  for (int z = 0; z <= 32; z += 1) {
    for (int x = 0; x <= 32; x += 1) {
      full.positions.insert(full.positions.end(), {static_cast<float>(x), static_cast<float>((x * x + z * z) / 64.0), static_cast<float>(z)});
      full.normals.insert(full.normals.end(), {0, 1, 0});
    }
  }
  for (std::uint32_t z = 0; z < 32; z += 1) {
    for (std::uint32_t x = 0; x < 32; x += 1) {
      const std::uint32_t a = z * 33 + x, b = a + 1, c = a + 33, d = c + 1;
      full.indices.insert(full.indices.end(), {a, c, b, b, c, d});
    }
  }
  const MeshPart half = derive_lod(full, 0.5), low = derive_lod(full, 0.1);
  REQUIRE(half.indices.size() < full.indices.size());
  REQUIRE(low.indices.size() < half.indices.size());
  REQUIRE(low.positions.size() < half.positions.size());
  REQUIRE(!low.indices.empty());
  REQUIRE(save_mesh(derive_lod(full, 0.5)) == save_mesh(half));
});

CASE("levels.derive.sprite_and_tiles") {
  const Bytes file = test::fixture_glb();
  auto e = engine_for(file, kLive);
  const Sheet sheet = load_sheet(*e->get("chair.seat.art.level[sprite]").bytes);
  REQUIRE(sheet.cells == 4);
  REQUIRE(sheet.width == 128);
  long long solid = 0;
  for (std::size_t i = 3; i < sheet.rgba.size(); i += 4) solid += sheet.rgba[i] != 0;
  REQUIRE(solid > 200);
  REQUIRE(solid < 128 * 32);
  const TileSet tiles = load_tiles(*e->get("chair.seat.art.level[tiles]").bytes);
  REQUIRE(tiles.size == 8);
  REQUIRE(tiles.palette.size() <= 4);
  REQUIRE(tiles.indices.size() == 4 * 8 * 8);
  REQUIRE(*std::max_element(tiles.indices.begin(), tiles.indices.end()) > 0);
});

CASE("levels.derive.every_view") {
  const MeshPart mesh = read_glb(test::fixture_glb())[0];
  for (const char* view : {"one", "four", "eight", "sixteen", "top", "side"}) REQUIRE(derive_sprite(mesh, view, 16).cells == view_count(view));
  test::refuses("GEN213", [&] { derive_sprite(mesh, "diagonal", 16); });
  test::refuses("GEN213", [&] { derive_lod(mesh, 0); });
  test::refuses("GEN213", [&] { derive_tiles(derive_sprite(mesh, "one", 16), 32, 4); });
});

CASE("levels.same_bits_in_every_mode_and_pinned") {
  const Bytes file = test::fixture_glb();
  const std::vector<std::string> paths{"chair.seat.art.level[full]", "chair.seat.art.level[low]", "chair.seat.art.level[sprite]", "chair.seat.art.level[tiles]", "chair.art.level[low]"};
  std::filesystem::path dir = std::filesystem::temp_directory_path() / ("keel-levels-test-" + std::to_string(std::random_device{}()));
  FolderStore store(dir);
  auto live = engine_for(file, kLive);
  auto first = engine_for(file, kFirst, &store);
  auto reader = engine_for(file, kBuild);
  std::map<std::string, Bytes> entries;
  for (const std::string& path : paths) entries[reader->resolve(path).key] = *live->get(path).bytes;
  const Pack pack(write_pack(entries));
  auto ship = engine_for(file, kBuild, nullptr, &pack);
  auto again = engine_for(file, kFirst, &store);
  for (const std::string& path : paths) {
    const Blob a = live->get(path).bytes;
    REQUIRE(*a == *first->get(path).bytes);
    const Got b = ship->get(path);
    REQUIRE(b.from == From::pack);
    REQUIRE(*a == *b.bytes);
    const Got c = again->get(path);
    REQUIRE(c.from == From::cache);
    REQUIRE(*a == *c.bytes);
    pin(path, *a);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
});

CASE("levels.check_flags_a_level_with_no_source") {
  const std::vector<std::string> wanted{"full", "low", "tiles", "gap"};
  const json::Value r = check_levels(table_for(test::fixture_glb()), wanted);
  const std::string missing = json::canonical(r["missing"]);
  REQUIRE(missing.find("seat.gap") != std::string::npos);
  REQUIRE(missing.find("legs.tiles") != std::string::npos);
  REQUIRE(missing.find("seat.low") == std::string::npos);
  REQUIRE(json::canonical(r["sources"]).find(R"("level":"sprite","part":"seat","source":"derive")") != std::string::npos);
  const Bytes file = test::fixture_glb();
  auto e = engine_for(file, kLive);
  test::refuses("GEN212", [&] { e->get("chair.seat.art.level[gap]"); });
  test::refuses("GEN212", [&] { e->get("chair.legs.art.level[tiles]"); });
});

CASE("levels.fix_reaches_a_derived_level") {
  const Bytes file = test::fixture_glb();
  auto bare = engine_for(file, kLive);
  auto fixed = engine_for(file, R"({"format":"keel-target@1","id":"gbc","route":"offchain","generate":"build","forms":["native"],"fix":["chair.seat.art.level[tiles] colours: 2","chair.seat.art.level[sprite] view: top"]})");
  const TileSet tiles = load_tiles(*fixed->get("chair.seat.art.level[tiles]").bytes);
  REQUIRE(tiles.palette.size() <= 3);
  REQUIRE(load_sheet(*fixed->get("chair.seat.art.level[sprite]").bytes).cells == 1);
  REQUIRE(*fixed->get("chair.seat.art.level[full]").bytes == *bare->get("chair.seat.art.level[full]").bytes);
});

CASE("levels.mix_with_generated_parts_in_one_engine") {
  const Bytes file = test::fixture_glb();
  auto e = engine_for(file, kLive);
  add_flora_sources(*e);
  REQUIRE(!e->get("chair.seat.art.level[full]").bytes->empty());
  REQUIRE(!e->get("plant(type: boxwood, seed: 3)").bytes->empty());
});

}  // namespace

namespace keel::generate::test {

Bytes fixture_glb() {
  Bytes bin;
  box(bin, 0.5);
  box(bin, 0.25);
  const std::size_t indices_at = bin.size();
  bin.resize(indices_at + sizeof kBox);
  std::memcpy(bin.data() + indices_at, kBox, sizeof kBox);
  const std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,3]}],
"nodes":[{"name":"seat","mesh":0,"children":[1],"translation":[0,1,0]},{"name":"legs","mesh":1,"translation":[0,-2,0],"rotation":[0,0.7071067811865476,0,0.7071067811865476],"scale":[1,2,1]},{"mesh":1,"translation":[3,0,0]},{"name":"root","children":[2]}],
"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":2,"material":0}]},{"primitives":[{"attributes":{"POSITION":1},"indices":2}]}],
"materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.25,1]}}],
"accessors":[{"bufferView":0,"componentType":5126,"count":8,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":8,"type":"VEC3"},{"bufferView":2,"componentType":5123,"count":36,"type":"SCALAR"}],
"bufferViews":[{"buffer":0,"byteLength":96},{"buffer":0,"byteOffset":96,"byteLength":96},{"buffer":0,"byteOffset":192,"byteLength":72}],
"buffers":[{"byteLength":264}]})";
  std::string padded = json;
  while (padded.size() % 4 != 0) padded += ' ';
  Bytes out{'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
  const auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; i += 1) out.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
  u32(static_cast<std::uint32_t>(padded.size()));
  for (const char c : std::string("JSON")) out.push_back(static_cast<std::uint8_t>(c));
  out.insert(out.end(), padded.begin(), padded.end());
  u32(static_cast<std::uint32_t>(bin.size()));
  out.insert(out.end(), {'B', 'I', 'N', 0});
  out.insert(out.end(), bin.begin(), bin.end());
  const std::uint32_t total = static_cast<std::uint32_t>(out.size());
  for (int i = 0; i < 4; i += 1) out[8 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(total >> (8 * i));
  return out;
}

}  // namespace keel::generate::test
