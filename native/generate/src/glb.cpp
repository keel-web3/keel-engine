#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>

#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/json.hpp"
#include "keel/lit_math.hpp"

namespace keel::generate {
namespace {

using Mat = std::array<double, 16>;
constexpr Mat kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// packages/import/src/math.ts: mul4 and fromTRS, the same operations in the same order.
Mat mul(const Mat& a, const Mat& b) {
  Mat o{};
  for (int c = 0; c < 4; c += 1) {
    for (int r = 0; r < 4; r += 1) {
      double s = 0;
      for (int k = 0; k < 4; k += 1) s += a[k * 4 + r] * b[c * 4 + k];
      o[c * 4 + r] = s;
    }
  }
  return o;
}

Mat from_trs(const std::array<double, 3>& t, const std::array<double, 4>& q, const std::array<double, 3>& s) {
  const auto [x, y, z, w] = q;
  Mat m{};
  m[0] = (1 - 2 * (y * y + z * z)) * s[0]; m[1] = 2 * (x * y + z * w) * s[0]; m[2] = 2 * (x * z - y * w) * s[0];
  m[4] = 2 * (x * y - z * w) * s[1]; m[5] = (1 - 2 * (x * x + z * z)) * s[1]; m[6] = 2 * (y * z + x * w) * s[1];
  m[8] = 2 * (x * z + y * w) * s[2]; m[9] = 2 * (y * z - x * w) * s[2]; m[10] = (1 - 2 * (x * x + y * y)) * s[2];
  m[12] = t[0]; m[13] = t[1]; m[14] = t[2]; m[15] = 1;
  return m;
}

template <std::size_t N>
std::array<double, N> numbers(const json::Value* v, std::array<double, N> fallback) {
  if (v == nullptr) return fallback;
  const json::Array& a = v->as_array();
  if (a.size() != N) fail("GEN211", "a transform of the wrong size");
  for (std::size_t i = 0; i < N; i += 1) fallback[i] = a[i].as_number();
  return fallback;
}

Mat local_of(const json::Value& node) {
  if (const json::Value* m = node.find("matrix")) return numbers<16>(m, kIdentity);
  return from_trs(numbers<3>(node.find("translation"), {0, 0, 0}), numbers<4>(node.find("rotation"), {0, 0, 0, 1}), numbers<3>(node.find("scale"), {1, 1, 1}));
}

std::uint32_t u32(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24; }

class File {
 public:
  explicit File(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 20 || u32(bytes.data()) != 0x46546C67 || u32(bytes.data() + 4) != 2) fail("GEN211", "not a glb");
    std::size_t at = 12;
    while (at + 8 <= bytes.size()) {
      const std::size_t length = u32(bytes.data() + at);
      const std::uint32_t type = u32(bytes.data() + at + 4);
      if (length > bytes.size() - at - 8) fail("GEN211", "a chunk runs past the file");
      const auto body = bytes.subspan(at + 8, length);
      if (type == 0x4E4F534A) json_ = json::parse(std::string_view(reinterpret_cast<const char*>(body.data()), body.size()));
      if (type == 0x004E4942) bin_ = body;
      at += 8 + length;
    }
    if (!json_.is_object()) fail("GEN211", "no JSON chunk");
    if (json_.find("extensionsRequired") != nullptr) fail("GEN211", "extensions are required, so the geometry may be compressed");
  }
  const json::Value& json() const { return json_; }

  /** Where an accessor's data lies, after checking it fits. */
  struct View {
    const std::uint8_t* at;
    std::size_t count, stride;
    int type;
  };
  View view(std::size_t accessor, std::size_t width_of_component_list) const {
    const json::Value& a = json_["accessors"][accessor];
    if (a.find("sparse") != nullptr || a.find("bufferView") == nullptr) fail("GEN211", "a sparse accessor");
    const json::Value& v = json_["bufferViews"][static_cast<std::size_t>(a["bufferView"].as_number())];
    const std::size_t offset = static_cast<std::size_t>((a.find("byteOffset") ? a["byteOffset"].as_number() : 0) + (v.find("byteOffset") ? v["byteOffset"].as_number() : 0));
    const int type = static_cast<int>(a["componentType"].as_number());
    const std::size_t size = type == 5126 || type == 5125 ? 4 : type == 5123 ? 2 : 1;
    const std::size_t count = static_cast<std::size_t>(a["count"].as_number());
    const std::size_t stride = v.find("byteStride") ? static_cast<std::size_t>(v["byteStride"].as_number()) : size * width_of_component_list;
    if (count > 0 && offset + (count - 1) * stride + size * width_of_component_list > bin_.size()) fail("GEN211", "an accessor runs past the buffer");
    return View{bin_.data() + offset, count, stride, type};
  }

 private:
  json::Value json_;
  std::span<const std::uint8_t> bin_;
};

void append_face_normals(MeshPart& part, std::size_t first_vertex, std::size_t first_index) {
  std::vector<double> sum(part.positions.size() - 3 * first_vertex, 0);
  for (std::size_t t = first_index; t + 2 < part.indices.size(); t += 3) {
    const std::uint32_t a = part.indices[t], b = part.indices[t + 1], c = part.indices[t + 2];
    const double ux = part.positions[b * 3] - part.positions[a * 3], uy = part.positions[b * 3 + 1] - part.positions[a * 3 + 1], uz = part.positions[b * 3 + 2] - part.positions[a * 3 + 2];
    const double vx = part.positions[c * 3] - part.positions[a * 3], vy = part.positions[c * 3 + 1] - part.positions[a * 3 + 1], vz = part.positions[c * 3 + 2] - part.positions[a * 3 + 2];
    const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    for (const auto index : {a, b, c}) {
      const auto i = 3 * (index - first_vertex);
      sum[i] += nx; sum[i + 1] += ny; sum[i + 2] += nz;
    }
  }
  const auto offset = part.normals.size();
  part.normals.resize(part.positions.size(), 0);
  for (std::size_t i = 0; i + 2 < sum.size(); i += 3) {
    const double length = std::sqrt(sum[i] * sum[i] + sum[i + 1] * sum[i + 1] + sum[i + 2] * sum[i + 2]);
    if (length == 0) continue;
    for (int k = 0; k < 3; k += 1) part.normals[offset + i + k] = static_cast<float>(sum[i + k] / length);
  }
}

void append_primitive(const File& file, const json::Value& primitive, const Mat& world, MeshPart& part) {
  if (primitive.find("mode") != nullptr && primitive["mode"].as_number() != 4) fail("GEN211", "a primitive that isn't triangles");
  const json::Value& attributes = primitive["attributes"];
  const File::View pos = file.view(static_cast<std::size_t>(attributes["POSITION"].as_number()), 3);
  if (pos.type != 5126) fail("GEN211", "positions that aren't floats");
  const std::uint32_t base = static_cast<std::uint32_t>(part.positions.size() / 3);
  for (std::size_t i = 0; i < pos.count; i += 1) {
    float p[3];
    std::memcpy(p, pos.at + i * pos.stride, 12);
    const double x = p[0], y = p[1], z = p[2];
    part.positions.push_back(static_cast<float>(world[0] * x + world[4] * y + world[8] * z + world[12]));
    part.positions.push_back(static_cast<float>(world[1] * x + world[5] * y + world[9] * z + world[13]));
    part.positions.push_back(static_cast<float>(world[2] * x + world[6] * y + world[10] * z + world[14]));
  }
  std::vector<std::uint32_t> indices;
  if (const json::Value* at = primitive.find("indices")) {
    const File::View v = file.view(static_cast<std::size_t>(at->as_number()), 1);
    for (std::size_t i = 0; i < v.count; i += 1) {
      const std::uint8_t* p = v.at + i * v.stride;
      indices.push_back(v.type == 5125 ? u32(p) : v.type == 5123 ? static_cast<std::uint32_t>(p[0] | p[1] << 8) : p[0]);
    }
  } else {
    for (std::uint32_t i = 0; i < pos.count; i += 1) indices.push_back(i);
  }
  // As packages/import: indices past whole triangles are dropped.
  indices.resize(indices.size() - indices.size() % 3);
  const std::size_t first_index = part.indices.size();
  lit::Matrix4 transform;
  transform.elements = world;
  lit::Matrix3 normal_matrix;
  normal_matrix.setFromMatrix4(transform);
  const double determinant = normal_matrix.determinant();
  if (determinant < 0) {
    for (std::size_t i = 0; i < indices.size(); i += 3) std::swap(indices[i + 1], indices[i + 2]);
  }
  for (const std::uint32_t i : indices) {
    if (i >= pos.count) fail("GEN211", "an index past the vertices");
    part.indices.push_back(i + base);
  }
  const auto* attribute = attributes.find("NORMAL");
  if (!attribute || determinant == 0) {
    append_face_normals(part, base, first_index);
    return;
  }
  const auto accessor = static_cast<std::size_t>(attribute->as_number());
  const auto normal = file.view(accessor, 3);
  if (normal.type != 5126 || normal.count != pos.count || file.json()["accessors"][accessor]["type"].as_string() != "VEC3")
    fail("GEN211", "normals must be VEC3 floats, one per position");
  const bool unchanged = normal_matrix.elements == lit::Matrix3{}.elements;
  if (!unchanged) normal_matrix.invert().transpose();
  for (std::size_t i = 0; i < normal.count; ++i) {
    float n[3];
    std::memcpy(n, normal.at + i * normal.stride, sizeof n);
    if (!unchanged) {
      lit::Vector3 v(n[0], n[1], n[2]);
      v.applyNormalMatrix(normal_matrix);
      n[0] = static_cast<float>(v.x); n[1] = static_cast<float>(v.y); n[2] = static_cast<float>(v.z);
    }
    part.normals.insert(part.normals.end(), {n[0], n[1], n[2]});
  }
}


}  // namespace

std::vector<MeshPart> read_glb(std::span<const std::uint8_t> bytes) {
  try {
    File file(bytes);
    const json::Value& root = file.json();
    const json::Value* nodes = root.find("nodes");
    if (nodes == nullptr) return {};
    const json::Array& list = nodes->as_array();
    // Parents first: a node's world is its parent's times its own. Children are named by their parent, so find each one's parent.
    std::vector<int> parent(list.size(), -1);
    for (std::size_t i = 0; i < list.size(); i += 1) {
      if (const json::Value* kids = list[i].find("children")) {
        for (const json::Value& kid : kids->as_array()) parent.at(static_cast<std::size_t>(kid.as_number())) = static_cast<int>(i);
      }
    }
    std::vector<Mat> world(list.size());
    std::vector<bool> known(list.size(), false);
    const std::function<void(std::size_t, int)> resolve = [&](std::size_t i, int depth) {
      if (known[i]) return;
      if (depth > static_cast<int>(list.size())) fail("GEN211", "a node is its own ancestor");
      const Mat local = local_of(list[i]);
      if (parent[i] >= 0) { resolve(static_cast<std::size_t>(parent[i]), depth + 1); world[i] = mul(world[static_cast<std::size_t>(parent[i])], local); }
      else world[i] = local;
      known[i] = true;
    };
    std::vector<MeshPart> parts;
    const auto part_named = [&](const std::string& name) -> MeshPart& {
      const auto it = std::find_if(parts.begin(), parts.end(), [&](const MeshPart& p) { return p.name == name; });
      if (it != parts.end()) return *it;
      parts.push_back(MeshPart{.name = name});
      return parts.back();
    };
    for (std::size_t i = 0; i < list.size(); i += 1) {
      const json::Value* mesh = list[i].find("mesh");
      if (mesh == nullptr) continue;
      resolve(i, 0);
      const json::Value* named = list[i].find("name");
      MeshPart& part = part_named(named != nullptr && !named->as_string().empty() ? named->as_string() : "part");
      for (const json::Value& primitive : root["meshes"][static_cast<std::size_t>(mesh->as_number())]["primitives"].as_array()) {
        append_primitive(file, primitive, world[i], part);
        if (const json::Value* material = primitive.find("material")) {
          const json::Value& m = root["materials"][static_cast<std::size_t>(material->as_number())];
          if (const json::Value* pbr = m.find("pbrMetallicRoughness")) {
            const auto base = numbers<4>(pbr->find("baseColorFactor"), {1, 1, 1, 1});
            for (int k = 0; k < 3; k += 1) part.colour[static_cast<std::size_t>(k)] = static_cast<int>(base[static_cast<std::size_t>(k)] * 255 + 0.5);
          }
        }
      }
    }
    return parts;
  } catch (const json::Error& e) {
    fail("GEN211", e.what());
  }
}

}  // namespace keel::generate
