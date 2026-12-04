#include "check.hpp"
#include "keel/exact/raster.hpp"
#include "keel/media.hpp"
#include "keel/sha256.hpp"
#include "keel/generate/levels.hpp"
#include "keel/generate/shape_bake.hpp"

#include <algorithm>
#include <cmath>

using namespace keel;
using namespace keel::generate;

namespace {

CASE("shape_bake.world_source_shares_geometry_and_keeps_edits_addressable") {
  Engine engine(Config{});
  const std::string id = add_shape_source(engine, json::Value("gear"));
  REQUIRE(id == add_shape_source(engine, json::parse(R"({"shape":"gear"})")));
  const auto path = id + "(format:glb)";
  const auto first = engine.get(path);
  REQUIRE(*first.bytes == mesh_glb(build_shape(json::Value("gear")), "gear"));
  for (int i = 1; i < 1024; ++i) REQUIRE(engine.get(path).bytes == first.bytes);
  REQUIRE(engine.stats().generated == 1);
  const auto edit = add_shape_source(engine, json::parse(R"({"shape":"gear","params":{"teeth":11}})"));
  REQUIRE(edit != id);
  REQUIRE(*engine.get(edit + "(format:glb)").bytes != *first.bytes);
  REQUIRE(engine.get(path).bytes == first.bytes);
  REQUIRE(*engine.get(id + "(format:png,size:32)").bytes == mesh_png(build_shape(json::Value("gear")), "iso", 32));
});

CASE("shape_bake.capture_and_media_png_match_the_original_stored_blocks") {
  // The 64x255 case fills a block exactly. Other fixtures split a row or span several blocks per row.
  struct Fixture { int width, height; const char* hash; };
  for (const Fixture f : {
      Fixture{64, 255, "56d48e34326f3ea02534f01099763c78af7b60bc584e22d039f8ee8ea1d31770"},
      Fixture{64, 256, "54ce27865ffd2c875d5eea783188a59bb968f162f0309f71cb67e3a455502415"},
      Fixture{20000, 2, "d099f4e0b676112afe1c1508115521564af15ccbe3c7334220a2ee469ec740a7"},
      Fixture{0, 0, "d4ca55be91c6ab736629c380960244ed48267e8f1f8b66a0f91126aaa274654f"}}) {
    media::Image image{f.width, f.height, Bytes(static_cast<std::size_t>(f.width) * f.height * 4)};
    for (std::size_t i = 0; i < image.rgba.size(); ++i) image.rgba[i] = static_cast<std::uint8_t>(i * 37 + i / 257);
    const auto png = media::encode_png(image);
    REQUIRE(sha256_hex(png) == f.hash);
    REQUIRE(exact::png_of(image.rgba, f.width, f.height) == png);
  }
});

CASE("shape_bake.turntable_preserves_transparent_rows_and_resets_each_view") {
  const auto node = json::parse(R"({"op":"union","parts":[{"shape":"box","scale":0.5,"at":[0.35,0.15,-0.1]},{"shape":"cone","scale":0.7,"at":[-0.3,-0.2,0.25]}]})");
  const auto png = mesh_png(build_shape(node), "four", 32);
  REQUIRE(sha256_hex(png) == "49e9281566189323821923c2c8fa5a9e4243c534170681012763286e32720271");
});

CASE("shape_bake.portable_mesh_matches_live_shape_and_preserves_normal_accessor") {
  const auto node = json::parse(R"({"op":"cut","parts":[{"shape":"gear","params":{"teeth":8}},{"shape":"cylinder","params":{"radius":0.1}}]})");
  const auto mesh = build_shape(node, 1);
  REQUIRE(!mesh.indices.empty());
  const Bytes bytes = mesh_glb(mesh, "gear");
  const auto parts = read_glb(bytes);
  REQUIRE(parts.size() == 1);
  REQUIRE(parts[0].name == "gear");
  REQUIRE(parts[0].positions == mesh.positions);
  REQUIRE(parts[0].indices == mesh.indices);
  REQUIRE(parts[0].normals == mesh.normals);
  REQUIRE(bytes == mesh_glb(build_shape(node, 1), "gear"));
});

CASE("shape_bake.level_import_bakes_nonuniform_mirrored_transforms_into_authored_normals") {
  const float n = std::sqrt(0.5f);
  const shapes::Mesh triangle{{0,0,0, 1,0,0, 0,0,1}, {n,n,0, n,n,0, n,n,0}, {0,1,2}};
  Bytes glb = mesh_glb(triangle, "triangle");
  // Keep the JSON chunk length: replace a same-length node name with a node scale.
  const std::string tag = "\"name\":\"triangle\"";
  const std::string scaled = "\"scale\":[-2,1,1] ";
  REQUIRE(tag.size() == scaled.size());
  auto at = std::search(glb.begin(), glb.end(), tag.begin(), tag.end());
  REQUIRE(at != glb.end());
  std::copy(scaled.begin(), scaled.end(), at);
  const auto part = read_glb(glb).at(0);
  REQUIRE(part.indices == std::vector<std::uint32_t>({0,2,1}));
  REQUIRE(std::abs(part.normals[0] + 1 / std::sqrt(5.0)) < 1e-6);
  REQUIRE(std::abs(part.normals[1] - 2 / std::sqrt(5.0)) < 1e-6);
});

CASE("shape_bake.wide_indices_and_odd_triangle_padding") {
  shapes::Mesh m;
  m.positions.resize(3 * 65536, 0);
  m.normals.resize(m.positions.size(), 0);
  for (std::size_t i = 1; i < m.normals.size(); i += 3) m.normals[i] = 1;
  m.positions[3] = 1;
  m.positions[65535 * 3 + 2] = 1;
  m.indices = {0, 1, 65535};
  REQUIRE(read_glb(mesh_glb(m, "wide"))[0].indices == m.indices);
  m.positions.resize(9);
  m.normals.resize(9);
  m.indices[2] = 2;
  const Bytes odd = mesh_glb(m, "odd");
  REQUIRE(odd.size() % 4 == 0);
  REQUIRE(read_glb(odd)[0].indices == m.indices);
});

CASE("shape_bake.rejects_mistyped_parameters_and_empty_exports") {
  bool rejected = false;
  try { build_shape(json::parse(R"({"shape":"gear","params":{"tooths":16}})")); }
  catch (const std::invalid_argument&) { rejected = true; }
  REQUIRE(rejected);
  auto empty = build_shape(json::parse(R"({"op":"intersect","parts":[{"shape":"box"},{"shape":"box","at":[2,2,2]}]})"));
  REQUIRE(empty.indices.empty());
  rejected = false;
  try { mesh_glb(empty, "empty"); } catch (const std::invalid_argument&) { rejected = true; }
  REQUIRE(rejected);
});

}  // namespace
