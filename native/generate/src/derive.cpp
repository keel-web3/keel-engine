#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "keel/dmath.hpp"
#include "keel/exact/raster.hpp"
#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/targets.hpp"

namespace keel::generate {
namespace {

void put_u32(Bytes& out, std::uint32_t v) {
  for (int i = 0; i < 4; i += 1) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
std::uint32_t get_u32(std::span<const std::uint8_t> b, std::size_t& at) {
  if (at + 4 > b.size()) fail("GEN213", "short bytes");
  const std::uint32_t v = static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8 | static_cast<std::uint32_t>(b[at + 2]) << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
  at += 4;
  return v;
}
template <class T>
void put_list(Bytes& out, const std::vector<T>& list) {
  put_u32(out, static_cast<std::uint32_t>(list.size()));
  const std::size_t at = out.size();
  out.resize(at + list.size() * sizeof(T));
  if (!list.empty()) std::memcpy(out.data() + at, list.data(), list.size() * sizeof(T));
}
template <class T>
std::vector<T> get_list(std::span<const std::uint8_t> b, std::size_t& at) {
  const std::size_t n = get_u32(b, at);
  if (n > (b.size() - at) / sizeof(T)) fail("GEN213", "short bytes");
  std::vector<T> out(n);
  if (n != 0) std::memcpy(out.data(), b.data() + at, n * sizeof(T));
  at += n * sizeof(T);
  return out;
}

struct Box {
  std::array<double, 3> low{0, 0, 0}, high{0, 0, 0};
};
Box bounds_of(const MeshPart& m) {
  Box b;
  for (std::size_t i = 0; i < m.positions.size(); i += 1) {
    const double v = m.positions[i];
    const std::size_t k = i % 3;
    if (i < 3 || v < b.low[k]) b.low[k] = v;
    if (i < 3 || v > b.high[k]) b.high[k] = v;
  }
  return b;
}

constexpr double kTurn = 6.283185307179586;

}  // namespace

Bytes save_mesh(const MeshPart& m) {
  Bytes out{'K', 'M', 'S', '1'};
  put_u32(out, static_cast<std::uint32_t>(m.colour[0] | m.colour[1] << 8 | m.colour[2] << 16));
  put_list(out, m.positions);
  put_list(out, m.normals);
  put_list(out, m.indices);
  return out;
}

MeshPart load_mesh(std::span<const std::uint8_t> b) {
  if (b.size() < 8 || !std::equal(b.begin(), b.begin() + 4, "KMS1")) fail("GEN213", "not a mesh");
  std::size_t at = 4;
  MeshPart m;
  const std::uint32_t c = get_u32(b, at);
  m.colour = {static_cast<int>(c & 255), static_cast<int>(c >> 8 & 255), static_cast<int>(c >> 16 & 255)};
  m.positions = get_list<float>(b, at);
  m.normals = get_list<float>(b, at);
  m.indices = get_list<std::uint32_t>(b, at);
  return m;
}

MeshPart derive_lod(const MeshPart& mesh, double ratio) {
  if (!(ratio > 0 && ratio <= 1)) fail("GEN213", "lod ratio");
  const Box box = bounds_of(mesh);
  const double side = std::max({box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2]});
  const double cells = std::max(2.0, std::floor(ratio * 32));
  const double size = side > 0 ? side / cells : 1;
  MeshPart out;
  out.name = mesh.name;
  out.colour = mesh.colour;
  std::map<std::array<std::int64_t, 3>, std::uint32_t> cluster_of;
  std::vector<std::uint32_t> remap(mesh.positions.size() / 3);
  std::vector<std::array<double, 7>> sum;  // position, normal, count
  for (std::size_t v = 0; v < remap.size(); v += 1) {
    std::array<std::int64_t, 3> cell{};
    for (std::size_t k = 0; k < 3; k += 1) cell[k] = std::min(static_cast<std::int64_t>(cells) - 1, static_cast<std::int64_t>(std::floor((mesh.positions[v * 3 + k] - box.low[k]) / size)));
    const auto [it, fresh] = cluster_of.emplace(cell, static_cast<std::uint32_t>(sum.size()));
    if (fresh) sum.push_back({0, 0, 0, 0, 0, 0, 0});
    std::array<double, 7>& s = sum[it->second];
    for (std::size_t k = 0; k < 3; k += 1) { s[k] += mesh.positions[v * 3 + k]; s[3 + k] += mesh.normals[v * 3 + k]; }
    s[6] += 1;
    remap[v] = it->second;
  }
  for (const auto& s : sum) {
    const double length = std::sqrt(s[3] * s[3] + s[4] * s[4] + s[5] * s[5]);
    for (std::size_t k = 0; k < 3; k += 1) out.positions.push_back(static_cast<float>(s[k] / s[6]));
    for (std::size_t k = 0; k < 3; k += 1) out.normals.push_back(static_cast<float>(length > 0 ? s[3 + k] / length : 0));
  }
  for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
    const std::uint32_t a = remap[mesh.indices[t]], b = remap[mesh.indices[t + 1]], c = remap[mesh.indices[t + 2]];
    if (a == b || b == c || a == c) continue;
    out.indices.insert(out.indices.end(), {a, b, c});
  }
  return out;
}

int view_count(std::string_view view) {
  if (view == "one" || view == "iso" || view == "top" || view == "side") return 1;
  if (view == "four") return 4;
  if (view == "eight") return 8;
  if (view == "sixteen") return 16;
  fail("GEN213", "view " + std::string(view));
}

Sheet derive_sprite(const MeshPart& mesh, std::string_view view, int size) {
  const int cells = view_count(view);
  if (size < 1 || size > 1024) fail("GEN213", "sprite size");
  Sheet sheet{size * cells, size, cells, std::vector<std::uint8_t>(static_cast<std::size_t>(size * cells) * size * 4, 0)};
  const Box box = bounds_of(mesh);
  std::array<double, 3> centre{};
  double reach = 0;
  for (std::size_t k = 0; k < 3; k += 1) centre[k] = (box.low[k] + box.high[k]) / 2;
  for (std::size_t i = 0; i < mesh.positions.size(); i += 3) {
    const double x = mesh.positions[i] - centre[0], y = mesh.positions[i + 1] - centre[1], z = mesh.positions[i + 2] - centre[2];
    reach = std::max(reach, std::sqrt(x * x + y * y + z * z));
  }
  if (reach == 0) return sheet;
  // Far away with a long lens is near enough to parallel, and it keeps one drawing path: the exact renderer's.
  // The model is scaled to a reach of 256, so depth has the same 1/256 steps whatever units the file used.
  const double unit = 256 / reach, distance = 8192, focal = (static_cast<double>(size) / 2) * distance / (256 * 1.02);
  const exact::Camera camera{size, size, focal, distance - 512};
  for (int cell = 0; cell < cells; cell += 1) {
    const double yaw = view == "iso" ? kTurn / 8 : view == "side" ? kTurn / 4 : kTurn * cell / cells;
    const double pitch = view == "top" ? kTurn / 4 : view == "iso" ? 0.6154797086703874 : 0;
    const double cy = dcos(yaw), sy = dsin(yaw), cp = dcos(pitch), sp = dsin(pitch);
    const auto turn = [&](double x, double y, double z) -> std::array<double, 3> {
      const double rx = cy * x - sy * z, rz = sy * x + cy * z;
      return {rx, cp * y - sp * rz, sp * y + cp * rz};
    };
    exact::Image image(size, size);
    image.clear();
    std::vector<bool> drawn(static_cast<std::size_t>(size) * size, false);
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
      exact::Corner corners[3];
      for (int c = 0; c < 3; c += 1) {
        const std::size_t v = mesh.indices[t + static_cast<std::size_t>(c)];
        const auto p = turn((mesh.positions[v * 3] - centre[0]) * unit, (mesh.positions[v * 3 + 1] - centre[1]) * unit, (mesh.positions[v * 3 + 2] - centre[2]) * unit);
        const auto n = turn(mesh.normals[v * 3], mesh.normals[v * 3 + 1], mesh.normals[v * 3 + 2]);
        corners[c].x = p[0];
        corners[c].y = p[1];
        corners[c].z = distance - p[2];
        // Lit from over the viewer's shoulder, as a fixed number: nothing about the sprite depends on a clock or a card.
        corners[c].a[0] = 0.25 + 0.75 * std::max(0.0, n[1] * 0.5 + n[2] * 0.8 + n[0] * 0.2);
      }
      std::array<exact::Filled, 8> clipped;
      const int count = exact::clip_triangle(camera, corners, 1, clipped);
      for (int f = 0; f < count; f += 1) {
        exact::fill_triangle(image, clipped[static_cast<std::size_t>(f)], 1, [&](int x, int y, const exact::Pixel& p, std::uint8_t* rgba) {
          const std::int64_t light = std::clamp<std::int64_t>(p.a[0], 0, 256);
          drawn[static_cast<std::size_t>(y) * size + x] = true;
          for (int k = 0; k < 3; k += 1) rgba[k] = static_cast<std::uint8_t>(mesh.colour[static_cast<std::size_t>(k)] * light >> 8);
          rgba[3] = 255;
        });
      }
    }
    const std::vector<std::uint8_t> top = image.top_first();
    for (int y = 0; y < size; y += 1) {
      for (int x = 0; x < size; x += 1) {
        if (!drawn[static_cast<std::size_t>(size - 1 - y) * size + x]) continue;
        std::memcpy(sheet.rgba.data() + (static_cast<std::size_t>(y) * sheet.width + cell * size + x) * 4, top.data() + (static_cast<std::size_t>(y) * size + x) * 4, 4);
      }
    }
  }
  return sheet;
}

Bytes save_sheet(const Sheet& s) {
  Bytes out{'K', 'S', 'H', '1'};
  put_u32(out, static_cast<std::uint32_t>(s.width));
  put_u32(out, static_cast<std::uint32_t>(s.height));
  put_u32(out, static_cast<std::uint32_t>(s.cells));
  put_list(out, s.rgba);
  return out;
}

Sheet load_sheet(std::span<const std::uint8_t> b) {
  if (b.size() < 8 || !std::equal(b.begin(), b.begin() + 4, "KSH1")) fail("GEN213", "not a sheet");
  std::size_t at = 4;
  Sheet s;
  s.width = static_cast<int>(get_u32(b, at));
  s.height = static_cast<int>(get_u32(b, at));
  s.cells = static_cast<int>(get_u32(b, at));
  s.rgba = get_list<std::uint8_t>(b, at);
  return s;
}

TileSet derive_tiles(const Sheet& sheet, int size, int colours) {
  if (size < 1 || size > sheet.height || colours < 1 || colours > 255) fail("GEN213", "tile size or colours");
  TileSet out;
  out.size = size;
  out.cells = sheet.cells;
  // Down to size by a box filter over whole texels: a cell's colour is the sum over its covered pixels, divided once, so the rounding is one rule.
  const int source = sheet.height;
  std::vector<std::array<int, 4>> small(static_cast<std::size_t>(sheet.cells) * size * size);
  std::vector<std::array<double, 3>> seen;
  for (int cell = 0; cell < sheet.cells; cell += 1) {
    for (int y = 0; y < size; y += 1) {
      for (int x = 0; x < size; x += 1) {
        long long sum[3] = {0, 0, 0}, solid = 0, all = 0;
        for (int sy = y * source / size; sy < (y + 1) * source / size; sy += 1) {
          for (int sx = x * source / size; sx < (x + 1) * source / size; sx += 1) {
            const std::uint8_t* p = sheet.rgba.data() + (static_cast<std::size_t>(sy) * sheet.width + cell * source + sx) * 4;
            all += 1;
            if (p[3] == 0) continue;
            solid += 1;
            for (int k = 0; k < 3; k += 1) sum[k] += p[k];
          }
        }
        auto& one = small[(static_cast<std::size_t>(cell) * size + y) * size + x];
        one[3] = solid * 2 >= all && solid > 0 ? 1 : 0;
        if (one[3] == 0) continue;
        for (int k = 0; k < 3; k += 1) one[static_cast<std::size_t>(k)] = static_cast<int>(sum[k] / solid);
        seen.push_back({one[0] / 255.0, one[1] / 255.0, one[2] / 255.0});
      }
    }
  }
  out.palette.push_back({0, 0, 0});
  std::vector<Rgb> reduced;
  if (!seen.empty()) reduced = reduce_colours(seen, colours);
  for (const Rgb& c : reduced) out.palette.push_back(c);
  out.indices.resize(small.size());
  for (std::size_t i = 0; i < small.size(); i += 1) {
    if (small[i][3] == 0) continue;
    out.indices[i] = static_cast<std::uint8_t>(1 + nearest_colour({small[i][0], small[i][1], small[i][2]}, reduced));
  }
  return out;
}

Bytes save_tiles(const TileSet& t) {
  Bytes out{'K', 'T', 'L', '1'};
  put_u32(out, static_cast<std::uint32_t>(t.size));
  put_u32(out, static_cast<std::uint32_t>(t.cells));
  put_u32(out, static_cast<std::uint32_t>(t.palette.size()));
  for (const auto& c : t.palette) for (const int v : c) out.push_back(static_cast<std::uint8_t>(v));
  put_list(out, t.indices);
  return out;
}

TileSet load_tiles(std::span<const std::uint8_t> b) {
  if (b.size() < 8 || !std::equal(b.begin(), b.begin() + 4, "KTL1")) fail("GEN213", "not tiles");
  std::size_t at = 4;
  TileSet t;
  t.size = static_cast<int>(get_u32(b, at));
  t.cells = static_cast<int>(get_u32(b, at));
  const std::size_t n = get_u32(b, at);
  if (n * 3 > b.size() - at) fail("GEN213", "short bytes");
  for (std::size_t i = 0; i < n; i += 1) { t.palette.push_back({b[at], b[at + 1], b[at + 2]}); at += 3; }
  t.indices = get_list<std::uint8_t>(b, at);
  return t;
}

}  // namespace keel::generate
