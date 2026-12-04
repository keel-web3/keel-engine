// Bake a catalog id or an inline shape node. A game uses shapes::mesh_of directly.
#include "keel/generate/shape_bake.hpp"
#include "keel/platform/atomic_file.hpp"

#include <charconv>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>

using namespace keel;
using namespace keel::generate;
namespace {

constexpr std::string_view usage =
    "keel_shape_bake <shape-id | node.json | -> <output.glb | output.png | directory.bake>\n"
    "                [--detail 0..6] [--view iso|one|side|top|four|eight|sixteen] [--size 1..1024]\n"
    "A fresh .bake directory receives model.glb and preview.png together.\n"
    "Use - to read one shape node from stdin. PNG defaults to a 128-pixel isometric view.\n";

int integer(std::string_view text, int low, int high, std::string_view flag) {
  int n;
  const auto [end, err] = std::from_chars(text.data(), text.data() + text.size(), n);
  if (err != std::errc{} || end != text.data() + text.size() || n < low || n > high)
    throw std::invalid_argument(std::string(flag) + " must be a whole number in " + std::to_string(low) + ".." + std::to_string(high));
  return n;
}

json::Value source_of(const std::string& input) {
  if (input != "-" && std::filesystem::path(input).extension() != ".json") return input;
  std::ifstream file;
  if (input != "-") {
    file.open(input);
    if (!file) throw std::runtime_error("could not read " + input);
  }
  std::istream& stream = input == "-" ? std::cin : file;
  return json::parse(std::string(std::istreambuf_iterator<char>(stream), {}));
}

void write_bytes(const std::filesystem::path& output, const Bytes& bytes) {
  std::string why;
  if (!platform::write_atomic(output, {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, why))
    throw std::runtime_error(output.string() + ": " + why);
}

// Publish both files in a single rename. Each invocation owns its staging directory.
void write_bundle(const std::filesystem::path& output, const BakedShape& bake) {
  std::random_device random;
  std::filesystem::path staging;
  do {
    staging = output;
    staging += ".tmp." + std::to_string(random());
  } while (!std::filesystem::create_directory(staging));
  try {
    write_bytes(staging / "model.glb", bake.glb);
    write_bytes(staging / "preview.png", bake.png);
    std::filesystem::rename(staging, output);
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove_all(staging, ignored);
    throw;
  }
}

int run(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") { std::cout << usage; return 0; }
  if (argc < 3) throw std::invalid_argument(std::string(usage));
  const std::filesystem::path output(argv[2]);
  const bool sprite = output.extension() == ".png";
  const bool bundle = output.extension() == ".bake";
  if (!bundle && !sprite && output.extension() != ".glb") throw std::invalid_argument("output needs .glb, .png or .bake");
  if (bundle && std::filesystem::exists(output)) throw std::invalid_argument("choose a fresh .bake directory");
  int detail = 3, size = 128;
  std::string view = "iso";
  for (int i = 3; i < argc; i += 2) {
    const std::string flag(argv[i]);
    if (i + 1 == argc) throw std::invalid_argument("missing value for " + flag);
    if (flag == "--detail") detail = integer(argv[i + 1], 0, shapes::MAX_DETAIL, flag);
    else if ((sprite || bundle) && flag == "--size") size = integer(argv[i + 1], 1, 1024, flag);
    else if ((sprite || bundle) && flag == "--view") view = argv[i + 1];
    else throw std::invalid_argument("unsupported option for " + output.extension().string() + ": " + flag);
  }
  const auto outputs = bundle ? ShapeOutputs::glb_and_png : sprite ? ShapeOutputs::png : ShapeOutputs::glb;
  const auto bake = bake_shape(source_of(argv[1]), outputs, detail, view, size);
  if (bundle) write_bundle(output, bake);
  else write_bytes(output, sprite ? bake.png : bake.glb);
  std::cout << json::canonical(json::Object{{"file", output.string()}, {"triangles", static_cast<double>(bake.triangles)},
                                            {"bytes", static_cast<double>(bake.glb.size() + bake.png.size())}}) << "\n";
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  try { return run(argc, argv); }
  catch (const std::exception& error) { std::cerr << error.what() << "\n"; return 1; }
}
