// CPU reference preparation for the same LookMesh and MeshDraw inputs as MeshPass.
// Kept header-only so it adds no dependency to games which do not request capture.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "keel/bake_portrait.hpp"
#include "keel/exact/raster.hpp"
#include "keel/gpu/mesh_pass.hpp"

namespace keel::exact {
namespace mesh_detail {
using V3 = std::array<double, 3>;
inline double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline V3 unit(V3 a) {
  const double n = std::sqrt(dot(a, a));
  if (n > 0)
    for (double& v : a) v /= n;
  return a;
}
inline V3 point(const std::array<float, 16>& m, const float* p, bool position) {
  return {m[0] * double(p[0]) + m[4] * double(p[1]) + m[8] * double(p[2]) + (position ? m[12] : 0),
          m[1] * double(p[0]) + m[5] * double(p[1]) + m[9] * double(p[2]) + (position ? m[13] : 0),
          m[2] * double(p[0]) + m[6] * double(p[1]) + m[10] * double(p[2]) + (position ? m[14] : 0)};
}
inline V3 normal(const std::array<float, 16>& m, const float* n) {
  const V3 a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]};
  const V3 x = cross(b, c), y = cross(c, a), z = cross(a, b);
  const double sign = dot(a, x) < 0 ? -1 : 1;
  return unit({sign * (x[0] * n[0] + y[0] * n[1] + z[0] * n[2]), sign * (x[1] * n[0] + y[1] * n[1] + z[1] * n[2]), sign * (x[2] * n[0] + y[2] * n[1] + z[2] * n[2])});
}
inline bool hidden(const gpu::MeshDraw& draw, int part, std::string& why) {
  if (draw.parts.empty()) return false;
  if (part < 0 || std::size_t(part) * 16 + 16 > draw.parts.size()) {
    why = "part pose is incomplete";
    return true;
  }
  const float* m = draw.parts.data() + std::size_t(part) * 16;
  bool zero = true, identity = true;
  for (int i = 0; i < 16; ++i) {
    zero &= m[i] == 0;
    identity &= m[i] == (i % 5 == 0 ? 1 : 0);
  }
  if (!zero && !identity) why = "animated part transforms are not supported by the exact mesh path";
  return zero || !identity;
}
}  // namespace mesh_detail

/** The mesh part of a reference scene. Positions and transforms are the normal MeshPass inputs, relative to the eye.
    Unsupported material/geometry features return false; callers must not use a partial result as an exact frame. */
inline bool mesh_scene(Image& image, const Camera& camera, const std::array<double, 3>& right, const std::array<double, 3>& up, const std::array<double, 3>& forward,
                       const gpu::MeshStyle& style, const std::vector<gpu::MeshDraw>& draws, const std::map<int, gpu::LookMesh>& meshes, const LookTable& table, std::string& why) {
  using namespace mesh_detail;
  why.clear();
  if (camera.width != image.width || camera.height != image.height || !(camera.focal > 0) || !std::isfinite(camera.focal) || !(camera.near > 0) || !std::isfinite(camera.near)) {
    why = "invalid exact camera";
    return false;
  }
  const std::size_t count = std::size_t(image.width) * image.height;
  std::vector<std::uint8_t> indexed(count * 4, 0);
  std::vector<int> looks(count, -1);
  std::vector<std::uint64_t> owners(count, 0);
  std::set<int> used;
  for (const auto& light : style.lights) {
    if (light.dir || light.cone || light.tint != 0 || light.owner != 0) {
      why = "directional, tinted or owner-specific point lights are not supported by the exact mesh path";
      return false;
    }
    if (!std::isfinite(light.radius) || !std::isfinite(light.intensity) || !std::all_of(light.pos.begin(), light.pos.end(), [](double v) { return std::isfinite(v); })) {
      why = "point light is not finite";
      return false;
    }
  }
  const V3 sun_value = style.sun.value_or(V3{0, 1, 0});
  if (!std::all_of(sun_value.begin(), sun_value.end(), [](double v) { return std::isfinite(v); }) || !std::isfinite(style.ambient.value_or(0.35)) ||
      !std::isfinite(style.dither.value_or(0.9)) || !std::isfinite(style.bloom.value_or(3))) {
    why = "mesh style is not finite";
    return false;
  }
  const V3 sun = unit(sun_value);
  if (style.fog || style.filter || style.mark_filter || style.weather || style.mirror || style.time || style.dither_anchor_sprite || style.tie || style.ids || style.gap ||
      (style.screen && *style.screen != 4) || (style.outline && *style.outline != 0 && *style.outline != 3)) {
    why = "fog, filters, weather, mirrors, custom screens or time-based shaders are not supported by the exact mesh path";
    return false;
  }
  for (const auto& draw : draws) {
    const auto found = meshes.find(draw.mesh);
    if (found == meshes.end()) {
      why = "mesh bytes are unavailable to the exact renderer";
      return false;
    }
    const auto& mesh = found->second;
    if (draw.look < 0 || draw.look >= table.count() || !std::isfinite(draw.light) || !std::isfinite(draw.fade) || mesh.indices.size() % 3 != 0) {
      why = "invalid mesh look, light, fade or triangle indices";
      return false;
    }
    const std::size_t vertices = mesh.positions.size() / 3;
    if (mesh.positions.size() != vertices * 3 || mesh.normals.size() != vertices * 3 || mesh.attrs.size() != vertices * 4) {
      why = "invalid exact mesh streams";
      return false;
    }
    for (float value : draw.matrix)
      if (!std::isfinite(value) || std::fabs(value) > 1e12) {
        why = "mesh transform is out of range";
        return false;
      }
    for (float value : mesh.positions)
      if (!std::isfinite(value) || std::fabs(value) > 1e9) {
        why = "mesh position is out of range";
        return false;
      }
    for (float value : mesh.normals)
      if (!std::isfinite(value) || std::fabs(value) > 1e9) {
        why = "mesh normal is out of range";
        return false;
      }
    for (std::size_t v = 0; v < vertices; ++v) {
      const V3 p = point(draw.matrix, mesh.positions.data() + v * 3, true);
      if (!std::all_of(p.begin(), p.end(), [](double value) { return std::isfinite(value) && std::fabs(value) <= 1e12; })) {
        why = "transformed mesh position is out of range";
        return false;
      }
    }
    for (float value : mesh.attrs)
      if (!std::isfinite(value) || std::fabs(value) > 1e6) {
        why = "mesh attribute is out of range";
        return false;
      }
  }
  std::vector<std::array<std::uint8_t, 3>> emission(count);
  std::unique_ptr<Image> shadow;
  Camera shadow_camera;
  V3 shadow_right{}, shadow_up{};
  double shadow_distance = 0;
  const double shadow_strength = style.shadows ? style.shadows->strength.value_or(0.75) : 0;
  if (!std::isfinite(shadow_strength) || shadow_strength < 0 || shadow_strength > 1 || style.bloom.value_or(3) < 0 || style.bloom.value_or(3) > 16) {
    why = "shadow or bloom setting is out of range";
    return false;
  }
  if (shadow_strength > 0) {
    if (!style.shadows->reach || !style.shadows->cull) {
      why = "unbounded or uncullable shadows are not supported by the exact mesh path";
      return false;
    }
    const double shadow_size = style.shadows->size.value_or(1024);
    const double reach = style.shadows->reach.value_or(3000.0);
    if (!std::isfinite(shadow_size) || shadow_size < 64 || shadow_size > 2048 || std::floor(shadow_size) != shadow_size || !(reach > 0) || !std::isfinite(reach) || reach > 1e9) {
      why = "invalid shadow size or reach";
      return false;
    }
    const int size = int(shadow_size);
    const V3 shadow_forward{-sun[0], -sun[1], -sun[2]};
    const V3 vertical = std::fabs(shadow_forward[1]) < 0.9 ? V3{0, 1, 0} : V3{1, 0, 0};
    shadow_right = unit(cross(shadow_forward, vertical));
    shadow_up = cross(shadow_right, shadow_forward);
    shadow_distance = reach * 4;
    shadow_camera = Camera{size, size, size * shadow_distance / (2 * reach), 0.5};
    shadow = std::make_unique<Image>(size, size);
    for (const auto& draw : draws) {
      if (draw.fade <= 0) continue;
      const auto it = meshes.find(draw.mesh);
      if (it == meshes.end()) {
        why = "mesh bytes are unavailable to the exact renderer";
        return false;
      }
      const auto& mesh = it->second;
      const std::size_t vertices = mesh.positions.size() / 3;
      if (mesh.positions.size() != vertices * 3 || mesh.attrs.size() != vertices * 4) {
        why = "invalid exact mesh streams";
        return false;
      }
      const V3 centre{draw.matrix[12], draw.matrix[13], draw.matrix[14]};
      if (dot(centre, centre) > reach * reach * 16) continue;
      std::vector<Corner> points(vertices);
      for (std::size_t v = 0; v < vertices; ++v) {
        const V3 p = point(draw.matrix, mesh.positions.data() + v * 3, true);
        points[v].x = dot(p, shadow_right);
        points[v].y = dot(p, shadow_up);
        points[v].z = shadow_distance - dot(p, sun);
      }
      for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const auto a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
        if (a >= vertices || b >= vertices || c >= vertices) {
          why = "mesh index is out of range";
          return false;
        }
        const int part = int(mesh.attrs[a * 4 + 3] + 0.5f);
        if (hidden(draw, part, why)) {
          if (!why.empty()) return false;
          continue;
        }
        const Corner tri[3] = {points[a], points[b], points[c]};
        const Corner reverse[3] = {tri[0], tri[2], tri[1]};
        const auto depth_only = [](int, int, const Pixel&, std::uint8_t*) {};
        draw_triangle(*shadow, shadow_camera, tri, 0, depth_only);
        draw_triangle(*shadow, shadow_camera, reverse, 0, depth_only);
      }
    }
  }
  for (const auto& draw : draws) {
    if (draw.fade <= 0) continue;
    const auto it = meshes.find(draw.mesh);
    if (it == meshes.end()) {
      why = "mesh bytes are unavailable to the exact renderer";
      return false;
    }
    const auto& mesh = it->second;
    if (draw.look < 0) {
      why = "mesh has no exact look";
      return false;
    }
    for (float value : draw.matrix)
      if (!std::isfinite(value)) {
        why = "mesh transform is not finite";
        return false;
      }
    const std::size_t vertices = mesh.positions.size() / 3;
    if (mesh.positions.size() != vertices * 3 || mesh.normals.size() != vertices * 3 || mesh.attrs.size() != vertices * 4) {
      why = "invalid exact mesh streams";
      return false;
    }
    if (!mesh.facade.empty() || !mesh.bodies.empty()) {
      why = "facade or body-space mesh shaders are not supported by the exact renderer";
      return false;
    }
    if (draw.wipe || draw.chunk != 1 || draw.range || draw.flash != 0 || draw.anchor || draw.owner != 0 || draw.seam != 0 || draw.marked ||
        draw.snow != 1) {
      why = "wipe, chunk, range, flash or per-object effects are not supported by the exact renderer";
      return false;
    }
    // A faded draw uses the same screen-door pattern as MeshPass. Draw into its
    // own depth so discarded pixels cannot hide the geometry behind them.
    std::unique_ptr<Image> faded;
    if (draw.fade < 0.999) {
      faded = std::make_unique<Image>(image.width, image.height);
      faded->depth = image.depth;
    }
    static constexpr int bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const auto keeps = [&](int x, int y) {
      const double threshold = (bayer[(y & 3) * 4 + (x & 3)] + 0.5) / 16.0;
      return draw.fade_invert ? threshold >= 1 - draw.fade : threshold < draw.fade;
    };
    Image& target = faded ? *faded : image;
    for (std::size_t k = 0; k < vertices; ++k)
      if (mesh.attrs[k * 4 + 1] != 0 || mesh.attrs[k * 4 + 2] != 0) {
        why = "surface-coordinate materials are not supported by the exact renderer";
        return false;
      }
    std::vector<Corner> points(vertices);
    for (std::size_t v = 0; v < vertices; ++v) {
      const V3 p = point(draw.matrix, mesh.positions.data() + v * 3, true), n = normal(draw.matrix, mesh.normals.data() + v * 3);
      for (int k = 0; k < 3; ++k)
        if (!std::isfinite(p[std::size_t(k)]) || !std::isfinite(n[std::size_t(k)]) || std::fabs(p[std::size_t(k)]) > 1e12) {
          why = "mesh vertex is out of range";
          return false;
        }
      auto& out = points[v];
      out.x = dot(p, right);
      out.y = dot(p, up);
      out.z = dot(p, forward);
      for (int k = 0; k < 3; ++k) out.a[std::size_t(k)] = n[std::size_t(k)];
    }
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
      const auto a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
      if (a >= vertices || b >= vertices || c >= vertices) {
        why = "mesh index is out of range";
        return false;
      }
      const int slot = int(mesh.attrs[a * 4] + 0.5f), part = int(mesh.attrs[a * 4 + 3] + 0.5f);
      if (slot < 0 || slot >= 32 || int(mesh.attrs[b * 4] + 0.5f) != slot || int(mesh.attrs[c * 4] + 0.5f) != slot) {
        why = "a triangle has mixed or invalid material slots";
        return false;
      }
      if (int(mesh.attrs[b * 4 + 3] + 0.5f) != part || int(mesh.attrs[c * 4 + 3] + 0.5f) != part) {
        why = "a triangle has mixed part identities";
        return false;
      }
      if (hidden(draw, part, why)) {
        if (!why.empty()) return false;
        continue;
      }
      const Corner tri[3] = {points[a], points[b], points[c]};
      const auto shade = [&](int x, int y, const Pixel& pixel, std::uint8_t*) {
        if (faded && !keeps(x, y)) return;
        V3 n = unit({double(pixel.a[0]) / 256, double(pixel.a[1]) / 256, double(pixel.a[2]) / 256});
        if (dot(n, forward) > 0)
          for (double& v : n) v = -v;
        double diffuse = std::max(0.0, dot(n, sun));
        const double depth = double(pixel.depth) / 256.0;
        const double vx = (x + 0.5 - image.width * 0.5) * depth / camera.focal, vy = (y + 0.5 - image.height * 0.5) * depth / camera.focal;
        const V3 p{right[0] * vx + up[0] * vy + forward[0] * depth, right[1] * vx + up[1] * vy + forward[1] * depth, right[2] * vx + up[2] * vy + forward[2] * depth};
        if (shadow && diffuse > 0) {
          const double z = shadow_distance - dot(p, sun);
          if (z > shadow_camera.near) {
            const double sx = shadow_camera.width * 0.5 + dot(p, shadow_right) * shadow_camera.focal / z;
            const double sy = shadow_camera.height * 0.5 + dot(p, shadow_up) * shadow_camera.focal / z;
            int samples = 0, lit = 0;
            for (int oy = 0; oy <= 1; ++oy)
              for (int ox = 0; ox <= 1; ++ox) {
                const int ix = int(std::floor(sx - 0.5)) + ox, iy = int(std::floor(sy - 0.5)) + oy;
                if (ix < 0 || iy < 0 || ix >= shadow_camera.width || iy >= shadow_camera.height) continue;
                ++samples;
                const double nearest = double(shadow->depth[std::size_t(iy) * shadow_camera.width + ix]) / 256.0;
                if (nearest + 2.0 + 5.0 * (1.0 - diffuse) >= z) ++lit;
              }
            if (samples) diffuse *= 1.0 - shadow_strength * (1.0 - double(lit) / samples);
          }
        }
        double light = (style.ambient.value_or(0.35) + 0.1 * n[1] + 0.5 * diffuse) * draw.light;
        for (const auto& l : style.lights) {
          V3 to{l.pos[0] - p[0], l.pos[1] - p[1], l.pos[2] - p[2]};
          double d = std::sqrt(dot(to, to));
          if (d >= l.radius || l.radius <= 0) continue;
          V3 dir = unit(to);
          const double att = 1 - d / l.radius;
          light += l.intensity * att * att * (0.35 + 0.65 * std::max(0.0, dot(n, dir)));
        }
        if (std::size_t(slot) < draw.glow.size()) light += draw.glow[std::size_t(slot)];
        const auto at = std::size_t(y) * image.width + std::size_t(x);
        indexed[at * 4] = std::uint8_t(slot + 1);
        indexed[at * 4 + 1] = std::uint8_t(std::clamp(int(std::floor(light * 255 + 0.5)), 0, 255));
        looks[at] = draw.look;
        owners[at] = (std::uint64_t(&draw - draws.data() + 1) << 32) | std::uint32_t(part);
        emission[at] = {0, 0, 0};
        if (std::size_t(slot) * 4 + 3 < draw.bloom.size()) {
          const float* bloom = draw.bloom.data() + std::size_t(slot) * 4;
          for (int k = 0; k < 3; ++k) emission[at][std::size_t(k)] = std::uint8_t(std::clamp(int(bloom[k] * bloom[3] * 255 + 0.5f), 0, 255));
        }
      };
      draw_triangle(target, camera, tri, 3, shade);
      const Corner reverse[3] = {tri[0], tri[2], tri[1]};
      draw_triangle(target, camera, reverse, 3, shade);
    }
    if (faded)
      for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
          if (keeps(x, y)) image.depth[std::size_t(y) * image.width + x] = faded->depth[std::size_t(y) * image.width + x];
    used.insert(draw.look);
  }
  const int outline = int(style.outline.value_or(3));
  if (outline) {
    static constexpr int offsets[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int y = 0; y < image.height; ++y) for (int x = 0; x < image.width; ++x) {
      const auto at = std::size_t(y) * image.width + x;
      if (!owners[at]) continue;
      for (const auto& offset : offsets) {
        const int nx = x + offset[0], ny = y + offset[1];
        if (nx < 0 || ny < 0 || nx >= image.width || ny >= image.height) continue;
        const auto next = std::size_t(ny) * image.width + nx;
        if (!owners[next] || (owners[next] != owners[at] && double(image.depth[next]) > double(image.depth[at]) + 0.06 * 256)) {
          indexed[at * 4] |= 128;
          break;
        }
      }
    }
  }
  const PortraitTextures textures = textures_of(table);
  for (int look : used) {
    PortraitSprite sprite{image.width, image.height, indexed};
    for (std::size_t i = 0; i < count; ++i)
      if (looks[i] != look) sprite.rgba[i * 4] = 0;
    PaintOptions opt;
    opt.outline = outline;
    opt.dither = style.dither.value_or(0.9);
    const auto painted = paint_indexed(sprite, look, textures, opt);
    for (std::size_t i = 0; i < count; ++i)
      if (looks[i] == look && painted[i] != 0) {
        const auto colour = painted[i];
        image.rgba[i * 4] = std::uint8_t(colour);
        image.rgba[i * 4 + 1] = std::uint8_t(colour >> 8);
        image.rgba[i * 4 + 2] = std::uint8_t(colour >> 16);
        image.rgba[i * 4 + 3] = 255;
      }
  }
  if (style.bloom.value_or(3) > 0) {
    // A fixed integer box blur keeps the reference glow independent of GPU filtering.
    const int radius = std::clamp(int(style.bloom.value_or(3)), 1, 16);
    std::vector<std::array<int, 3>> horizontal(count);
    for (int y = 0; y < image.height; ++y)
      for (int x = 0; x < image.width; ++x) {
        std::array<int, 3> sum{};
        int n = 0;
        for (int dx = -radius; dx <= radius; ++dx)
          if (x + dx >= 0 && x + dx < image.width) {
            const auto& c = emission[std::size_t(y) * image.width + x + dx];
            for (int k = 0; k < 3; ++k) sum[std::size_t(k)] += c[std::size_t(k)];
            ++n;
          }
        for (int k = 0; k < 3; ++k) horizontal[std::size_t(y) * image.width + x][std::size_t(k)] = sum[std::size_t(k)] / n;
      }
    for (int y = 0; y < image.height; ++y)
      for (int x = 0; x < image.width; ++x) {
        std::array<int, 3> sum{};
        int n = 0;
        for (int dy = -radius; dy <= radius; ++dy)
          if (y + dy >= 0 && y + dy < image.height) {
            const auto& c = horizontal[std::size_t(y + dy) * image.width + x];
            for (int k = 0; k < 3; ++k) sum[std::size_t(k)] += c[std::size_t(k)];
            ++n;
          }
        const auto at = (std::size_t(y) * image.width + x) * 4;
        for (int k = 0; k < 3; ++k) image.rgba[at + k] = std::uint8_t(std::min(255, int(image.rgba[at + k]) + sum[std::size_t(k)] / n));
      }
  }
  return true;
}
}  // namespace keel::exact
