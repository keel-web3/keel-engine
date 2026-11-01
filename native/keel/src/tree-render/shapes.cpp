// Switches, small maths, wind, instance matrices, and the shapes: leaf blades, sprays, needles.
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "detail.hpp"
#include "keel/lit_core.hpp"
#include "keel/lit_geometry.hpp"

namespace keel {

using tree::clamp;
using tree::cross3;
using tree::is_zero;
using tree::kTau;
using tree::norm3;

TreeFeatures tree_features(std::string_view text) {
  TreeFeatures out;
  const auto field = [&](std::string_view name) -> bool* {
    if (name == "roots") return &out.roots;
    if (name == "leaves") return &out.leaves;
    if (name == "flowers") return &out.flowers;
    if (name == "fruit") return &out.fruit;
    if (name == "deadwood") return &out.deadwood;
    if (name == "litter") return &out.litter;
    if (name == "snow") return &out.snow;
    if (name == "fallers") return &out.fallers;
    if (name == "sway") return &out.sway;
    if (name == "shadows") return &out.shadows;
    if (name == "crownShade") return &out.crown_shade;
    if (name == "bark") return &out.bark;
    if (name == "sprays") return &out.sprays;
    if (name == "clumps") return &out.clumps;
    if (name == "rootSink") return &out.root_sink;
    if (name == "rootBreak") return &out.root_break;
    return nullptr;
  };
  std::size_t at = 0;
  while (at <= text.size()) {
    std::size_t end = at;
    while (end < text.size() && text[end] != ',' && text[end] != ' ' && text[end] != '\t' && text[end] != '\n') ++end;
    std::string_view raw = text.substr(at, end - at);
    at = end + 1;
    const std::size_t eq = raw.find('=');
    std::string_view word = raw.substr(0, eq);
    std::string_view value;
    if (eq != std::string_view::npos) {
      value = raw.substr(eq + 1);
      value = value.substr(0, value.find('='));
    }
    const bool off = word.starts_with('-') || value == "off" || value == "0" || value == "false";
    if (word.starts_with('-') || word.starts_with('+')) word.remove_prefix(1);
    if (bool* flag = field(word)) *flag = !off;
  }
  return out;
}

double tree_smoothstep(double edge0, double edge1, double value) {
  const double t = clamp((value - edge0) / (edge1 - edge0), 0, 1);
  return t * t * (3 - 2 * t);
}

std::uint32_t tree_hash32(double value) {
  std::uint32_t result = to_u32(value);
  result = (result ^ (result >> 16)) * 0x21f0aaadu;
  result = (result ^ (result >> 15)) * 0x735a2d97u;
  return result ^ (result >> 15);
}

Breeze breeze_at(double elapsed, double base, double seed) {
  const double s = std::fmod(seed, 9973) * 0.731;
  const double t = elapsed;
  const double mood = 0.5 + 0.5 * (0.6 * jsmath::sin(t * 0.047 + s) + 0.4 * jsmath::sin(t * 0.113 + s * 1.7));
  const double still = jsmath::sin(t * 0.0093 + s * 2.3) * jsmath::sin(t * 0.0151 + s * 3.1);
  const double calm = 1 - tree_smoothstep(0.72, 0.86, still);
  const double wind = js::max(0, base * (0.35 + 0.75 * mood) * calm);
  const double dir = std::fmod(s, kTau) + 0.45 * jsmath::sin(t * 0.013 + s) + 0.2 * jsmath::sin(t * 0.041 + s * 0.6);
  return {wind, dir};
}

namespace {
double gust_at(double elapsed, double along) {
  const double front = elapsed * 0.5 - along * 0.22;
  return jsmath::pow(js::max(0, jsmath::sin(front) * jsmath::sin(front * 0.43 + 1.7)), 2);
}
}  // namespace

Offset sway_at(double x, double y, double z, double elapsed, double wind, double height, double dir) {
  const double reach = clamp(y / js::max(height, 1), 0, 1.4);
  const double spread = js::min(dhypot(x, z) / js::max(height * 0.5, 0.5), 1.5);
  const double dx = jsmath::cos(dir);
  const double dz = jsmath::sin(dir);
  const double along = x * dx + z * dz;
  const double gust = gust_at(elapsed, along);
  const double lean = wind * (0.5 + 1.0 * gust) * reach * reach * 0.3 * (1 + 0.15 * jsmath::sin(elapsed * 0.9 + along * 0.4));
  const double flick = (wind * 0.022 + 0.003) * reach * (0.3 + spread) * (jsmath::sin(elapsed * 2.2 + x * 2.1 + y * 1.3) * (0.4 + gust) + 0.5 * gust);
  const double across = flick * 0.35 * jsmath::cos(elapsed * 1.7 + z * 1.9 + y);
  const double idle = 0.014 * reach * (jsmath::sin(elapsed * 0.6 + y * 0.3) + 0.6 * jsmath::sin(elapsed * 0.97 + 2.1)) * (1 - js::min(1, wind * 3) * 0.5);
  const double downwind = lean + flick;
  return {dx * downwind - dz * across + idle, dz * downwind + dx * across + idle * 0.7 * jsmath::cos(elapsed * 0.83 + x * 0.4)};
}

Flutter leaf_flutter(double elapsed, double wind, double rank, double phase, std::optional<double> along_) {
  const double along = along_ ? *along_ : phase * 2.1;
  const double idle = 0.035 * jsmath::sin(elapsed * 0.8 + rank * 31) + 0.02 * jsmath::sin(elapsed * 1.9 + rank * 57);
  const double gust = gust_at(elapsed, along);
  const double tremble = wind * (0.12 + 0.45 * gust) * jsmath::sin(elapsed * (6 + rank * 4) + rank * 40);
  const double flip = wind * gust * 1.6 * (0.6 + 0.4 * jsmath::sin(elapsed * 1.6 + rank * 19));
  return {0.35 + 0.25 * rank + idle - flip * 0.3, rank * kTau * 0.25 + tremble * 0.8 + flip, idle * 1.5 + tremble * 0.35};
}

namespace {
void write_columns(std::span<float> array, int index, const std::array<double, 12>& columns) {
  const std::size_t offset = static_cast<std::size_t>(index) * 16;
  for (std::size_t i = 0; i < 12; ++i) array[offset + i] = static_cast<float>(columns[i]);
  array[offset + 15] = 1;
}
void write_origin(std::span<float> array, int index, double x, double y, double z) {
  const std::size_t offset = static_cast<std::size_t>(index) * 16;
  array[offset + 12] = static_cast<float>(x);
  array[offset + 13] = static_cast<float>(y);
  array[offset + 14] = static_cast<float>(z);
  array[offset + 15] = 1;
}
/** a * b where a NaN on the left wins, as V8 multiplies: a compiler is free to swap the operands, and a root off the lip of no planter is NaN. */
double in_order(double a, double b) { return a != a ? a : b != b ? b : a * b; }
}  // namespace

void clear_slot(std::span<float> array, int index) {
  const std::size_t offset = static_cast<std::size_t>(index) * 16;
  std::fill_n(array.begin() + static_cast<std::ptrdiff_t>(offset), 16, 0.0F);
  array[offset + 13] = -50;
  array[offset + 15] = 1;
}

void write_box(std::span<float> array, int index, double x, double y, double z, double sx, double sy, double sz, double yaw) {
  const double c = jsmath::cos(yaw);
  const double s = jsmath::sin(yaw);
  write_columns(array, index, {c * sx, 0, -s * sx, 0, 0, sy, 0, 0, s * sz, 0, c * sz, 0});
  write_origin(array, index, x, y, z);
}

void write_slab(std::span<float> array, int index, double x, double y, double z, double dx, double dy, double dz, double radius, double width, double depth, double long_) {
  const double length = dhypot(dx, dy, dz), flat = dhypot(dx, dz);
  if (length < 1e-5 || flat < 1e-5) {
    clear_slot(array, index);
    return;
  }
  const double ax = dx / length, ay = dy / length, az = dz / length;
  const double sx = dz / flat, sz = -dx / flat;
  const double nx = sz * ay, ny = sx * az - sz * ax, nz = -sx * ay;
  write_columns(array, index, {sx * width, 0, sz * width, 0, nx * depth, ny * depth, nz * depth, 0, ax * long_, ay * long_, az * long_, 0});
  const double lift = radius + depth / 2;
  write_origin(array, index, x + nx * lift, y + ny * lift, z + nz * lift);
}

void write_voxel(std::span<float> array, int index, double x, double y, double z, double size, double yaw, double flat) { write_box(array, index, x, y, z, size, size * flat, size, yaw); }

void write_segment(std::span<float> array, int index, const TreeV3& a, const TreeV3& b, double radius) {
  const double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
  const double length = dhypot(dx, dy, dz);
  if (length < 1e-5 || radius <= 0) {
    clear_slot(array, index);
    return;
  }
  const double ax = dx / length, ay = dy / length, az = dz / length;
  const double thick = js::max(radius * 2, 0.045);
  const double long_ = length + thick * 0.5;
  if (ay < -0.9999) {
    write_columns(array, index, {thick, 0, 0, 0, 0, -long_, 0, 0, 0, 0, -thick, 0});
  } else {
    const double f = 1 / (1 + ay);
    const double shear = in_order(in_order(in_order(-ax, az), f), thick);
    write_columns(array, index, {(1 - ax * ax * f) * thick, -ax * thick, shear, 0, ax * long_, ay * long_, az * long_, 0, shear, -az * thick, (1 - az * az * f) * thick, 0});
  }
  write_origin(array, index, (a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2);
}

void write_blade(std::span<float> array, int index, const TreeV3& p, const TreeV3& n, double size, const Flutter& motion, double long_) {
  double yx = n[0], yy = n[1] - motion.droop, yz = n[2];
  double l2 = dhypot(yx, yy, yz);
  if (l2 > 1e-6) {
    yx /= l2;
    yy /= l2;
    yz /= l2;
  } else {
    yx = 0;
    yy = 1;
    yz = 0;
  }
  double xx = yz, xz = -yx;
  l2 = dhypot(xx, xz);
  if (l2 > 1e-6) {
    xx /= l2;
    xz /= l2;
  } else {
    xx = 1;
    xz = 0;
  }
  double zx = -xz * yy, zy = xz * yx - xx * yz, zz = xx * yy;
  l2 = dhypot(zx, zy, zz);
  if (l2 > 1e-6) {
    zx /= l2;
    zy /= l2;
    zz /= l2;
  } else {
    zx = 0;
    zy = 0;
    zz = 0;
  }
  const double c = jsmath::cos(motion.twist);
  const double s = jsmath::sin(motion.twist);
  const double w = size * 1.05;
  const double l = size * long_ * (1 + motion.nod * 0.15);
  const auto put = [&](int offset, double value) { array[static_cast<std::size_t>(index) * 16 + static_cast<std::size_t>(offset)] = static_cast<float>(value); };
  put(0, (xx * c + zx * s) * w);
  put(1, zy * s * w);
  put(2, (xz * c + zz * s) * w);
  put(3, 0);
  put(4, yx * l);
  put(5, yy * l);
  put(6, yz * l);
  put(7, 0);
  put(8, (zx * c - xx * s) * w);
  put(9, zy * c * w);
  put(10, (zz * c - xz * s) * w);
  put(11, 0);
  put(12, p[0]);
  put(13, p[1]);
  put(14, p[2]);
  put(15, 1);
}

// ---------------------------------------------------------------- shapes

namespace {

using Doubles = std::vector<double>;

std::vector<float> floats_of(const lit::AttributePtr& attribute) {
  std::vector<float> out;
  if (!attribute) return out;
  const int length = attribute->array.length();
  out.reserve(static_cast<std::size_t>(length));
  for (int i = 0; i < length; ++i) out.push_back(static_cast<float>(attribute->array.get(i)));
  return out;
}

ShapeMesh mesh_of(const lit::Geometry& geometry) {
  ShapeMesh mesh{floats_of(geometry.getAttribute("position")), floats_of(geometry.getAttribute("normal")), floats_of(geometry.getAttribute("color")), {}};
  if (geometry.index)
    for (int i = 0; i < geometry.index->array.length(); ++i) mesh.index.push_back(static_cast<std::uint32_t>(geometry.index->array.get(i)));
  return mesh;
}

ShapeMesh colored_mesh(const Doubles& positions, const Doubles& colors) {
  auto geometry = std::make_shared<lit::Geometry>();
  geometry->setAttribute("position", std::make_shared<lit::Attribute>(lit::TypedArray(lit::ArrayKind::f32, positions), 3));
  geometry->setAttribute("color", std::make_shared<lit::Attribute>(lit::TypedArray(lit::ArrayKind::f32, colors), 3));
  geometry->computeVertexNormals();
  return mesh_of(*geometry);
}

struct BladeTone {
  double mid, margin, foot;
};
constexpr BladeTone kCrispBlade{1.22, 0.5, 0.18};
constexpr BladeTone kSoftBlade{1.08, 0.2, 0.08};

ShapeMesh blade_from(const LeafOutline& outline, double fold, double bend, const BladeTone& look) {
  double widest = outline.empty() ? 0 : outline[0][0];
  for (const auto& point : outline) widest = js::max(widest, point[0]);
  Doubles positions, colors;
  const auto push = [&](const TreeV3& point) {
    positions.insert(positions.end(), point.begin(), point.end());
    const double x = point[0], y = point[1];
    const double edge = std::fabs(x) / widest;
    const double shade = look.mid - look.margin * edge - look.foot * tree_smoothstep(0.25, 0, y);
    colors.push_back(shade);
    colors.push_back(shade * (1 + 0.04 * (1 - edge)));
    colors.push_back(shade);
  };
  for (std::size_t index = 0; index + 1 < outline.size(); ++index) {
    const double x0 = outline[index][0], y0 = outline[index][1], x1 = outline[index + 1][0], y1 = outline[index + 1][1];
    for (const double side : {-1.0, 1.0}) {
      const TreeV3 a{0, y0, bend * y0 * y0}, d{0, y1, bend * y1 * y1};
      const TreeV3 b{side * x0, y0, (fold * x0) / widest + bend * y0 * y0};
      const TreeV3 c{side * x1, y1, (fold * x1) / widest + bend * y1 * y1};
      if (side > 0)
        for (const TreeV3& point : {a, b, c, a, c, d}) push(point);
      else
        for (const TreeV3& point : {a, c, b, a, d, c}) push(point);
    }
  }
  return colored_mesh(positions, colors);
}

using Tone = std::function<TreeV3(double)>;

void needle_strip(Doubles& positions, Doubles& colors, const TreeV3& from, const TreeV3& to, const TreeV3& across, double width, const Tone& tone, double bend = 0) {
  const std::vector<double> stops = bend > 0 ? std::vector<double>{0, 0.45, 0.8, 1} : std::vector<double>{0, 0.8, 1};
  const auto point = [&](double t) { return TreeV3{from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t - bend * t * t, from[2] + (to[2] - from[2]) * t}; };
  const auto span = [&](double t) { return width * (t <= 0.8 ? 1 : 0.06); };
  for (std::size_t index = 0; index + 1 < stops.size(); ++index) {
    const double t0 = stops[index], t1 = stops[index + 1];
    const TreeV3 p0 = point(t0), p1 = point(t1);
    const double w0 = span(t0), w1 = span(t1);
    const TreeV3 a{p0[0] - across[0] * w0, p0[1] - across[1] * w0, p0[2] - across[2] * w0};
    const TreeV3 b{p0[0] + across[0] * w0, p0[1] + across[1] * w0, p0[2] + across[2] * w0};
    const TreeV3 c{p1[0] + across[0] * w1, p1[1] + across[1] * w1, p1[2] + across[2] * w1};
    const TreeV3 d{p1[0] - across[0] * w1, p1[1] - across[1] * w1, p1[2] - across[2] * w1};
    const std::array<std::pair<TreeV3, double>, 6> quad{{{a, t0}, {b, t0}, {c, t1}, {a, t0}, {c, t1}, {d, t1}}};
    for (const auto& [q, t] : quad) {
      positions.insert(positions.end(), q.begin(), q.end());
      const TreeV3 shade = tone(t);
      colors.insert(colors.end(), shade.begin(), shade.end());
    }
  }
}

void needle(Doubles& positions, Doubles& colors, const TreeV3& from, const TreeV3& to, double width, const Tone& tone, double bend = 0) {
  const TreeV3 along = norm3(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
  const TreeV3 crossed = cross3(along, {0, 1, 0});
  TreeV3 across = norm3(crossed[0], crossed[1], crossed[2]);
  if (is_zero(across)) across = {1, 0, 0};
  const TreeV3 side = cross3(along, across);
  needle_strip(positions, colors, from, to, across, width, tone, bend);
  needle_strip(positions, colors, from, to, norm3(side[0], side[1], side[2]), width, tone, bend);
}

Tone flat_tone(const TreeV3& tone) {
  return [tone](double) { return tone; };
}
Tone grey(double low, double high) {
  return [low, high](double t) {
    const double v = low + (high - low) * t;
    return TreeV3{v, v, v};
  };
}

}  // namespace

const LeafOutline& leaf_outline() {
  static const LeafOutline outline{{0, 0}, {0.09, 0.07}, {0.18, 0.26}, {0.21, 0.48}, {0.17, 0.7}, {0.09, 0.9}, {0.02, 1.06}, {0, 1.16}};
  return outline;
}
const LeafOutline& palm_leaflet() {
  static const LeafOutline outline{{0, 0}, {0.012, 0.04}, {0.026, 0.18}, {0.03, 0.4}, {0.027, 0.62}, {0.018, 0.82}, {0.008, 0.94}, {0, 1}};
  return outline;
}

ShapeMesh blade_geometry(const LeafOutline& outline, double fold, double bend) { return blade_from(outline, fold, bend, kCrispBlade); }
ShapeMesh soft_blade_geometry() { return blade_from(leaf_outline(), 0.1, 0, kSoftBlade); }

ShapeMesh spray_geometry() {
  static constexpr std::array<std::array<double, 4>, 5> kHeads{{{0, 0.2, 0, 0.56}, {0.5, -0.08, 0.12, 0.46}, {-0.34, -0.04, 0.4, 0.44}, {-0.16, -0.12, -0.46, 0.45}, {0.12, -0.42, 0.04, 0.36}}};
  Doubles positions, colors;
  const std::vector<float> corners = mesh_of(*lit::icosahedron(1, 0)).position;
  const auto h = [&](std::size_t index) { return tree::at(corners, static_cast<int>(index)); };
  for (const auto& [cx, cy, cz, r] : kHeads) {
    for (std::size_t face = 0; face + 8 < corners.size(); face += 9) {
      const double light = clamp(0.5 + ((h(face + 1) + h(face + 4) + h(face + 7)) / 3) * 0.55 + cy * 0.6, 0, 1);
      const double k = 0.74 + 0.34 * light;
      for (std::size_t corner = face; corner < face + 9; corner += 3) {
        positions.push_back(cx + h(corner) * r);
        positions.push_back(cy + h(corner + 1) * r);
        positions.push_back(cz + h(corner + 2) * r);
        colors.push_back(k);
        colors.push_back(k * (0.8 + 0.2 * light));
        colors.push_back(k * (0.88 + 0.12 * light));
      }
    }
  }
  return colored_mesh(positions, colors);
}

ShapeMesh light_sprig(std::string_view kind, double count) {
  Doubles positions, colors;
  const bool pine = kind == "pine";
  const double out = pine ? 0.32 : 0.24, rise = pine ? 0.62 : 0.3;
  const double width = (pine ? 0.075 : 0.1) * std::sqrt(10 / count);
  needle_strip(positions, colors, {0, 0, 0}, {0, 1, 0}, {1, 0, 0}, 0.025, flat_tone({0.62, 0.6, 0.58}));
  const Tone tone = [](double t) {
    const double v = 0.8 + 0.34 * t;
    return TreeV3{v, v, v};
  };
  for (double index = 0; index < count; index += 1) {
    const double t = 0.06 + (index / count) * 0.84, angle = index * 2.39996;
    const double dx = jsmath::cos(angle), dz = jsmath::sin(angle);
    needle_strip(positions, colors, {0, t, 0}, {dx * out, t + rise, dz * out}, {-dz, 0.1, dx}, width, tone);
  }
  return colored_mesh(positions, colors);
}

ShapeMesh needle_geometry(std::string_view kind) {
  Doubles positions, colors;
  const auto twig = [&](double length, const TreeV3& tone = {0.62, 0.6, 0.58}) {
    needle_strip(positions, colors, {0, 0, 0}, {0, length, 0}, {1, 0, 0}, 0.02, flat_tone(tone));
    needle_strip(positions, colors, {0, 0, 0}, {0, length, 0}, {0, 0, 1}, 0.02, flat_tone(tone));
  };
  if (kind == "pine") {
    twig(1.0);
    for (int bundle = 0; bundle < 5; ++bundle) {
      const double t = 0.12 + bundle * 0.2;
      for (int index = 0; index < 3; ++index) {
        const double angle = bundle * 2.39996 + (static_cast<double>(index) / 3) * kTau;
        const double out = 0.3 + 0.05 * index;
        needle(positions, colors, {0, t, 0}, {jsmath::cos(angle) * out, t + 0.62, jsmath::sin(angle) * out}, 0.014, grey(0.78, 1.16), 0.06);
      }
    }
  } else if (kind == "spruce") {
    twig(1.0, {0.78, 0.52, 0.36});
    const Tone wax = [](double s) { return TreeV3{0.78 + 0.24 * s, 0.82 + 0.24 * s, 0.84 + 0.26 * s}; };
    const int count = 30;
    for (int index = 0; index < count; ++index) {
      const double t = 0.04 + (static_cast<double>(index) / count) * 0.86;
      const double angle = index * 2.39996;
      const double out = 0.24;
      needle(positions, colors, {0, t, 0}, {jsmath::cos(angle) * out, t + 0.2, jsmath::sin(angle) * out}, 0.016, wax);
    }
    for (int index = 0; index < 12; ++index) {
      const double angle = (static_cast<double>(index) / 12) * kTau + 0.2;
      const double lift = index % 2 == 0 ? 0.24 : 0.08;
      needle(positions, colors, {0, 0.96, 0}, {jsmath::cos(angle) * 0.24, 1.0 + lift, jsmath::sin(angle) * 0.24}, 0.016, wax);
    }
    needle_strip(positions, colors, {0, 0.94, 0}, {0, 1.08, 0}, {1, 0, 0}, 0.05, flat_tone({1.25, 0.95, 0.62}));
    needle_strip(positions, colors, {0, 0.94, 0}, {0, 1.08, 0}, {0, 0, 1}, 0.05, flat_tone({1.25, 0.95, 0.62}));
  } else {
    twig(1.1);
    const int pairs = 9;
    for (int index = 0; index < pairs; ++index) {
      const double t = 0.08 + (static_cast<double>(index) / pairs) * 0.92;
      const double out = 0.24 * jsmath::sin(kPi * (0.2 + 0.8 * (1 - t))) + 0.06;
      for (const double side : {-1.0, 1.0}) needle_strip(positions, colors, {0, t, 0}, {side * out, t + out * 0.35, 0}, {0, 0.4, 1}, 0.035, grey(0.8, 1.12));
    }
  }
  return colored_mesh(positions, colors);
}

std::shared_ptr<const TreeShapes> tree_shapes() {
  static std::mutex lock;
  static std::weak_ptr<const TreeShapes> held;
  const std::lock_guard<std::mutex> guard(lock);
  if (auto hit = held.lock()) return hit;
  auto made = std::make_shared<const TreeShapes>(TreeShapes{mesh_of(*lit::cylinder(0.5, 0.5, 1, 7, 1)), mesh_of(*lit::icosahedron(0.56, 0)), blade_geometry(), mesh_of(*lit::icosahedron(0.55, 1)), mesh_of(*lit::box(1, 1, 1)), soft_blade_geometry(), spray_geometry()});
  held = made;
  return made;
}

std::shared_ptr<const ShapeMesh> species_blade(std::string_view species) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const ShapeMesh>> held;
  const std::string key = species == "palm" || tree::is_needle(species) ? std::string(species) : "broad";
  const std::lock_guard<std::mutex> guard(lock);
  if (auto hit = held[key].lock()) return hit;
  auto made = std::make_shared<const ShapeMesh>(key == "palm" ? blade_geometry(palm_leaflet(), 0.014, 0.24) : key == "broad" ? blade_geometry() : needle_geometry(key));
  held[key] = made;
  return made;
}

const OrnamentLook& ornament_look(std::string_view kind, std::string_view species) {
  static const std::map<std::string, OrnamentLook, std::less<>> kLooks{
    {"blossom", {{0.7, 0.7, 0.7}, 0, {}, "", 0.55}},
    {"catkin", {{0.35, 1.5, 0.35}, -0.75, {"#c9c27a", "#b8ae64", "#d9d394"}, "", 0.9}},
    {"candle", {{0.4, 1.2, 0.4}, 0.65, {"#e2e8b0", "#d0daa0", "#eef0c8"}, "", 0}},
    {"puff", {{0.5, 0.5, 0.5}, 0.1, {"#f2d33c", "#f7e26e", "#e6bf27"}, "", 0.6}},
    {"spadix", {{0.4, 1.2, 0.4}, -0.55, {"#efe2a6", "#e6d48a", "#f4ecc4"}, "", 0.7}},
    {"cherry", {{0.85, 0.85, 0.85}, -0.7, {"#c8102e", "#a8102a", "#e0303e"}, "#86a24c", 2.4}},
    {"acorn", {{0.5, 0.65, 0.5}, -0.45, {"#7a5a2a", "#8c6a32", "#6b4f22"}, "#7f9a4a", 2.6}},
    {"cone", {{0.5, 0.85, 0.5}, -0.6, {"#7b5733", "#6a4a2a", "#8a6640"}, "#6d8a4c", 2.4}},
    {"coconut", {{1, 1.1, 1}, -0.7, {"#7c9a36", "#6b8a2e", "#6a5230"}, "#86ab3e", 3.2}},
    {"pod", {{0.35, 1.8, 0.6}, -0.9, {"#8a6a3a", "#9a7a46", "#7a5c30"}, "#8aa058", 1.4}},
    {"samara", {{0.8, 0.95, 0.16}, -0.55, {"#b99a5c", "#a8844a", "#c9ab6e"}, "#a4bf62", 0.45}},
    {"bell", {{0.85, 0.95, 0.85}, -1.1, {"#f6f1e2", "#efe6cc", "#fbf8ee"}, "", 0.8}},
    {"gourd", {{0.8, 1.4, 0.8}, -1.6, {"#9c9474", "#8c8466", "#aaa282"}, "#83905c", 3}},
    {"apple", {{1.4, 1.35, 1.4}, -0.6, {"#c8202a", "#e0402c", "#a81c26"}, "#9ab84c", 2.6}},
    {"pear", {{1.1, 1.6, 1.1}, -0.75, {"#c8d84a", "#d8e060", "#a8b838"}, "#8fb04a", 2.6}},
    {"peach", {{1.35, 1.35, 1.35}, -0.5, {"#f29a5c", "#f8b878", "#e8604a"}, "#a8b860", 2.4}},
    {"plum", {{1.2, 1.35, 1.2}, -0.65, {"#7b3fa0", "#b77ad1", "#5e2c80"}, "#8aa04a", 2.4}},
    {"orange", {{1.4, 1.4, 1.4}, -0.5, {"#ff8a00", "#ff9e1a", "#f07000"}, "#b8d468", 2.6}},
    {"lemon", {{1.15, 1.5, 1.15}, -0.55, {"#fff23a", "#fff680", "#f0dc20"}, "#7aa03e", 2.6}},
    {"fig", {{1.3, 1.5, 1.3}, -0.4, {"#5a2a4a", "#7a3c64", "#46203a"}, "#a8b86a", 2.2}},
    {"mango", {{1.25, 1.8, 1.25}, -0.95, {"#f0a020", "#e8602a", "#c8c03a"}, "#6a9a3a", 3}},
  };
  static const OrnamentLook kWillowCatkin{{0.28, 0.85, 0.28}, 0.45, {"#e9e6cf", "#f2edb0", "#d8d4b8"}, "", 0.9};
  static const OrnamentLook kNoLook{};
  static const OrnamentLook kSpruceCone{{0.4, 1.0, 0.4}, -0.6, {"#a58256", "#8f6c46", "#b8966a"}, "#7a5f55", 2.4};
  if (kind == "catkin" && species == "willow") return kWillowCatkin;
  if (kind == "cone" && species == "spruce") return kSpruceCone;
  const auto hit = kLooks.find(kind);
  return hit == kLooks.end() ? kNoLook : hit->second;
}

}  // namespace keel
