// packages/bake/src/mesh-lod.ts, shader-lod.ts, shadow-mesh-lod.ts, shadow-view.ts, grid.ts, fx.ts and filters.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/bake_view.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

double fround(double x) { return static_cast<float>(x); }
double column_dot(Span m, std::size_t a, std::size_t b) { return m[a] * m[b] + m[a + 1] * m[b + 1] + m[a + 2] * m[b + 2]; }

struct Range {
  double min, max, error;
};
Range range_of(const V3d& axis, const Projection& view, Span lo, Span hi, Span model, double error) {
  double center = 0, radius = 0, scale2 = 0;
  for (std::size_t i = 0; i < 3; i += 1) {
    const double a = axis[0] * model[i * 4] + axis[1] * model[i * 4 + 1] + axis[2] * model[i * 4 + 2];
    center += a * (lo[i] + hi[i]) * .5;
    radius += std::fabs(a) * (hi[i] - lo[i]) * .5;
    scale2 += a * a;
    center += axis[i] * (model[12 + i] - view.origin[i]);
  }
  return {center - radius, std::fabs(center) + radius, error * std::sqrt(scale2)};
}

}  // namespace

double projected_mesh_error(const Projection& view, Span lo, Span hi, Span model, double error) {
  if (!(error >= 0) || !std::isfinite(error)) return kInf;
  const Range x = range_of(view.right, view, lo, hi, model, error), y = range_of(view.up, view, lo, hi, model, error);
  if (!view.persp) return view.k * js::max(x.error, y.error);
  const Range z = range_of(view.forward, view, lo, hi, model, error);
  if (z.min - z.error <= view.clip_near.value_or(.05)) return kInf;
  const double focal = view.height / (2 * view.tan_half_fov);
  return focal * js::max(x.error + x.max * z.error / z.min, y.error + y.max * z.error / z.min) / (z.min - z.error);
}

bool shader_lod_footprint_eligible(const Projection& view, Span lo, Span hi, Span model, double max_pixels) {
  const double diameter = dhypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
  return projected_mesh_error(view, lo, hi, model, diameter) <= max_pixels;
}

bool shader_lod_eligible(const Projection& view, Span lo, Span hi, Span model, double error, double max_pixels) {
  if (!(error >= 0) || !std::isfinite(error)) return false;
  if (!(max_pixels > 0) || !std::isfinite(max_pixels) || model.size() != 16) return false;
  if (model[3] != 0 || model[7] != 0 || model[11] != 0 || model[15] != 1) return false;
  for (std::size_t i = 0; i < 16; i += 1) if (!std::isfinite(model[i])) return false;
  const double scale2 = column_dot(model, 0, 0), tolerance = scale2 * 1e-5;
  if ((!(scale2 > 1e-12) || scale2 > 1e36) || std::fabs(column_dot(model, 4, 4) - scale2) > tolerance || std::fabs(column_dot(model, 8, 8) - scale2) > tolerance
      || std::fabs(column_dot(model, 0, 4)) > tolerance || std::fabs(column_dot(model, 0, 8)) > tolerance || std::fabs(column_dot(model, 4, 8)) > tolerance) return false;
  const double det = model[0] * (model[5] * model[10] - model[6] * model[9]) - model[4] * (model[1] * model[10] - model[2] * model[9]) + model[8] * (model[1] * model[6] - model[2] * model[5]);
  if (!(det > 0)) return false;
  const double epsilon = std::ldexp(1.0, -24), gamma = 7 * epsilon / (1 - 7 * epsilon);
  double round2 = 0;
  for (std::size_t row = 0; row < 3; row += 1) {
    const double translation = model[12 + row], tf = fround(translation);
    double magnitude = std::fabs(tf), rounding = std::fabs(tf - translation);
    for (std::size_t axis = 0; axis < 3; axis += 1) {
      const double extent = js::max(std::fabs(lo[axis]), std::fabs(hi[axis]));
      const double value = model[axis * 4 + row], vf = fround(value);
      magnitude += extent * std::fabs(vf);
      rounding += extent * std::fabs(vf - value);
    }
    const double e = rounding + gamma * magnitude;
    round2 += e * e;
  }
  const double transform_error = 2 * std::sqrt(round2 / scale2);
  const double diameter = dhypot(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
  const double residual = (std::fabs(column_dot(model, 4, 4) - scale2) + std::fabs(column_dot(model, 8, 8) - scale2)
                           + 2 * (std::fabs(column_dot(model, 0, 4)) + std::fabs(column_dot(model, 0, 8)) + std::fabs(column_dot(model, 4, 8)))) / scale2;
  const double guarded = error + transform_error + diameter * residual;
  const double world_diameter = diameter * std::sqrt(scale2);
  if (!(world_diameter >= 1e-4 && world_diameter <= 1e5)) return false;
  if (guarded > diameter) return false;
  const double footprint = projected_mesh_error(view, lo, hi, model, diameter);
  return footprint <= max_pixels && footprint * guarded / diameter < .25;
}

ShadowError shadow_mesh_error(Span light, Span model, Span lo, Span hi, double error, double size) {
  const ShadowError none{kInf, kInf};
  if (!(error >= 0) || !std::isfinite(error) || !(size > 0) || !std::isfinite(size) || lo.size() != 3 || hi.size() != 3 || light.size() != 16 || model.size() != 16) return none;
  for (std::size_t i = 0; i < 16; i += 1) if (!std::isfinite(light[i]) || !std::isfinite(model[i])) return none;
  for (std::size_t i = 0; i < 3; i += 1) if (!std::isfinite(lo[i]) || !std::isfinite(hi[i]) || lo[i] > hi[i]) return none;
  if (model[3] != 0 || model[7] != 0 || model[11] != 0 || model[15] != 1) return none;
  if (light[3] != 0 || light[7] != 0 || light[11] != 0 || light[15] != 1) return none;
  const double epsilon = std::ldexp(1.0, -24), gamma = 7 * epsilon / (1 - 7 * epsilon);
  V3d extent{};
  for (std::size_t i = 0; i < 3; i += 1) extent[i] = js::max(std::fabs(lo[i]), std::fabs(hi[i])) + error;
  const double local_error = error + 2 * epsilon * dlen(extent);
  V3d magnitude{}, rounding{};
  for (std::size_t row = 0; row < 3; row += 1) {
    const double t = model[12 + row], tf = fround(t);
    magnitude[row] = std::fabs(tf);
    rounding[row] = std::fabs(tf - t);
    for (std::size_t axis = 0; axis < 3; axis += 1) {
      const double v = model[axis * 4 + row], vf = fround(v);
      magnitude[row] += extent[axis] * std::fabs(vf);
      rounding[row] += extent[axis] * std::fabs(vf - v);
    }
    rounding[row] += gamma * magnitude[row];
  }
  const auto displacement = [&](std::size_t row) {
    double scale2 = 0, round = std::fabs(fround(light[12 + row]) - light[12 + row]), clip_magnitude = std::fabs(fround(light[12 + row]));
    for (std::size_t axis = 0; axis < 3; axis += 1) {
      double a = 0;
      for (std::size_t j = 0; j < 3; j += 1) a += fround(light[j * 4 + row]) * model[axis * 4 + j];
      const double l = light[axis * 4 + row], lf = fround(l);
      scale2 += a * a;
      round += std::fabs(lf) * rounding[axis] + std::fabs(lf - l) * magnitude[axis];
      clip_magnitude += std::fabs(lf) * magnitude[axis];
    }
    return local_error * std::sqrt(scale2) + 2 * (round + gamma * clip_magnitude);
  };
  return {size * .5 * js::max(displacement(0), displacement(1)), .5 * displacement(2)};
}

std::optional<ShadowView> shadow_view(std::span<const ShadowBox> receivers, std::span<const ShadowBox> candidates, const V3d& sun, double size, bool cull) {
  if (receivers.empty()) return std::nullopt;
  double length = dhypot(sun[0], sun[1], sun[2]);
  if (length == 0 || std::isnan(length)) length = 1;
  const V3d f{-sun[0] / length, -sun[1] / length, -sun[2] / length};
  if (f[0] == 0 && f[1] == 0 && f[2] == 0) return std::nullopt;
  const V3d up = std::fabs(f[1]) > .95 ? V3d{0, 0, 1} : V3d{0, 1, 0};
  V3d r{f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
  const double rl = dhypot(r[0], r[1], r[2]);
  for (double& x : r) x /= rl;
  const V3d u{r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
  const std::array<V3d, 3> axes{r, u, f};
  const auto projected = [&](const ShadowBox& it) {
    std::array<double, 6> out{};
    const Bounds& b = it.bounds;
    const auto& m = it.matrix;
    for (std::size_t a = 0; a < 3; a += 1) {
      const V3d& axis = axes[a];
      double center = 0, radius = 0;
      for (std::size_t j = 0; j < 3; j += 1) {
        const double v = axis[0] * m[j * 4] + axis[1] * m[j * 4 + 1] + axis[2] * m[j * 4 + 2];
        center += v * (b[j] + b[j + 3]) * .5 + axis[j] * m[12 + j];
        radius += std::fabs(v) * (b[j + 3] - b[j]) * .5;
      }
      out[a] = center - radius;
      out[a + 3] = center + radius;
    }
    return out;
  };
  V3d lo{kInf, kInf, kInf}, hi{-kInf, -kInf, -kInf};
  for (const ShadowBox& receiver : receivers) {
    const auto b = projected(receiver);
    for (std::size_t a = 0; a < 3; a += 1) {
      lo[a] = js::min(lo[a], b[a]);
      hi[a] = js::max(hi[a], b[a + 3]);
    }
  }
  for (std::size_t a = 0; a < 3; a += 1) if (!std::isfinite(lo[a]) || !std::isfinite(hi[a])) return std::nullopt;
  const double pad = .25, px = (hi[0] - lo[0] + 2 * pad) / js::max(1, size - 2) + pad, py = (hi[1] - lo[1] + 2 * pad) / js::max(1, size - 2) + pad;
  ShadowView out;
  double front = lo[2];
  std::vector<std::size_t> kept;
  for (std::size_t c = 0; c < candidates.size(); c += 1) {
    const auto b = projected(candidates[c]);
    const bool overlaps = b[3] >= lo[0] - px && b[0] <= hi[0] + px && b[4] >= lo[1] - py && b[1] <= hi[1] + py && b[2] <= hi[2] + pad;
    if (overlaps) {
      kept.push_back(c);
      front = js::min(front, b[2]);
    }
  }
  const double sx = 2 / js::max(.5, hi[0] - lo[0] + 2 * px), sy = 2 / js::max(.5, hi[1] - lo[1] + 2 * py), sz = 1 / js::max(.5, hi[2] - front + 2 * pad);
  const double cx = (lo[0] + hi[0]) * .5, cy = (lo[1] + hi[1]) * .5;
  if (cull) out.casters = std::move(kept);
  else for (std::size_t c = 0; c < candidates.size(); c += 1) out.casters.push_back(c);
  const std::array<double, 16> m{r[0] * sx, u[0] * sy, f[0] * sz, 0, r[1] * sx, u[1] * sy, f[1] * sz, 0, r[2] * sx, u[2] * sy, f[2] * sz, 0, -cx * sx, -cy * sy, -(front - pad) * sz, 1};
  for (std::size_t i = 0; i < 16; i += 1) out.matrix[i] = static_cast<float>(m[i]);
  return out;
}

namespace {

std::int32_t to_int32(double x) {
  if (!std::isfinite(x)) return 0;
  const double t = std::fmod(std::trunc(x), 4294967296.0);
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(t)));
}
int clz32(std::uint32_t x) {
  int n = 0;
  while (n < 32 && !(x & (0x80000000u >> n))) n += 1;
  return n;
}

}  // namespace

Grid::Grid(const GridOptions& o) : cell_(o.cell), inv_(1 / o.cell), capacity_(o.capacity) {
  if (!(o.cell > 0)) throw std::range_error("A grid's cell size must be positive.");
  const auto c2 = static_cast<std::uint32_t>(std::ceil(o.capacity * 2.0));
  const std::int32_t buckets = std::int32_t{1} << std::max(8, 32 - clz32(c2 - 1));
  mask_ = buckets - 1;
  head_.assign(static_cast<std::size_t>(buckets), -1);
  const auto n = static_cast<std::size_t>(o.capacity);
  next_.assign(n, -1);
  prev_.assign(n, -1);
  bucket_of_.assign(n, -1);
  cx_.assign(n, 0);
  cz_.assign(n, 0);
  px_.assign(n, 0);
  pz_.assign(n, 0);
  pr_.assign(n, 0);
}

std::int32_t Grid::hash(double x, double z) const {
  const std::uint32_t a = static_cast<std::uint32_t>(to_int32(x)) * 0x9e3779b1u, b = static_cast<std::uint32_t>(to_int32(z)) * 0x85ebca77u;
  return static_cast<std::int32_t>(a ^ b) & mask_;
}

void Grid::unlink(int id) {
  const auto i = static_cast<std::size_t>(id);
  const std::int32_t b = bucket_of_[i];
  if (b < 0) return;
  const std::int32_t p = prev_[i], n = next_[i];
  if (p >= 0) next_[static_cast<std::size_t>(p)] = n; else head_[static_cast<std::size_t>(b)] = n;
  if (n >= 0) prev_[static_cast<std::size_t>(n)] = p;
  bucket_of_[i] = -1;
  count_ -= 1;
}

void Grid::link(int id, std::int32_t b) {
  const auto i = static_cast<std::size_t>(id);
  const std::int32_t h = head_[static_cast<std::size_t>(b)];
  next_[i] = h;
  prev_[i] = -1;
  if (h >= 0) prev_[static_cast<std::size_t>(h)] = id;
  head_[static_cast<std::size_t>(b)] = id;
  bucket_of_[i] = b;
  count_ += 1;
}

template <class Visit>
void Grid::scan(double x0, double z0, double x1, double z1, Visit visit) const {
  const double a0 = std::floor((x0 - max_r_) * inv_), a1 = std::floor((x1 + max_r_) * inv_), b0 = std::floor((z0 - max_r_) * inv_), b1 = std::floor((z1 + max_r_) * inv_);
  if ((a1 - a0 + 1) * (b1 - b0 + 1) > count_ * 2 + 64) {
    for (int id = 0; id < capacity_; id += 1) {
      const auto i = static_cast<std::size_t>(id);
      if (bucket_of_[i] >= 0 && cx_[i] >= a0 && cx_[i] <= a1 && cz_[i] >= b0 && cz_[i] <= b1) visit(id);
    }
    return;
  }
  for (double a = a0; a <= a1; a += 1) {
    for (double b = b0; b <= b1; b += 1) {
      for (std::int32_t id = head_[static_cast<std::size_t>(hash(a, b))]; id >= 0; id = next_[static_cast<std::size_t>(id)]) {
        if (cx_[static_cast<std::size_t>(id)] == a && cz_[static_cast<std::size_t>(id)] == b) visit(id);
      }
    }
  }
}

void Grid::set(int id, double x, double z, double r) {
  if (id < 0 || id >= capacity_) throw std::range_error("Grid id " + std::to_string(id) + " is outside 0.." + std::to_string(capacity_ - 1) + ".");
  const auto i = static_cast<std::size_t>(id);
  const double a = std::floor(x * inv_), b = std::floor(z * inv_);
  px_[i] = x;
  pz_[i] = z;
  pr_[i] = r;
  if (r > max_r_) max_r_ = r;
  if (bucket_of_[i] >= 0 && cx_[i] == a && cz_[i] == b) return;
  unlink(id);
  cx_[i] = to_int32(a);
  cz_[i] = to_int32(b);
  link(id, hash(a, b));
}

void Grid::remove(int id) {
  if (id >= 0 && id < capacity_) unlink(id);
}
bool Grid::has(int id) const { return id >= 0 && id < capacity_ && bucket_of_[static_cast<std::size_t>(id)] >= 0; }

void Grid::near(double x, double z, double radius, std::vector<int>& out) const {
  scan(x - radius, z - radius, x + radius, z + radius, [&](int id) {
    const auto i = static_cast<std::size_t>(id);
    const double dx = px_[i] - x, dz = pz_[i] - z, reach = radius + pr_[i];
    if (dx * dx + dz * dz <= reach * reach) out.push_back(id);
  });
}

void Grid::rect(double x0, double z0, double x1, double z1, std::vector<int>& out) const {
  scan(x0, z0, x1, z1, [&](int id) {
    const auto i = static_cast<std::size_t>(id);
    const double r = pr_[i], qx = js::max(x0, js::min(px_[i], x1)), qz = js::max(z0, js::min(pz_[i], z1));
    const double dx = px_[i] - qx, dz = pz_[i] - qz;
    if (dx * dx + dz * dz <= r * r) out.push_back(id);
  });
}

int Grid::nearest(double x, double z, double max_radius, const std::function<bool(int)>& accept) const {
  int best = -1;
  double bd = kInf;
  for (double reach = cell_;; reach = js::min(max_radius, reach * 2)) {
    scan(x - reach, z - reach, x + reach, z + reach, [&](int id) {
      if (accept && !accept(id)) return;
      const auto i = static_cast<std::size_t>(id);
      const double d = dhypot(px_[i] - x, pz_[i] - z) - pr_[i];
      if (d < bd || (d == bd && id < best)) {
        bd = d;
        best = id;
      }
    });
    if ((best >= 0 && bd <= reach) || reach >= max_radius) break;
  }
  return bd <= max_radius ? best : -1;
}

void Grid::clear() {
  std::fill(head_.begin(), head_.end(), -1);
  std::fill(bucket_of_.begin(), bucket_of_.end(), -1);
  count_ = 0;
  max_r_ = 0;
}

double pack_fx(double flash, double dissolve) {
  const double d = js::max(0, js::min(16, js_round(dissolve * 16)));
  const double f = js::max(0, js::min(0.999, flash));
  return d + f;
}

Fx unpack_fx(double v) {
  const double x = js::max(0, v), d = std::floor(x);
  return {x - d, js::min(16, d) / 16};
}

double fx_index(double idx, double len, double flash, bool edge) {
  if (edge || flash <= 0) return idx;
  if (flash > kFlashWhite) return len - 1;
  return js::min(len - 1, idx + std::ceil(flash * len));
}

bool fx_dropped(int x, int y, double dissolve) {
  static constexpr int bayer4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  if (dissolve <= 0) return false;
  const double b = (bayer4[(y & 3) * 4 + (x & 3)] + 0.5) / 16;
  return b < dissolve;
}

namespace {

double clamp_to(double v, double lo, double hi) { return std::isfinite(v) ? js::max(lo, js::min(hi, v)) : lo; }
double entry_of(const std::optional<double>& v) { return js_round(clamp_to(v.value_or(-1), -1, 65535)); }

MeshFilter cel_of(double bands, double terminator, double hardness, double specular, double rim, std::optional<double> rim_width, double floor, double ink) {
  CelParams c;
  c.bands = bands;
  c.terminator = terminator;
  c.hardness = hardness;
  c.specular = specular;
  c.rim = rim;
  c.rim_width = rim_width;
  c.floor = floor;
  c.ink = ink;
  return {FilterKind::cel, c, std::nullopt};
}
MeshFilter ghost_of(double body, double edge, double drain, double glitch, double rate) {
  GhostParams g;
  g.body = body;
  g.edge = edge;
  g.drain = drain;
  g.glitch = glitch;
  g.rate = rate;
  g.ink = 1;
  return {FilterKind::ghost, std::nullopt, g};
}

}  // namespace

std::span<const std::string_view> filter_names() {
  static constexpr std::string_view names[] = {"soft", "toon", "comic", "ghost", "wraith"};
  return names;
}

const MeshFilter& filter_named(std::string_view name) {
  static const MeshFilter table[] = {cel_of(4, 0.46, 0.55, 0.4, 0.6, std::nullopt, 0.18, 1), cel_of(3, 0.5, 1, 0.8, 1, std::nullopt, 0.26, 2), cel_of(2, 0.54, 1, 1.2, 1.4, 0.45, 0.36, 3),
                                     ghost_of(0.3, 1, 0.8, 2, 0.7), ghost_of(0.14, 0.8, 1, 3, 1.2)};
  const auto names = filter_names();
  for (std::size_t i = 0; i < names.size(); i += 1) if (names[i] == name) return table[i];
  throw std::range_error("Unknown filter: " + std::string(name));
}

FilterUniforms filter_uniforms(const MeshFilter& f) {
  FilterUniforms u;
  if (f.kind == FilterKind::ghost) {
    const GhostParams g = f.ghost.value_or(GhostParams{});
    u.kind = 2;
    u.a = {clamp_to(g.body.value_or(0.3), 0, 1), clamp_to(g.edge.value_or(1), 0, 1), clamp_to(g.drain.value_or(0.8), 0, 1), entry_of(g.entry)};
    u.b = {0, js_round(clamp_to(g.ink.value_or(1), 1, 4)), entry_of(g.ink_entry), 0};
    u.c = {clamp_to(g.glitch.value_or(2), 0, 16), clamp_to(g.rate.value_or(0.7), 0, 8), 0, 0};
    return u;
  }
  const CelParams c = f.cel.value_or(CelParams{});
  const double bands = js_round(clamp_to(c.bands.value_or(3), 2, 8)), hardness = clamp_to(c.hardness.value_or(1), 0, 1);
  u.kind = 1;
  u.a = {bands, clamp_to(c.terminator.value_or(0.5), 0.05, 0.95), 1 - hardness, clamp_to(c.specular.value_or(0.8), 0, 8)};
  u.b = {clamp_to(c.rim.value_or(1), 0, 8), js_round(clamp_to(c.ink.value_or(1), 1, 4)), entry_of(c.ink_entry), clamp_to(c.rim_width.value_or(0.38), 0, 1)};
  u.c = {clamp_to(c.floor.value_or(0.26), 0, 0.9), clamp_to(c.fill.value_or(0), 0, 1), 0, 0};
  return u;
}

}  // namespace keel
