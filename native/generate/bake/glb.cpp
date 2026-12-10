#include "keel/generate/shape_bake.hpp"
#include "keel/generate/levels.hpp"
#include "keel/media.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace keel::generate {
namespace {

void u32(Bytes& bytes, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

template<class T>
void append_words(Bytes& out, const std::vector<T>& words) {
  static_assert(sizeof(T) == 4);
  if constexpr (std::endian::native == std::endian::little) {
    const auto* first = reinterpret_cast<const std::uint8_t*>(words.data());
    out.insert(out.end(), first, first + words.size() * sizeof(T));
  } else {
    for (T value : words) u32(out, std::bit_cast<std::uint32_t>(value));
  }
}

void check_mesh(const shapes::Mesh& mesh) {
  const auto count = mesh.positions.size() / 3;
  if (!count || mesh.positions.size() % 3 || mesh.normals.size() != mesh.positions.size() || mesh.indices.empty() || mesh.indices.size() % 3)
    throw std::invalid_argument("the mesh needs indexed triangles and one normal per vertex");
  for (const auto* values : {&mesh.positions, &mesh.normals}) {
    if (!std::all_of(values->begin(), values->end(), [](float n) { return std::isfinite(n); })) throw std::invalid_argument("non-finite mesh attribute");
  }
  for (auto index : mesh.indices) if (index >= count) throw std::invalid_argument("index outside mesh");
}

}  // namespace

Bytes mesh_glb(const shapes::Mesh& mesh, std::string_view name) {
  const auto& p = mesh.positions;
  const std::size_t vertices = p.size() / 3;
  check_mesh(mesh);
  constexpr auto max_length = std::numeric_limits<std::uint32_t>::max();
  const bool shorts = vertices <= 65535;
  const std::uint64_t attribute_bytes = static_cast<std::uint64_t>(p.size()) * sizeof(float);
  const std::uint64_t index_bytes = static_cast<std::uint64_t>(mesh.indices.size()) * (shorts ? 2 : 4);
  const std::uint64_t binary_size = attribute_bytes * 2 + index_bytes;
  if (binary_size > max_length) throw std::length_error("mesh exceeds the GLB limit");

  shapes::V3 low{p[0], p[1], p[2]}, high = low;
  for (std::size_t i = 3; i < p.size(); i += 3) {
    for (unsigned k = 0; k < 3; ++k) {
      low[k] = std::min(low[k], static_cast<double>(p[i + k]));
      high[k] = std::max(high[k], static_cast<double>(p[i + k]));
    }
  }
  using json::Array;
  using json::Object;
  const double attr = static_cast<double>(attribute_bytes), count = static_cast<double>(vertices);
  const Object attributes{{"POSITION", 0}, {"NORMAL", 1}};
  const Object primitive{{"attributes", attributes}, {"indices", 2}};
  const Object document{
    {"asset", Object{{"version", "2.0"}, {"generator", "KEEL"}}},
    {"scene", 0}, {"scenes", Array{Object{{"nodes", Array{0}}}}},
    {"nodes", Array{Object{{"mesh", 0}, {"name", name}}}},
    {"meshes", Array{Object{{"primitives", Array{primitive}}}}},
    {"buffers", Array{Object{{"byteLength", static_cast<double>(binary_size)}}}},
    {"bufferViews", Array{Object{{"buffer", 0}, {"byteLength", attr}, {"target", 34962}},
                          Object{{"buffer", 0}, {"byteOffset", attr}, {"byteLength", attr}, {"target", 34962}},
                          Object{{"buffer", 0}, {"byteOffset", attr * 2}, {"byteLength", static_cast<double>(index_bytes)}, {"target", 34963}}}},
    {"accessors", Array{Object{{"bufferView", 0}, {"componentType", 5126}, {"type", "VEC3"}, {"count", count}, {"min", Array(low.begin(), low.end())}, {"max", Array(high.begin(), high.end())}},
                        Object{{"bufferView", 1}, {"componentType", 5126}, {"type", "VEC3"}, {"count", count}},
                        Object{{"bufferView", 2}, {"componentType", shorts ? 5123 : 5125}, {"type", "SCALAR"}, {"count", static_cast<double>(mesh.indices.size())}}}}
  };
  std::string header = json::canonical(document);
  while (header.size() % 4) header += ' ';
  const std::uint64_t padded_size = (binary_size + 3) & ~std::uint64_t{3};
  const std::uint64_t length = 28 + header.size() + padded_size;
  if (length > max_length) throw std::length_error("mesh exceeds the GLB limit");
  Bytes out;
  out.reserve(static_cast<std::size_t>(length));
  u32(out, 0x46546c67); u32(out, 2); u32(out, static_cast<std::uint32_t>(length));
  u32(out, static_cast<std::uint32_t>(header.size())); u32(out, 0x4e4f534a);
  out.insert(out.end(), header.begin(), header.end());
  u32(out, static_cast<std::uint32_t>(padded_size)); u32(out, 0x004e4942);
  append_words(out, p);
  append_words(out, mesh.normals);
  if (shorts) {
    const auto offset = out.size();
    out.resize(offset + static_cast<std::size_t>(index_bytes));
    auto* dst = out.data() + offset;
    for (auto index : mesh.indices) {
      *dst++ = static_cast<std::uint8_t>(index);
      *dst++ = static_cast<std::uint8_t>(index >> 8);
    }
  } else append_words(out, mesh.indices);
  out.resize(static_cast<std::size_t>(length), 0);
  return out;
}

Bytes mesh_png(shapes::Mesh mesh, std::string_view view, int size) {
  check_mesh(mesh);
  MeshPart part;
  part.positions = std::move(mesh.positions);
  part.normals = std::move(mesh.normals);
  part.indices = std::move(mesh.indices);
  auto sheet = derive_sprite(part, view, size);
  return media::encode_png({sheet.width, sheet.height, std::move(sheet.rgba)});
}

}  // namespace keel::generate
