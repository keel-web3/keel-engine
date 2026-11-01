// packages/terrain/src/ground.ts: a chunk of terrain drawn once into a static layer, palette-true, per texel.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/colour.hpp"
#include "keel/jsmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/noise.hpp"
#include "keel/plain.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_ground.hpp"

namespace keel::terrain {
namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr int K_TOP = 1, K_SIDE = 2, K_WATER = 3, K_FALL = 4, K_EXTRA = 5;
constexpr std::array<int, 16> kBayer4{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
constexpr std::array<int, 4> kBayer2{0, 2, 3, 1};
int i32(double v) { return static_cast<int>(static_cast<std::uint32_t>(static_cast<std::int64_t>(v))); }
int wrap32(std::int64_t v) { return static_cast<int>(static_cast<std::uint32_t>(v)); }
double bayer(double gx, double gy, int n) {
  if (n == 0) return 0.5;
  const int x = i32(gx), y = i32(gy);
  if (n == 2) return (kBayer2[static_cast<std::size_t>((y & 1) * 2 + (x & 1))] + 0.5) / 4;
  if (n == 4) return (kBayer4[static_cast<std::size_t>((y & 3) * 4 + (x & 3))] + 0.5) / 16;
  const int a = kBayer4[static_cast<std::size_t>((y & 3) * 4 + (x & 3))], b = kBayer4[static_cast<std::size_t>(((y >> 2) & 1) * 4 + ((x >> 2) & 1))];
  return (a * 4 + (b & 3) + 0.5) / 64;
}
using Pts = std::array<V3, 4>;
struct Face {
  int kind = 0, tile = -1;
  std::string mat;
  std::array<double, 4> xs{}, ys{}, zs{}, px{}, py{};
  double nx = 0, ny = 0, nz = 0, d = 0, light = 0;
  bool apron = false;
  int dir = -1;
  std::uint32_t part = kNoPart;
};
Pts reversed(const Pts& q) { return {q[3], q[2], q[1], q[0]}; }
}  // namespace

std::string GroundParts::path(std::uint32_t id) const {
  const std::string c = "chunk[" + std::to_string(chunk) + "]";
  const PartKind kind = kind_of_part(id);
  if (kind == PartKind::extra) return c + ".extra[" + std::to_string(id & 0x0fffffffu) + "]";
  const int sub = static_cast<int>((id >> 24) & 15), lj = static_cast<int>((id >> 12) & 0xfff), li = static_cast<int>(id & 0xfff);
  if (kind == PartKind::decal) return c + "." + std::string(name_of(static_cast<DecalKind>(sub))) + "[" + std::to_string(cx0 + li) + "," + std::to_string(cy0 + lj) + "]";
  const std::string tile = c + ".tile[" + std::to_string(i0 + li + oi) + "," + std::to_string(j0 + lj + oj) + "]";
  switch (kind) {
    case PartKind::top: return tile + ".top";
    case PartKind::side: return tile + ".side." + std::string(kDir4Names[static_cast<std::size_t>(sub)]);
    case PartKind::water: return tile + ".water";
    case PartKind::fall: return tile + ".fall." + std::string(kDir4Names[static_cast<std::size_t>(sub)]);
    case PartKind::deck: return tile + (sub == 0 ? ".deck" : sub < 3 ? ".rail[" + std::to_string(sub - 1) + "]" : ".post[" + std::to_string(sub - 3) + "]");
    default: return c;
  }
}

std::uint32_t GroundLayer::part_at(int x, int y) const {
  if (x < 0 || y < 0 || x >= w || y >= h || part.empty()) return kNoPart;
  return part[static_cast<std::size_t>(y * w + x)];
}

ViewAxes view_axes(const GroundView& v) {
  const double sy = dsin(v.yaw), cy = dcos(v.yaw), sp = dsin(v.pitch), cp = dcos(v.pitch);
  return {{cy, 0, -sy}, {sp * sy, cp, sp * cy}, {sy * cp, -sp, cy * cp}, v.pixels_per_metre, sy, cy, sp, cp};
}
std::array<double, 2> global_pixel(const ViewAxes& a, const V3& p) {
  return {(p[0] * a.right[0] + p[2] * a.right[2]) * a.k, -(p[0] * a.up[0] + p[1] * a.up[1] + p[2] * a.up[2]) * a.k};
}
double ground_depth(const ViewAxes& a, double x, double z) { return (x * a.sy + z * a.cy) * a.cp; }
V3 sprite_position(const ViewAxes& a, const V3& p, double footprint) {
  const double s = p[1] * a.sp - (footprint > 0 ? footprint + 1 / (a.k * js::max(0.1, a.sp)) : 0) * a.cp;
  return {p[0] + a.forward[0] * s, p[1] + a.forward[1] * s, p[2] + a.forward[2] * s};
}
double footprint_toward(const ViewAxes& a, double hx, double hz, double yaw) {
  const double c = dcos(yaw), s = dsin(yaw);
  const double ax = c * a.sy - s * a.cy, az = s * a.sy + c * a.cy;
  return std::fabs(hx * ax) + std::fabs(hz * az);
}

std::string ground_style_key(const GroundStyle& s) {
  using js::number_text;
  static constexpr std::array<std::string_view, 3> names{"pixel", "voxel", "custom"};
  std::string base = std::string(names[static_cast<std::size_t>(s.name)]) + "." + number_text(s.screen.value_or(4)) + "." + number_text(s.dither.value_or(0.9)) + "." + number_text(s.outline.value_or(2)) + "." + number_text(s.gap.value_or(0.45)) + "." + (s.decks.value_or(true) ? "1" : "0");
  if (s.name == GroundStyleName::voxel) return base + ".v" + number_text(s.voxels.value_or(4));
  if (s.name == GroundStyleName::custom) return base + "." + s.id.value_or("custom");
  return base;
}

double depth_step_of(const Terrain& t) { return js::max(1.0 / 256, (t.chunk * t.tile_size * 2.5) / 60000); }
double depth_ref_of(const Terrain& t, int chunk, const ViewAxes& a) {
  const auto [i0, j0, i1, j1] = t.chunk_rect(chunk);
  return ground_depth(a, ((i0 + i1) / 2.0) * t.tile_size, ((j0 + j1) / 2.0) * t.tile_size);
}

struct ChunkBakeJob::Impl {
  ChunkBakeInput in;
  const Terrain& t;
  const AutoTiles& au;
  const GroundPalette& pal;
  const GroundStyle& style;
  ViewAxes a;
  double k, ts, sh;
  int ci0, cj0, ci1, cj1, wi0, wj0;
  double OX, OZ;
  bool voxel;
  double vox;
  int screen;
  double dither, outline, gap;
  bool decks;
  std::array<double, 3> sun{};
  std::vector<Face> faces;
  int floor_lv = 0;
  double gx0 = 0, gy0 = 0;
  int w = 1, h = 1;
  std::size_t N = 1;
  std::vector<float> td, wx, wy, wz;
  std::vector<std::int32_t> fid;
  std::vector<std::uint8_t> data;
  std::vector<std::uint32_t> part;
  double depth_step = 0, depth_ref = 0;
  int cx0 = 0, cy0 = 0;
  std::vector<int> tex_face;
  std::vector<std::string_view> type_name;
  std::vector<TextureKind> tex_of;
  std::vector<int> face_type_id;
  std::vector<double> glow_of;
  int r_overlay, r_shore, r_foam, r_deep, r_road, r_path;
  int TI0, TJ0, TW, TD;
  std::vector<std::int16_t> tops;
  std::int64_t sd;
  int lava;
  std::unique_ptr<SurfaceShader> surf;
  SurfaceTexel s_out;
  std::size_t next_face = 0;
  int next_row = 0;
  bool finished = false;

  int s(int offset) const { return wrap32(sd + offset); }
  double light_of(double nx, double ny, double nz) const { return 0.3 + 0.7 * js::max(0, nx * sun[0] + ny * sun[1] + nz * sun[2]); }
  void face(int kind, int tile, std::string_view mat, const Pts& pts, bool apron, std::uint32_t id, int dir = -1) {
    double nx = 0, ny = 0, nz = 0;
    for (std::size_t v = 0; v < 4; v += 1) {
      const V3& p = pts[v];
      const V3& q = pts[(v + 1) % 4];
      nx += (p[1] - q[1]) * (p[2] + q[2]);
      ny += (p[2] - q[2]) * (p[0] + q[0]);
      nz += (p[0] - q[0]) * (p[1] + q[1]);
    }
    const double L = dhypot(nx, ny, nz);
    if (L < 1e-12) return;
    nx /= L;
    ny /= L;
    nz /= L;
    const double nf = nx * a.forward[0] + ny * a.forward[1] + nz * a.forward[2];
    if (nf > -1e-6) return;
    Face f;
    f.kind = kind;
    f.tile = tile;
    f.mat = mat;
    for (std::size_t v = 0; v < 4; v += 1) {
      f.xs[v] = pts[v][0];
      f.ys[v] = pts[v][1];
      f.zs[v] = pts[v][2];
      const auto g = global_pixel(a, pts[v]);
      f.px[v] = g[0];
      f.py[v] = g[1];
    }
    f.nx = nx;
    f.ny = ny;
    f.nz = nz;
    f.d = nx * pts[0][0] + ny * pts[0][1] + nz * pts[0][2];
    f.light = light_of(nx, ny, nz);
    f.apron = apron;
    f.dir = dir;
    f.part = id;
    faces.push_back(std::move(f));
  }
  void tile_faces(int i, int j, bool apron) {
    const int kk = t.index(i, j);
    const auto uk = static_cast<std::size_t>(kk);
    const auto c = corner_levels(t, i, j);
    const double x0 = i * ts + OX, x1 = (i + 1) * ts + OX, z0 = j * ts + OZ, z1 = (j + 1) * ts + OZ;
    const int li = i - wi0, lj = j - wj0;
    face(K_TOP, kk, "", {V3{x0, c[0] * sh, z0}, V3{x0, c[2] * sh, z1}, V3{x1, c[3] * sh, z1}, V3{x1, c[1] * sh, z0}}, apron, part_id(PartKind::top, 0, li, lj));
    const auto edge = [&](int d) -> std::array<std::array<double, 2>, 2> {
      if (d == 0) return {{{x0, z1}, {x1, z1}}};
      if (d == 1) return {{{x1, z0}, {x1, z1}}};
      if (d == 2) return {{{x0, z0}, {x1, z0}}};
      return {{{x0, z0}, {x0, z1}}};
    };
    for (int d = 0; d < 4; d += 1) {
      const auto f = cliff_face(t, i, j, d, floor_lv);
      if (!f) continue;
      const auto E = edge(d);
      const Pts q{V3{E[0][0], f->low[0] * sh, E[0][1]}, V3{E[1][0], f->low[1] * sh, E[1][1]}, V3{E[1][0], f->high[1] * sh, E[1][1]}, V3{E[0][0], f->high[0] * sh, E[0][1]}};
      face(K_SIDE, kk, "", d == 0 || d == 3 ? q : reversed(q), apron, part_id(PartKind::side, d, li, lj), d);
    }
    const int lw = t.water[uk];
    if (lw != kWaterNone && lw > t.height[uk]) {
      const double y = lw * sh;
      face(K_WATER, kk, "", {V3{x0, y, z0}, V3{x0, y, z1}, V3{x1, y, z1}, V3{x1, y, z0}}, apron, part_id(PartKind::water, 0, li, lj));
      for (int d = 0; d < 4; d += 1) {
        const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
        if (!t.inside(ni, nj)) continue;
        const auto nk = static_cast<std::size_t>(t.index(ni, nj));
        const int nw = t.water[nk];
        int below = nw;
        if (!(nw != kWaterNone && nw > t.height[nk])) {
          const auto cn = corner_levels(t, ni, nj);
          below = std::max({cn[0], cn[1], cn[2], cn[3]});
        }
        if (below >= lw) continue;
        const auto E = edge(d);
        const Pts q{V3{E[0][0], below * sh, E[0][1]}, V3{E[1][0], below * sh, E[1][1]}, V3{E[1][0], y, E[1][1]}, V3{E[0][0], y, E[0][1]}};
        face(K_FALL, kk, "", d == 0 || d == 3 ? q : reversed(q), apron, part_id(PartKind::fall, d, li, lj), d);
      }
    }
  }
  void solid_faces(const GroundExtra& e, bool apron, std::uint32_t id) {
    const double yaw = e.yaw.value_or(0), c = jsmath::cos(yaw), sn = jsmath::sin(yaw);
    const auto W = [&](double lx, double ly, double lz) { return V3{e.c[0] + c * lx + sn * lz, e.c[1] + ly, e.c[2] - sn * lx + c * lz}; };
    const double hx = e.h[0], hy = e.h[1], hz = e.h[2];
    const auto put_face = [&](const Pts& p) { face(K_EXTRA, -1, e.mat, p, apron, id); };
    if (e.wedge) {
      const double lo = js::max(0, js::min(0.98, e.lo.value_or(0)));
      const double yf = -hy + 2 * hy * lo;
      put_face({W(-hx, yf, hz), W(hx, yf, hz), W(hx, hy, -hz), W(-hx, hy, -hz)});
      put_face({W(-hx, -hy, -hz), W(-hx, hy, -hz), W(hx, hy, -hz), W(hx, -hy, -hz)});
      if (lo > 0) put_face({W(-hx, -hy, hz), W(hx, -hy, hz), W(hx, yf, hz), W(-hx, yf, hz)});
      put_face({W(hx, -hy, hz), W(hx, -hy, -hz), W(hx, hy, -hz), W(hx, yf, hz)});
      put_face({W(-hx, -hy, hz), W(-hx, yf, hz), W(-hx, hy, -hz), W(-hx, -hy, -hz)});
      return;
    }
    const auto P = [&](double x, double y, double z) { return W(x * hx, y * hy, z * hz); };
    put_face({P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1), P(1, 1, -1)});
    put_face({P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1)});
    put_face({P(-1, -1, -1), P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1)});
    put_face({P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1)});
    put_face({P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1), P(-1, 1, -1)});
  }
  void deck_solids(int i, int j, bool apron) {
    const auto kk = static_cast<std::size_t>(t.index(i, j));
    if (!decks || !(t.flags[kk] & kBridge)) return;
    const double y = t.deck[kk] * sh, cx = (i + 0.5) * ts + OX, cz = (j + 0.5) * ts + OZ;
    const bool along_x = t.dir[kk] == 1;
    const int li = i - wi0, lj = j - wj0;
    const auto add = [&](V3 c, V3 he, const char* mat, int sub) {
      GroundExtra e;
      e.c = c;
      e.h = he;
      e.mat = mat;
      solid_faces(e, apron, part_id(PartKind::deck, sub, li, lj));
    };
    add({cx, y - 0.14, cz}, {ts / 2, 0.14, ts / 2}, "deck", 0);
    int sub = 1;
    for (const double side : {-1.0, 1.0}) {
      if (along_x) add({cx, y + 0.3, cz + side * (ts / 2 - 0.08)}, {ts / 2, 0.06, 0.06}, "wood", sub);
      else add({cx + side * (ts / 2 - 0.08), y + 0.3, cz}, {0.06, 0.06, ts / 2}, "wood", sub);
      sub += 1;
    }
    for (const double side : {-1.0, 1.0}) {
      if (along_x) add({cx - ts / 2 + 0.1, y + 0.18, cz + side * (ts / 2 - 0.08)}, {0.07, 0.2, 0.07}, "wood", sub);
      else add({cx + side * (ts / 2 - 0.08), y + 0.18, cz - ts / 2 + 0.1}, {0.07, 0.2, 0.07}, "wood", sub);
      sub += 1;
    }
  }
  int top_of(int i, int j) const {
    if (i >= TI0 && j >= TJ0 && i < TI0 + TW && j < TJ0 + TD) return tops[static_cast<std::size_t>((j - TJ0) * TW + i - TI0)];
    const auto c = corner_levels(t, i, j);
    return std::max({c[0], c[1], c[2], c[3]});
  }
  double texture(TextureKind tex, double x, double z, double y) const {
    const auto fl = [](double v) { return std::floor(v); };
    switch (tex) {
      case TextureKind::grass: {
        const double n = vnoise2(x * 0.9, z * 0.9, s(1)) - 0.5, b = hash2(fl(x * 6), fl(z * 6), s(2));
        return n * 0.3 + (b > 0.93 ? 0.22 : b < 0.07 ? -0.16 : 0);
      }
      case TextureKind::dirt: {
        const double n = fbm2(x * 0.7, z * 0.7, s(3), 2) - 0.5, b = hash2(fl(x * 5), fl(z * 5), s(4));
        return n * 0.35 + (b > 0.95 ? 0.18 : 0);
      }
      case TextureKind::sand: return jsmath::sin((x * 0.5 + z * 1.3 + vnoise2(x * 0.4, z * 0.4, s(5)) * 3) * 3) * 0.06 + (vnoise2(x * 1.5, z * 1.5, s(6)) - 0.5) * 0.12;
      case TextureKind::rock: {
        const double n = fbm2(x * 0.6 + y * 0.4, z * 0.6, s(7), 2), c = std::fabs(vnoise2(x * 1.4, z * 1.4 + y, s(8)) - 0.5);
        return (n - 0.5) * 0.45 - (c < 0.03 ? 0.25 : 0);
      }
      case TextureKind::snow: return (vnoise2(x * 0.5, z * 0.5, s(9)) - 0.5) * 0.12 + 0.06;
      case TextureKind::crystal: {
        const double cx = fl(x * 1.2), cz = fl(z * 1.2), hsh = hash2(cx, cz, s(10)), fx = x * 1.2 - cx, fz = z * 1.2 - cz;
        return (hsh - 0.5) * 0.3 + (fx + fz < 0.25 ? 0.2 : 0) + (fx > 0.9 || fz > 0.9 ? -0.2 : 0);
      }
      case TextureKind::ash: return (fbm2(x * 0.8, z * 0.8, s(11), 2) - 0.5) * 0.3 + (hash2(fl(x * 4), fl(z * 4), s(12)) > 0.96 ? 0.25 : 0);
      case TextureKind::mud: return (vnoise2(x * 0.6, z * 0.6, s(13)) - 0.5) * 0.25 + (vnoise2(x * 2, z * 2, s(14)) > 0.8 ? 0.15 : 0);
      case TextureKind::cobble: {
        const double rz = fl(z * 2), off = (i32(rz) & 1) ? 0.25 : 0, rx = fl(x * 2 + off), fx = x * 2 + off - rx, fz = z * 2 - rz;
        return fx < 0.12 || fz < 0.14 ? -0.3 : (hash2(rx, rz, s(15)) - 0.5) * 0.3 + (fx < 0.35 && fz < 0.4 ? 0.1 : 0);
      }
      case TextureKind::path: return (fbm2(x * 0.8, z * 0.8, s(16), 2) - 0.5) * 0.3 + (hash2(fl(x * 7), fl(z * 7), s(17)) > 0.94 ? -0.15 : 0);
      case TextureKind::ice: {
        const double c = std::fabs(vnoise2(x * 0.9, z * 0.9, s(18)) - 0.5);
        return 0.08 - (c < 0.02 ? 0.3 : 0) + (vnoise2(x * 3, z * 3, s(19)) - 0.5) * 0.08;
      }
      case TextureKind::flagstone: {
        const double rz = fl(z * 1.1), off = hash2(rz, 0, s(50)) * 0.8, rx = fl(x * 1.1 + off), fx = x * 1.1 + off - rx, fz = z * 1.1 - rz;
        if (fx < 0.07 || fz < 0.09) return -0.34;
        return (hash2(rx, rz, s(51)) - 0.5) * 0.24 + (fx < 0.2 || fz < 0.22 ? 0.08 : 0) + (vnoise2(x * 3, z * 3, s(52)) - 0.5) * 0.08;
      }
      case TextureKind::brick: {
        const double rz = fl(z * 3 + y * 3), off = (i32(rz) & 1) ? 0.5 : 0, rx = fl(x * 1.6 + off), fx = x * 1.6 + off - rx, fz = z * 3 + y * 3 - rz;
        return fx < 0.08 || fz < 0.14 ? -0.3 : (hash2(rx, rz, s(53)) - 0.5) * 0.2;
      }
      case TextureKind::gravel: {
        const double b = hash2(fl(x * 9), fl(z * 9), s(54));
        return (b - 0.5) * 0.36 + (fbm2(x * 0.8, z * 0.8, s(55), 2) - 0.5) * 0.18;
      }
      case TextureKind::moss: {
        const double n = fbm2(x * 1.3, z * 1.3, s(56), 2) - 0.5, b = hash2(fl(x * 7), fl(z * 7), s(57));
        return n * 0.4 + (b > 0.92 ? 0.2 : 0);
      }
      case TextureKind::clay: return (fbm2(x * 0.5, z * 0.5, s(58), 2) - 0.5) * 0.22 + (vnoise2(x * 2.2, z * 2.2, s(59)) - 0.5) * 0.08;
      case TextureKind::litter: {
        const double n = fbm2(x * 1.1, z * 1.1, s(60), 2) - 0.5, b = hash2(fl(x * 5), fl(z * 5), s(61));
        return n * 0.36 + (b > 0.9 ? 0.18 : b < 0.1 ? -0.18 : 0);
      }
      case TextureKind::creep: {
        const double v = vnoise2(x * 1.4, z * 1.4, s(62)), c = std::fabs(v - 0.5);
        return (v - 0.5) * 0.3 + (c < 0.04 ? 0.28 : 0) + (hash2(fl(x * 6), fl(z * 6), s(63)) > 0.95 ? 0.3 : 0);
      }
      default: return (vnoise2(x, z, s(20)) - 0.5) * 0.1;
    }
  }
  int mask_of(int r, int kk) const { return r < 0 ? 0 : au.masks[static_cast<std::size_t>(r)][static_cast<std::size_t>(kk)]; }
  static bool fringe(int mask, double u, double v, double th) {
    if (!mask) return false;
    if (mask & 1 && 1 - v < th) return true;
    if (mask & 4 && 1 - u < th) return true;
    if (mask & 16 && v < th) return true;
    if (mask & 64 && u < th) return true;
    if (mask & 2 && js::max(1 - u, 1 - v) < th) return true;
    if (mask & 8 && js::max(1 - u, v) < th) return true;
    if (mask & 32 && js::max(u, v) < th) return true;
    if (mask & 128 && js::max(u, 1 - v) < th) return true;
    return false;
  }
  double snap(double v) const { return vox != 0 ? (std::floor(v / vox) + 0.5) * vox : v; }
  void write_code(int o, int code) {
    data[static_cast<std::size_t>(o) * 4] = static_cast<std::uint8_t>(code & 255);
    data[static_cast<std::size_t>(o) * 4 + 1] = static_cast<std::uint8_t>(static_cast<unsigned>(code) >> 8);
  }
  void put(int o, const Ramp& ramp, double t_in, double gx, double gy, double shift, bool exact) {
    const int len = ramp[1];
    double x = js::max(0, js::min(1, t_in)) * (len - 1);
    if (screen && !exact) x += (bayer(gx, gy, screen) - 0.5) * dither;
    const double idx = js::max(0, js::min(len - 1, js_round(x) + shift));
    write_code(o, ramp[0] + static_cast<int>(idx) + 1);
  }
  void put_cycle(int o, const Ramp& ramp, double phase) {
    const double r = ramp[1];
    write_code(o, ramp[0] + static_cast<int>(std::fmod(std::fmod(std::floor(phase), r) + r, r)) + 1);
  }
  const Ramp& ramp_named(std::string_view name) const {
    const Ramp* r = pal.find(name);
    return r ? *r : *pal.find("stone");
  }
  bool cycling(std::string_view name) const {
    for (const CycleRange& c : pal.cycles)
      if (c.name == name) return true;
    return false;
  }

  void raster(std::size_t n) {
    const Face& f = faces[n];
    double x0 = kInf, x1 = -kInf, y0 = kInf, y1 = -kInf;
    for (std::size_t v = 0; v < 4; v += 1) {
      x0 = js::min(x0, f.px[v]);
      x1 = js::max(x1, f.px[v]);
      y0 = js::min(y0, f.py[v]);
      y1 = js::max(y1, f.py[v]);
    }
    const double bx0d = js::max(0, std::floor(x0 - gx0 - 0.5)), bx1d = js::min(w - 1, std::ceil(x1 - gx0));
    const double by0d = js::max(0, std::floor(y0 - gy0 - 0.5)), by1d = js::min(h - 1, std::ceil(y1 - gy0));
    if (bx0d > bx1d || by0d > by1d) return;
    const int bx0 = static_cast<int>(bx0d), bx1 = static_cast<int>(bx1d), by0 = static_cast<int>(by0d), by1 = static_cast<int>(by1d);
    double area = 0;
    for (std::size_t v = 0; v < 4; v += 1) {
      const std::size_t q = (v + 1) % 4;
      area += f.px[v] * f.py[q] - f.px[q] * f.py[v];
    }
    const double sgn = area > 0 ? 1 : -1;
    const V3& R = a.right;
    const V3& U = a.up;
    const V3& F = a.forward;
    const double nr = (f.nx * R[0] + f.ny * R[1] + f.nz * R[2]) / k, nu = (f.nx * U[0] + f.ny * U[1] + f.nz * U[2]) / k, nf = f.nx * F[0] + f.ny * F[1] + f.nz * F[2];
    for (int yy = by0; yy <= by1; yy += 1) {
      const double GY = gy0 + yy + 0.5;
      for (int xx = bx0; xx <= bx1; xx += 1) {
        const double GX = gx0 + xx + 0.5;
        bool in = true;
        for (std::size_t v = 0; v < 4; v += 1) {
          const std::size_t q = (v + 1) % 4;
          const double e = (f.px[q] - f.px[v]) * (GY - f.py[v]) - (f.py[q] - f.py[v]) * (GX - f.px[v]);
          if (e * sgn < -1e-9) {
            in = false;
            break;
          }
        }
        if (!in) continue;
        const double tt = (f.d - nr * GX + nu * GY) / nf;
        const auto o = static_cast<std::size_t>(yy * w + xx);
        if (tt >= static_cast<double>(td[o]) - 1e-6) continue;
        td[o] = static_cast<float>(tt);
        const double ox = GX / k, oy = -GY / k;
        wx[o] = static_cast<float>(R[0] * ox + U[0] * oy + F[0] * tt);
        wy[o] = static_cast<float>(U[1] * oy + F[1] * tt);
        wz[o] = static_cast<float>(R[2] * ox + U[2] * oy + F[2] * tt);
        fid[o] = static_cast<std::int32_t>(n);
      }
    }
  }
  bool kerb(int m, double u, double v) const {
    const double e = 0.07;
    return ((m & 1) == 0 && 1 - v < e) || ((m & 4) == 0 && 1 - u < e) || ((m & 16) == 0 && v < e) || ((m & 64) == 0 && u < e);
  }
  void shade_row(int yy) {
    const double gy = gy0 + yy;
    const auto& type = t.type;
    const std::optional<std::uint32_t> only = in.only;
    const bool only_decal = only && kind_of_part(*only) == PartKind::decal;
    for (int xx = 0; xx < w; xx += 1) {
      const int o = yy * w + xx;
      const auto uo = static_cast<std::size_t>(o);
      const int n = fid[uo];
      if (n < 0) continue;
      const Face& f = faces[static_cast<std::size_t>(n)];
      if (f.apron) continue;
      if (only && !(only_decal ? f.kind == K_TOP : f.part == *only)) continue;
      const double gx = gx0 + xx;
      const double X = wx[uo], Y = wy[uo], Z = wz[uo];
      const double gd = ground_depth(a, X, Z);
      const int dc = static_cast<int>(js::max(1, js::min(65535, js_round((gd - depth_ref) / depth_step) + 32768)));
      data[uo * 4 + 2] = static_cast<std::uint8_t>(dc & 255);
      data[uo * 4 + 3] = static_cast<std::uint8_t>(static_cast<unsigned>(dc) >> 8);
      const double sx = snap(X), sz = snap(Z), sy = snap(Y);
      bool edge = false, lip = false;
      if (outline != 0 && f.kind != K_WATER && f.kind != K_FALL) {
        const double here = td[uo];
        for (int q = 0; q < 4; q += 1) {
          const int ax2 = xx + (q == 0 ? 1 : q == 1 ? -1 : 0), ay2 = yy + (q == 2 ? 1 : q == 3 ? -1 : 0);
          if (ax2 < 0 || ay2 < 0 || ax2 >= w || ay2 >= h) continue;
          const auto oo = static_cast<std::size_t>(ay2 * w + ax2);
          if (fid[oo] < 0) continue;
          if (static_cast<double>(td[oo]) - here > gap) {
            edge = true;
            break;
          }
        }
        if (f.kind == K_TOP && yy + 1 < h) {
          const int nb = fid[uo + static_cast<std::size_t>(w)];
          if (nb >= 0 && faces[static_cast<std::size_t>(nb)].kind == K_SIDE && faces[static_cast<std::size_t>(nb)].tile == f.tile) lip = true;
        }
      }
      std::string_view ramp;
      double tv = 0;
      std::optional<double> cycle_phase;
      std::optional<Ramp> direct;
      bool exact = false;
      const int kk = f.tile;
      const auto uk = static_cast<std::size_t>(kk);
      std::uint32_t texel_part = f.part;
      if (f.kind == K_TOP && surf) {
        const int i = kk % t.width, j = (kk - i) / t.width;
        const double u = (X - OX) / ts - i, v = (Z - OZ) / ts - j;
        surf->top(kk, voxel ? sx : X, Y, voxel ? sz : Z, gx, gy, f.light, s_out);
        const int ty = s_out.material;
        const auto uty = static_cast<std::size_t>(ty);
        direct = Ramp{s_out.base, s_out.len};
        exact = s_out.exact;
        ramp = type_name[uty];
        tv = s_out.tv;
        if (s_out.decal >= 0) texel_part = part_id(PartKind::decal, s_out.decal, s_out.decal_cx - cx0, s_out.decal_cy - cy0);
        if (ty == lava) cycle_phase = (sx * 0.7 + sz * 0.4 + fbm2(sx * 0.3, sz * 0.3, s(31), 2) * 5) * 1.5;
        if (fringe(mask_of(r_shore, kk), u, v, 0.14 + 0.14 * vnoise2(sx * 2.3, sz * 2.3, s(32)))) tv -= 0.16;
        if ((tex_of[uty] == TextureKind::cobble && r_road >= 0) || (tex_of[uty] == TextureKind::path && r_path >= 0 && type[uk] == ty)) {
          const int m = mask_of(tex_of[uty] == TextureKind::cobble ? r_road : r_path, kk);
          if (kerb(m, u, v)) tv -= tex_of[uty] == TextureKind::cobble ? 0.22 : 0.08;
        }
        if (voxel && ((X - OX) / vox - std::floor((X - OX) / vox) < 1 / (vox * k) || (Z - OZ) / vox - std::floor((Z - OZ) / vox) < 1.2 / (vox * k * a.sp))) tv -= 0.09;
        if (lip) tv += 0.16;
        if (i > 0) {
          const int wl = top_of(i - 1, j) - top_of(i, j);
          if (wl > 0 && u < js::min(0.9, 0.3 * wl) + 0.06 * vnoise2(sz * 3, 0, s(43))) tv -= 0.16;
        }
      } else if (f.kind == K_TOP) {
        int ty = type[uk];
        const int i = kk % t.width, j = (kk - i) / t.width;
        const double u = (X - OX) / ts - i, v = (Z - OZ) / ts - j;
        const double su = voxel ? (snap(X) - OX) / ts - i : u, sv = voxel ? (snap(Z) - OZ) / ts - j : v;
        const int ov = au.overlay[uk];
        if (ov != 255 && tex_of[static_cast<std::size_t>(ov)] != TextureKind::cobble) {
          const double th = 0.2 + 0.26 * vnoise2(sx * 1.7, sz * 1.7, s(30));
          if (fringe(mask_of(r_overlay, kk), su, sv, th)) ty = ov;
        }
        const auto uty = static_cast<std::size_t>(ty);
        ramp = type_name[uty];
        tv = 0.12 + f.light * 0.7 + texture(tex_of[uty], sx, sz, sy) + glow_of[uty];
        if (ty == lava) cycle_phase = (sx * 0.7 + sz * 0.4 + fbm2(sx * 0.3, sz * 0.3, s(31), 2) * 5) * 1.5;
        if (fringe(mask_of(r_shore, kk), su, sv, 0.12 + 0.12 * vnoise2(sx * 2.3, sz * 2.3, s(32)))) tv -= 0.14;
        if ((tex_of[uty] == TextureKind::cobble && r_road >= 0) || (tex_of[uty] == TextureKind::path && r_path >= 0)) {
          const int m = mask_of(tex_of[uty] == TextureKind::cobble ? r_road : r_path, kk);
          if (kerb(m, u, v)) tv -= 0.22;
        }
        if (voxel && ((X - OX) / vox - std::floor((X - OX) / vox) < 1 / (vox * k) || (Z - OZ) / vox - std::floor((Z - OZ) / vox) < 1.2 / (vox * k * a.sp))) tv -= 0.09;
        if (lip) tv += 0.16;
        if (i > 0) {
          const int wl = top_of(i - 1, j) - top_of(i, j);
          if (wl > 0 && su < js::min(0.9, 0.3 * wl) + 0.06 * vnoise2(sz * 3, 0, s(43))) tv -= 0.16;
        }
      } else if (f.kind == K_SIDE) {
        const int ty = face_type_id[type[uk]];
        const auto uty = static_cast<std::size_t>(ty);
        ramp = type_name[uty];
        const double step = Y / sh - std::floor(Y / sh);
        tv = 0.02 + f.light * 0.62 + texture(tex_of[uty] == TextureKind::grass ? TextureKind::dirt : tex_of[uty], sx + sz, sy * 1.7, 0) * 0.8 - (step > 0.9 ? 0.12 : 0) + (vnoise2((sx + sz) * 3, sy * 0.3, s(33)) - 0.5) * 0.1;
        if (voxel && Y / vox - std::floor(Y / vox) < 1 / (vox * k * a.cp)) tv -= 0.12;
        const auto top = corner_levels(t, kk % t.width, kk / t.width);
        const double top_y = std::max({top[0], top[1], top[2], top[3]}) * sh;
        if (surf) direct = surf->side(kk, ty, X, Z, gx, gy);
        const TextureKind own = tex_of[type[uk]];
        if (top_y - Y < 0.12 + 0.1 * vnoise2(sx * 4 + sz * 4, 0, s(34)) && (own == TextureKind::grass || own == TextureKind::moss)) {
          ramp = type_name[type[uk]];
          tv = 0.3 + f.light * 0.35;
          if (surf) direct = surf->side(kk, type[uk], X, Z, gx, gy);
        }
      } else if (f.kind == K_WATER) {
        const int depth_steps = t.water[uk] - t.height[uk];
        const int i = kk % t.width, j = (kk - i) / t.width;
        const double u = (sx - OX) / ts - i, v = (sz - OZ) / ts - j;
        bool deep = depth_steps >= 2;
        if (deep && fringe(mask_of(r_deep, kk), u, v, 0.3 + 0.3 * vnoise2(sx, sz, s(35)))) deep = false;
        ramp = deep ? "water.deep" : "water.shallow";
        tv = 0;
        cycle_phase = (sx * 0.55 + sz * 0.9 + fbm2(sx * 0.35, sz * 0.35, s(36), 2) * 6) * 1.2;
        if (fringe(mask_of(r_foam, kk), u, v, 0.1 + 0.16 * vnoise2(sx * 2.1, sz * 2.1, s(37)))) {
          ramp = "foam";
          cycle_phase = (sx + sz) * 2 + vnoise2(sx * 3, sz * 3, s(38)) * 4;
        }
      } else if (f.kind == K_FALL) {
        ramp = "foam";
        tv = 0;
        cycle_phase = -Y * 5 + vnoise2((sx + sz) * 2, 0, s(39)) * 6;
      } else {
        ramp = f.mat;
        const std::string_view m = f.mat;
        double grain;
        if (m == "wood" || m == "deck") grain = (vnoise2(sx * 0.6 + sz * 8, sy * 8, s(40)) - 0.5) * 0.2 + ((sx + sz) * 4 - std::floor((sx + sz) * 4) < 0.08 ? -0.15 : 0);
        else if (m == "roof") grain = ((sy * 5) - std::floor(sy * 5) < 0.2 ? -0.14 : 0) + (hash2(std::floor(sx * 3), std::floor(sy * 5), s(41)) - 0.5) * 0.12;
        else grain = (vnoise2(sx * 1.3 + sz, sy * 1.3, s(42)) - 0.5) * 0.15;
        tv = 0.08 + f.light * 0.72 + grain;
        if (voxel && (X / vox - std::floor(X / vox) < 1 / (vox * k) || Y / vox - std::floor(Y / vox) < 1 / (vox * k))) tv -= 0.09;
      }
      if (surf && f.kind != K_TOP && f.kind != K_WATER && f.kind != K_FALL) {
        const double lt = surf->light_at(X, Z);
        if (lt < 1) tv = tv * (0.25 + 0.75 * lt) - (1 - lt) * 0.18;
      }
      std::string painted;
      if (style.name == GroundStyleName::custom && style.paint) {
        TexelInfo info;
        info.kind = static_cast<TexelKind>(f.kind);
        info.material = f.kind == K_EXTRA ? std::string_view(f.mat) : f.kind == K_WATER || f.kind == K_FALL ? std::string_view("water") : type_name[type[uk]];
        info.x = X;
        info.y = Y;
        info.z = Z;
        info.light = f.light;
        info.tile = kk;
        info.ramp = ramp;
        info.t = tv;
        if (auto r = style.paint(info)) {
          painted = std::move(r->ramp);
          ramp = painted;
          tv = r->t;
          cycle_phase.reset();
          direct.reset();
        }
      }
      const Ramp rr = direct ? *direct : ramp_named(ramp);
      if (cycle_phase && cycling(ramp)) put_cycle(o, rr, *cycle_phase);
      else if (cycle_phase && lava >= 0 && ramp == type_name[static_cast<std::size_t>(lava)]) {
        const Ramp* flow = pal.find("lava.flow");
        put_cycle(o, flow ? *flow : rr, *cycle_phase);
      } else put(o, rr, tv, gx, gy, edge ? -outline : 0, exact);
      if (only && texel_part != *only) {
        std::fill_n(data.begin() + static_cast<std::ptrdiff_t>(uo * 4), 4, std::uint8_t{0});
        continue;
      }
      part[uo] = texel_part;
    }
  }

  explicit Impl(ChunkBakeInput input)
      : in(std::move(input)), t(*in.terrain), au(*in.auto_tiles), pal(*in.palette), style(*in.style), a(view_axes(in.view)), k(a.k), ts(t.tile_size), sh(t.step_height) {
    const auto rect = in.rect ? *in.rect : t.chunk_rect(in.chunk);
    ci0 = rect[0];
    cj0 = rect[1];
    ci1 = rect[2];
    cj1 = rect[3];
    wi0 = ci0 - kGpuApron;
    wj0 = cj0 - kGpuApron;
    OX = in.origin[0] * ts;
    OZ = in.origin[1] * ts;
    voxel = style.name == GroundStyleName::voxel;
    vox = voxel ? ts / std::max(1, style.voxels.value_or(4)) : 0;
    screen = voxel ? 0 : style.screen.value_or(4);
    dither = style.dither.value_or(0.9);
    outline = style.outline.value_or(2);
    gap = style.gap.value_or(0.45);
    decks = style.decks.value_or(true);
    const V3 raw{-a.right[0] * 0.5 - a.sy * 0.35, 0.85, -a.right[2] * 0.5 - a.cy * 0.35};
    const double sl = dhypot(raw[0], raw[1], raw[2]);
    sun = {raw[0] / sl, raw[1] / sl, raw[2] / sl};
    int m = std::numeric_limits<int>::max();
    for (const std::int16_t v : t.height) m = std::min(m, static_cast<int>(v));
    floor_lv = m - 2;
    for (int j = cj0 - 1; j <= cj1; j += 1)
      for (int i = ci0 - 1; i <= ci1; i += 1) {
        if (!t.inside(i, j)) continue;
        const bool ap = !(i >= ci0 && i < ci1 && j >= cj0 && j < cj1);
        tile_faces(i, j, ap);
        deck_solids(i, j, ap);
      }
    for (std::size_t n = 0; n < in.extras.size(); n += 1) solid_faces(in.extras[n], false, extra_part(static_cast<int>(n)));
    double gx_min = kInf, gy_min = kInf, gx_max = -kInf, gy_max = -kInf;
    for (const Face& f : faces) {
      if (f.apron) continue;
      for (std::size_t v = 0; v < 4; v += 1) {
        gx_min = js::min(gx_min, f.px[v]);
        gx_max = js::max(gx_max, f.px[v]);
        gy_min = js::min(gy_min, f.py[v]);
        gy_max = js::max(gy_max, f.py[v]);
      }
    }
    gx0 = std::floor(gx_min) - 1;
    gy0 = std::floor(gy_min) - 1;
    w = static_cast<int>(js::max(1, std::ceil(gx_max) + 1 - gx0));
    h = static_cast<int>(js::max(1, std::ceil(gy_max) + 1 - gy0));
    if (std::isnan(std::ceil(gx_max) + 1 - gx0)) w = 1;
    N = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    td.assign(N, std::numeric_limits<float>::infinity());
    wx.assign(N, 0);
    wy.assign(N, 0);
    wz.assign(N, 0);
    fid.assign(N, -1);
    data.assign(N * 4, 0);
    part.assign(N, kNoPart);
    if (std::isfinite(gx0) && std::isfinite(gy0)) {
      cx0 = static_cast<int>(std::floor(gx0 / kDecalCell));
      cy0 = static_cast<int>(std::floor(gy0 / kDecalCell));
    }
    depth_step = depth_step_of(t);
    depth_ref = in.rect || in.origin[0] || in.origin[1] ? ground_depth(a, ((ci0 + ci1) / 2.0) * ts + OX, ((cj0 + cj1) / 2.0) * ts + OZ) : depth_ref_of(t, in.chunk, a);
    for (const TerrainType& ty : t.types->list()) {
      type_name.push_back(ty.name);
      tex_of.push_back(ty.texture);
      face_type_id.push_back(t.types->id(ty.face));
      glow_of.push_back(ty.glow);
    }
    r_overlay = au.rule("overlay");
    r_shore = au.rule("shore");
    r_foam = au.rule("foam");
    r_deep = au.rule("deep");
    r_road = au.rule("road");
    r_path = au.rule("path");
    TI0 = std::max(0, ci0 - 2);
    TJ0 = std::max(0, cj0 - 2);
    TW = std::min(t.width, ci1 + 2) - TI0;
    TD = std::min(t.depth, cj1 + 2) - TJ0;
    tops.assign(static_cast<std::size_t>(std::max(0, TW) * std::max(0, TD)), 0);
    for (int j = 0; j < TD; j += 1)
      for (int i = 0; i < TW; i += 1) {
        const auto c = corner_levels(t, TI0 + i, TJ0 + j);
        tops[static_cast<std::size_t>(j * TW + i)] = static_cast<std::int16_t>(std::max({c[0], c[1], c[2], c[3]}));
      }
    sd = static_cast<std::int64_t>(in.seed) * 7919;
    lava = t.types->has("lava") ? t.types->id("lava") : -1;
    if (in.surface) {
      SurfaceShaderInput si;
      si.terrain = &t;
      si.surface = in.surface;
      si.palette = &pal;
      si.origin = in.origin;
      si.seed = in.seed;
      si.k = k;
      si.texture = [this](TextureKind tex, double x, double z, double y) { return texture(tex, x, z, y); };
      si.top_of = [this](int i, int j) { return top_of(i, j); };
      surf = std::make_unique<SurfaceShader>(std::move(si));
    }
  }
};

ChunkBakeJob::ChunkBakeJob(ChunkBakeInput input) : impl_(std::make_unique<Impl>(std::move(input))) {}
ChunkBakeJob::~ChunkBakeJob() = default;
bool ChunkBakeJob::step(int units) {
  Impl& j = *impl_;
  if (j.finished) return true;
  int left = units;
  while (j.next_face < j.faces.size()) {
    j.raster(j.next_face++);
    if (--left <= 0 && (j.next_face < j.faces.size() || j.next_row < j.h)) return false;
  }
  while (j.next_row < j.h) {
    j.shade_row(j.next_row++);
    if (--left <= 0 && j.next_row < j.h) return false;
  }
  j.finished = true;
  return true;
}
bool ChunkBakeJob::done() const { return impl_->finished; }
double ChunkBakeJob::progress() const { return static_cast<double>(impl_->next_face + static_cast<std::size_t>(impl_->next_row)) / static_cast<double>(impl_->faces.size() + static_cast<std::size_t>(impl_->h)); }
GroundLayer ChunkBakeJob::result() const {
  const Impl& j = *impl_;
  if (!j.finished) throw std::logic_error("The chunk isn't baked yet: step() until it is.");
  GroundLayer L;
  L.chunk = j.in.chunk;
  L.w = j.w;
  L.h = j.h;
  L.gx0 = j.gx0;
  L.gy0 = j.gy0;
  auto sprite = std::make_shared<BakedSprite>();
  sprite->key = j.in.key;
  sprite->w = j.w;
  sprite->h = j.h;
  sprite->ax = -j.gx0;
  sprite->ay = -j.gy0;
  sprite->rgba = j.data;
  L.sprite = std::move(sprite);
  L.depth_ref = j.depth_ref;
  L.depth_step = j.depth_step;
  int covered = 0;
  for (std::size_t o = 0; o < j.N; o += 1)
    if (j.data[o * 4] || j.data[o * 4 + 1]) covered += 1;
  L.stats = {static_cast<int>(j.faces.size()), static_cast<int>(j.N), covered};
  L.part = j.part;
  L.parts = {j.in.chunk, j.wi0, j.wj0, j.in.origin[0], j.in.origin[1], j.cx0, j.cy0, {}};
  L.parts.ids = j.part;
  std::sort(L.parts.ids.begin(), L.parts.ids.end());
  L.parts.ids.erase(std::unique(L.parts.ids.begin(), L.parts.ids.end()), L.parts.ids.end());
  if (!L.parts.ids.empty() && L.parts.ids[0] == kNoPart) L.parts.ids.erase(L.parts.ids.begin());
  return L;
}

GroundLayer bake_chunk(ChunkBakeInput input) {
  ChunkBakeJob job(std::move(input));
  while (!job.step(1 << 30)) {
  }
  return job.result();
}

std::shared_ptr<const GroundLayer> shared_ground_layer(const ChunkBakeInput& input) {
  std::string key = input.key + "|" + std::to_string(input.seed) + "|" + std::to_string(reinterpret_cast<std::uintptr_t>(input.terrain));
  if (input.only) key += "|" + std::to_string(*input.only);
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const GroundLayer>> held;
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto p = held[key].lock()) return p;
  }
  auto made = std::make_shared<const GroundLayer>(bake_chunk(input));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto p = held[key].lock()) return p;
  held[key] = made;
  return made;
}

std::vector<std::uint8_t> save_layer(const GroundLayer& L) {
  PlainWriter w;
  w.value(static_cast<std::int32_t>(L.chunk));
  w.value(static_cast<std::int32_t>(L.w));
  w.value(static_cast<std::int32_t>(L.h));
  w.value(L.gx0);
  w.value(L.gy0);
  w.value(L.depth_ref);
  w.value(L.depth_step);
  w.value(L.stats);
  w.text(L.sprite->key);
  w.array(L.sprite->rgba);
  w.array(L.part);
  for (const int v : {L.parts.chunk, L.parts.i0, L.parts.j0, L.parts.oi, L.parts.oj, L.parts.cx0, L.parts.cy0}) w.value(static_cast<std::int32_t>(v));
  w.array(L.parts.ids);
  return w.take();
}
GroundLayer load_layer(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  GroundLayer L;
  L.chunk = r.value<std::int32_t>();
  L.w = r.value<std::int32_t>();
  L.h = r.value<std::int32_t>();
  L.gx0 = r.value<double>();
  L.gy0 = r.value<double>();
  L.depth_ref = r.value<double>();
  L.depth_step = r.value<double>();
  L.stats = r.value<LayerStats>();
  auto sprite = std::make_shared<BakedSprite>();
  sprite->key = r.text();
  sprite->w = L.w;
  sprite->h = L.h;
  sprite->ax = -L.gx0;
  sprite->ay = -L.gy0;
  sprite->rgba = r.array<std::uint8_t>();
  L.sprite = std::move(sprite);
  L.part = r.array<std::uint32_t>();
  L.parts.chunk = r.value<std::int32_t>();
  L.parts.i0 = r.value<std::int32_t>();
  L.parts.j0 = r.value<std::int32_t>();
  L.parts.oi = r.value<std::int32_t>();
  L.parts.oj = r.value<std::int32_t>();
  L.parts.cx0 = r.value<std::int32_t>();
  L.parts.cy0 = r.value<std::int32_t>();
  L.parts.ids = r.array<std::uint32_t>();
  return L;
}

Composed compose_ground(std::span<const GroundLayer* const> layers, const GroundPalette& palette, const ComposeOptions& c) {
  const auto n = static_cast<std::size_t>(c.width) * static_cast<std::size_t>(c.height);
  Composed out;
  out.rgba.resize(n * 4);
  out.depth.assign(n, std::numeric_limits<float>::infinity());
  out.index.assign(n, -1);
  for (std::size_t o = 0; o < n; o += 1) {
    out.rgba[o * 4] = static_cast<std::uint8_t>(c.clear[0]);
    out.rgba[o * 4 + 1] = static_cast<std::uint8_t>(c.clear[1]);
    out.rgba[o * 4 + 2] = static_cast<std::uint8_t>(c.clear[2]);
    out.rgba[o * 4 + 3] = 255;
  }
  const auto cycle_of = [&](int idx) {
    for (const CycleRange& r : palette.cycles)
      if (idx >= r.base && idx < r.base + r.length) return r.base + static_cast<int>(std::fmod(idx - r.base + std::floor(c.time * r.speed), r.length));
    return idx;
  };
  for (const GroundLayer* L : layers) {
    const auto& data = L->data();
    for (int y = 0; y < L->h; y += 1) {
      const double py = L->gy0 + y - c.gy;
      if (!(py >= 0 && py < c.height)) continue;
      for (int x = 0; x < L->w; x += 1) {
        const double px = L->gx0 + x - c.gx;
        if (!(px >= 0 && px < c.width)) continue;
        const auto q = static_cast<std::size_t>(y * L->w + x) * 4;
        const int code = data[q] | (data[q + 1] << 8);
        if (!code) continue;
        const double d = L->depth_ref + ((data[q + 2] | (data[q + 3] << 8)) - 32768) * L->depth_step;
        const auto o = static_cast<std::size_t>(py) * static_cast<std::size_t>(c.width) + static_cast<std::size_t>(px);
        if (d > static_cast<double>(out.depth[o])) continue;
        out.depth[o] = static_cast<float>(d);
        const int idx = cycle_of(code - 1);
        out.index[o] = idx;
        const RGB& col = palette.colours[static_cast<std::size_t>(idx)];
        out.rgba[o * 4] = static_cast<std::uint8_t>(col[0]);
        out.rgba[o * 4 + 1] = static_cast<std::uint8_t>(col[1]);
        out.rgba[o * 4 + 2] = static_cast<std::uint8_t>(col[2]);
      }
    }
  }
  return out;
}

}  // namespace keel::terrain
