// packages/terrain/src/ground-gpu-data.ts: what a fragment shader needs to paint a chunk's ground at any scale. The mesh and tiles
// are plain data; the drawing is the host's. Every vertex also carries the part it belongs to.
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_ground.hpp"

namespace keel::terrain {
namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr int E_KIND = 5;
std::uint32_t bits_of(double v) { return std::bit_cast<std::uint32_t>(static_cast<float>(v)); }
using Pts = std::array<V3, 4>;
Pts reversed(const Pts& q) { return {q[3], q[2], q[1], q[0]}; }

struct Mesh {
  GpuChunkData& out;
  const Terrain& t;
  const std::optional<std::uint32_t> only;
  double ax, az;
  double x0b = kInf, y0b = kInf, z0b = kInf, x1b = -kInf, y1b = -kInf, z1b = -kInf;
  std::vector<std::string>& materials;

  int mat_of(const std::string& name) {
    const auto it = std::find(materials.begin(), materials.end(), name);
    if (it != materials.end()) return static_cast<int>(it - materials.begin());
    materials.push_back(name);
    return static_cast<int>(materials.size()) - 1;
  }
  void face(int kind, int li, int lj, int dir, int mat, std::span<const V3> pts, std::uint32_t id) {
    if (only && id != *only) return;
    double nx = 0, ny = 0, nz = 0;
    for (std::size_t v = 0; v < pts.size(); v += 1) {
      const V3& p = pts[v];
      const V3& q = pts[(v + 1) % pts.size()];
      nx += (p[1] - q[1]) * (p[2] + q[2]);
      ny += (p[2] - q[2]) * (p[0] + q[0]);
      nz += (p[0] - q[0]) * (p[1] + q[1]);
    }
    const double L = dhypot(nx, ny, nz);
    if (L < 1e-12) return;
    nx /= L;
    ny /= L;
    nz /= L;
    const auto info0 = static_cast<std::uint32_t>(kind | (dir << 4) | (mat << 8));
    const std::uint32_t info1 = (static_cast<std::uint32_t>(li) & 0xffff) | ((static_cast<std::uint32_t>(lj) & 0xffff) << 16);
    for (std::size_t v = 1; v + 1 < pts.size(); v += 1)
      for (const V3* p : {&pts[0], &pts[v], &pts[v + 1]}) {
        for (const double x : {(*p)[0] - ax, (*p)[1], (*p)[2] - az, nx, ny, nz}) out.vertices.push_back(static_cast<float>(x));
        out.info.push_back(info0);
        out.info.push_back(info1);
        out.part.push_back(id);
        x0b = js::min(x0b, (*p)[0]);
        y0b = js::min(y0b, (*p)[1]);
        z0b = js::min(z0b, (*p)[2]);
        x1b = js::max(x1b, (*p)[0]);
        y1b = js::max(y1b, (*p)[1]);
        z1b = js::max(z1b, (*p)[2]);
      }
  }
  void solid(const GroundExtra& s, int li, int lj, std::uint32_t id) {
    const int m = mat_of(s.mat);
    if (only && id != *only) return;
    const double yaw = s.yaw.value_or(0), c = jsmath::cos(yaw), sn = jsmath::sin(yaw);
    const auto W = [&](double lx, double ly, double lz) { return V3{s.c[0] + c * lx + sn * lz, s.c[1] + ly, s.c[2] - sn * lx + c * lz}; };
    const double hx = s.h[0], hy = s.h[1], hz = s.h[2];
    const auto q = [&](const Pts& p) { face(E_KIND, li, lj, 0, m, p, id); };
    if (s.wedge) {
      const double lo = js::max(0, js::min(0.98, s.lo.value_or(0)));
      const double yf = -hy + 2 * hy * lo;
      q({W(-hx, yf, hz), W(hx, yf, hz), W(hx, hy, -hz), W(-hx, hy, -hz)});
      q({W(-hx, -hy, -hz), W(-hx, hy, -hz), W(hx, hy, -hz), W(hx, -hy, -hz)});
      if (lo > 0) q({W(-hx, -hy, hz), W(hx, -hy, hz), W(hx, yf, hz), W(-hx, yf, hz)});
      q({W(hx, -hy, hz), W(hx, -hy, -hz), W(hx, hy, -hz), W(hx, yf, hz)});
      q({W(-hx, -hy, hz), W(-hx, yf, hz), W(-hx, hy, -hz), W(-hx, -hy, -hz)});
      return;
    }
    const auto P = [&](double a, double b, double d) { return W(a * hx, b * hy, d * hz); };
    q({P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1), P(1, 1, -1)});
    q({P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1)});
    q({P(-1, -1, -1), P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1)});
    q({P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1)});
    q({P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1), P(-1, 1, -1)});
    q({P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1)});
  }
};

GpuChunkData build_mesh(const GpuChunkInput& input, const AutoTiles* au, std::optional<std::uint32_t> only) {
  const Terrain& t = *input.terrain;
  GpuChunkData out;
  const auto rect = input.rect ? *input.rect : t.chunk_rect(input.chunk);
  const auto [ci0, cj0, ci1, cj1] = rect;
  const auto [oi, oj] = input.origin;
  const double ts = t.tile_size, sh = t.step_height, OX = oi * ts, OZ = oj * ts, ax = ci0 * ts + OX, az = cj0 * ts + OZ;
  const bool decks = input.decks;
  int low = std::numeric_limits<int>::max();
  for (const std::int16_t v : t.height) low = std::min(low, static_cast<int>(v));
  const int floor_lv = low - 2;
  const int li0 = ci0 - kGpuApron, lj0 = cj0 - kGpuApron;
  if (!only) out.tiles = gpu_tile_data(input, au);
  Mesh m{out, t, only, ax, az, kInf, kInf, kInf, -kInf, -kInf, -kInf, out.materials};
  const auto deck = [&](int i, int j, int li, int lj) {
    const auto kk = static_cast<std::size_t>(t.index(i, j));
    if (!(decks && (t.flags[kk] & kBridge))) return;
    const double y = t.deck[kk] * sh, cx = (i + 0.5) * ts + OX, cz = (j + 0.5) * ts + OZ;
    const bool along_x = t.dir[kk] == 1;
    const auto add = [&](V3 c, V3 he, const char* mat, int sub) {
      GroundExtra e;
      e.c = c;
      e.h = he;
      e.mat = mat;
      m.solid(e, li, lj, part_id(PartKind::deck, sub, li, lj));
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
  };
  const auto tile = [&](int i, int j) {
    const auto kk = static_cast<std::size_t>(t.index(i, j));
    const int li = i - li0, lj = j - lj0;
    const auto c = corner_levels(t, i, j);
    const double x0 = i * ts + OX, x1 = (i + 1) * ts + OX, z0 = j * ts + OZ, z1 = (j + 1) * ts + OZ;
    const auto edge = [&](int d) -> std::array<std::array<double, 2>, 2> {
      if (d == 0) return {{{x0, z1}, {x1, z1}}};
      if (d == 1) return {{{x1, z0}, {x1, z1}}};
      if (d == 2) return {{{x0, z0}, {x1, z0}}};
      return {{{x0, z0}, {x0, z1}}};
    };
    const Pts top{V3{x0, c[0] * sh, z0}, V3{x0, c[2] * sh, z1}, V3{x1, c[3] * sh, z1}, V3{x1, c[1] * sh, z0}};
    m.face(1, li, lj, 0, 0, top, part_id(PartKind::top, 0, li, lj));
    for (int d = 0; d < 4; d += 1) {
      const auto f = cliff_face(t, i, j, d, floor_lv);
      if (!f) continue;
      const auto E = edge(d);
      const Pts q{V3{E[0][0], f->low[0] * sh, E[0][1]}, V3{E[1][0], f->low[1] * sh, E[1][1]}, V3{E[1][0], f->high[1] * sh, E[1][1]}, V3{E[0][0], f->high[0] * sh, E[0][1]}};
      const Pts w = d == 0 || d == 3 ? q : reversed(q);
      m.face(2, li, lj, d, 0, w, part_id(PartKind::side, d, li, lj));
    }
    const int lw = t.water[kk];
    if (lw != kWaterNone && lw > t.height[kk]) {
      const double y = lw * sh;
      const Pts q{V3{x0, y, z0}, V3{x0, y, z1}, V3{x1, y, z1}, V3{x1, y, z0}};
      m.face(3, li, lj, 0, 0, q, part_id(PartKind::water, 0, li, lj));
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
        const Pts fall{V3{E[0][0], below * sh, E[0][1]}, V3{E[1][0], below * sh, E[1][1]}, V3{E[1][0], y, E[1][1]}, V3{E[0][0], y, E[0][1]}};
        const Pts w = d == 0 || d == 3 ? fall : reversed(fall);
        m.face(4, li, lj, d, 0, w, part_id(PartKind::fall, d, li, lj));
      }
    }
    deck(i, j, li, lj);
  };
  if (only) {
    // (One part alone still names every material first, in the whole's order: a vertex's material index is the whole's.)
    for (int j = cj0; j < cj1; j += 1)
      for (int i = ci0; i < ci1; i += 1)
        if (decks && t.inside(i, j) && (t.flags[static_cast<std::size_t>(t.index(i, j))] & kBridge)) {
          m.mat_of("deck");
          m.mat_of("wood");
        }
    const int li = static_cast<int>(*only & 0xfff), lj = static_cast<int>((*only >> 12) & 0xfff);
    if (kind_of_part(*only) != PartKind::extra && t.inside(li + li0, lj + lj0)) tile(li + li0, lj + lj0);
  } else {
    for (int j = cj0; j < cj1; j += 1)
      for (int i = ci0; i < ci1; i += 1)
        if (t.inside(i, j)) tile(i, j);
  }
  if (!only || kind_of_part(*only) == PartKind::extra)
    for (std::size_t n = 0; n < input.extras.size(); n += 1) {
      const GroundExtra& e = input.extras[n];
      const double i = js::max(ci0, js::min(ci1 - 1, std::floor((e.c[0] - OX) / ts))), j = js::max(cj0, js::min(cj1 - 1, std::floor((e.c[2] - OZ) / ts)));
      m.solid(e, static_cast<int>(i) - li0, static_cast<int>(j) - lj0, extra_part(static_cast<int>(n)));
    }
  out.count = static_cast<int>(out.vertices.size() / 6);
  out.anchor = {ax, 0, az};
  out.size = {t.width, t.depth};
  out.origin = input.origin;
  out.rect = rect;
  out.bounds = std::isfinite(m.x0b) ? std::array<double, 6>{m.x0b, m.y0b, m.z0b, m.x1b, m.y1b, m.z1b} : std::array<double, 6>{ax, 0, az, ax, 0, az};
  out.parts = {input.chunk, li0, lj0, oi, oj, 0, 0, out.part};
  std::sort(out.parts.ids.begin(), out.parts.ids.end());
  out.parts.ids.erase(std::unique(out.parts.ids.begin(), out.parts.ids.end()), out.parts.ids.end());
  return out;
}
}  // namespace

GpuTileData gpu_tile_data(const GpuChunkInput& input, const AutoTiles* au_in) {
  const Terrain& t = *input.terrain;
  AutoTiles computed;
  if (!au_in) au_in = input.auto_tiles;
  if (!au_in) {
    computed = auto_tile(t);
    au_in = &computed;
  }
  const AutoTiles& au = *au_in;
  const auto rect = input.rect ? *input.rect : t.chunk_rect(input.chunk);
  const auto [ci0, cj0, ci1, cj1] = rect;
  const auto [oi, oj] = input.origin;
  const GroundSurface* surface = input.surface;
  const int A = kGpuApron;
  const int i0 = ci0 - A, j0 = cj0 - A, dw = ci1 - ci0 + 2 * A, dd = cj1 - cj0 + 2 * A;
  const int tw = dw + 1, th = 3 * dd + 1;
  GpuTileData out;
  out.texels.assign(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th) * 4, 0);
  auto& texels = out.texels;
  const int W = t.width, D = t.depth;
  const auto inside = [&](int i, int j) { return i >= 0 && j >= 0 && i < W && j < D; };
  const int RW = dw + 2, RD = dd + 2;
  std::vector<std::int16_t> lv(static_cast<std::size_t>(RW * RD * 4)), top(static_cast<std::size_t>(RW * RD));
  for (int rj = 0; rj < RD; rj += 1)
    for (int ri = 0; ri < RW; ri += 1) {
      const int i = i0 - 1 + ri, j = j0 - 1 + rj;
      if (!inside(i, j)) continue;
      const auto k = static_cast<std::size_t>(j * W + i);
      const int h = t.height[k];
      const auto q = static_cast<std::size_t>(rj * RW + ri) * 4;
      int a = h, b = h, c = h, d = h;
      if (t.flags[k] & kRamp) {
        const int dir = t.dir[k];
        if (dir == 0) { c = h + 1; d = h + 1; }
        else if (dir == 1) { b = h + 1; d = h + 1; }
        else if (dir == 2) { a = h + 1; b = h + 1; }
        else { a = h + 1; c = h + 1; }
      }
      lv[q] = static_cast<std::int16_t>(a);
      lv[q + 1] = static_cast<std::int16_t>(b);
      lv[q + 2] = static_cast<std::int16_t>(c);
      lv[q + 3] = static_cast<std::int16_t>(d);
      top[static_cast<std::size_t>(rj * RW + ri)] = static_cast<std::int16_t>(std::max({a, b, c, d}));
    }
  const auto at = [&](int i, int j) { return static_cast<std::size_t>((j - j0 + 1) * RW + (i - i0 + 1)); };
  const auto top_of = [&](int i, int j) { return static_cast<int>(top[at(i, j)]); };
  static constexpr std::array<std::size_t, 4> EA{2, 1, 0, 0}, EB{3, 3, 1, 2};
  const auto cliff_toward = [&](int i, int j, int d) {
    const auto ud = static_cast<std::size_t>(d);
    const int ni = i + kDx4[ud], nj = j + kDz4[ud];
    if (!inside(ni, nj)) return false;
    const std::size_t q = at(i, j) * 4, o = at(ni, nj) * 4, od = (ud + 2) & 3;
    const int h0 = lv[q + EA[ud]], h1 = lv[q + EB[ud]], l0 = lv[o + EA[od]], l1 = lv[o + EB[od]];
    return !(h0 < l0 || h1 < l1) && std::max(h0 - l0, h1 - l1) > 0;
  };
  const int r_overlay = au.rule("overlay"), r_shore = au.rule("shore"), r_foam = au.rule("foam"), r_deep = au.rule("deep"), r_road = au.rule("road"), r_path = au.rule("path");
  const auto mask_of = [&](int r, std::size_t k) { return r < 0 ? 0u : static_cast<std::uint32_t>(au.masks[static_cast<std::size_t>(r)][k]); };
  const bool has_biome = surface && !surface->biome.empty(), has_light = surface && !surface->light.empty();
  const int sd_s = static_cast<int>(static_cast<std::uint32_t>(static_cast<std::int64_t>(input.seed) * 7919 + 101));
  const int n_var = std::max(1, surface ? surface->variants.value_or(4) : 4);
  static constexpr std::array<int, 8> DI{0, 1, 0, -1, -1, 1, -1, 1}, DJ{1, 0, -1, 0, -1, -1, 1, 1};
  std::uint32_t hash = 0x811c9dc5u;
  const auto mix = [&](std::uint32_t v) { hash = (hash ^ v) * 0x01000193u; };
  for (int lj = 0; lj < dd; lj += 1)
    for (int li = 0; li < dw; li += 1) {
      const int i = i0 + li, j = j0 + lj;
      const auto oA = static_cast<std::size_t>(lj * tw + li) * 4, oB = static_cast<std::size_t>((lj + dd) * tw + li) * 4;
      if (!inside(i, j)) continue;
      const auto k = static_cast<std::size_t>(j * W + i);
      const int tp = top_of(i, j), h = t.height[k];
      texels[oA] = static_cast<std::uint32_t>(t.type[k]) | (static_cast<std::uint32_t>(t.flags[k]) << 8) | (static_cast<std::uint32_t>(has_biome ? surface->biome[k] : 0) << 16) | (static_cast<std::uint32_t>(has_light ? surface->light[k] : 255) << 24);
      texels[oA + 1] = (static_cast<std::uint32_t>(h + 32768) & 0xffff) | ((static_cast<std::uint32_t>(tp + 32768) & 0xffff) << 16);
      texels[oA + 2] = mask_of(r_shore, k) | (mask_of(r_foam, k) << 8) | (mask_of(r_deep, k) << 16) | (mask_of(r_road, k) << 24);
      texels[oA + 3] = mask_of(r_path, k) | (mask_of(r_overlay, k) << 8) | (static_cast<std::uint32_t>(au.overlay[k]) << 16) | (1u << 24);
      std::uint32_t ao = 0, up0 = 0, up1 = 0, up2 = 0, up3 = 0;
      for (int d = 0; d < 8; d += 1) {
        const int ni = i + DI[static_cast<std::size_t>(d)], nj = j + DJ[static_cast<std::size_t>(d)];
        if (!inside(ni, nj)) continue;
        const int u = top_of(ni, nj) - tp;
        if (u > 0) {
          ao |= 1u << d;
          const auto v = static_cast<std::uint32_t>(std::min(255, u));
          if (d == 0) up0 = v;
          else if (d == 1) up1 = v;
          else if (d == 2) up2 = v;
          else if (d == 3) up3 = v;
        }
      }
      const auto west = static_cast<std::uint32_t>(i > 0 ? std::max(0, std::min(255, top_of(i - 1, j) - tp)) : 0);
      std::uint32_t cliffs = 0;
      for (int d = 0; d < 4; d += 1)
        if (cliff_toward(i, j, d)) cliffs |= 1u << d;
      const auto variant = static_cast<std::uint32_t>(n_var > 1 ? tile_variant(i + oi, j + oj, sd_s, n_var) : 0);
      texels[oB] = ao | (up0 << 8) | (up1 << 16) | (up2 << 24);
      texels[oB + 1] = up3 | (variant << 8) | (west << 16) | (cliffs << 24) | ((static_cast<std::uint32_t>(t.dir[k]) & 3) << 28);
      const int w = t.water[k];
      texels[oB + 2] = (w == kWaterNone ? 0u : static_cast<std::uint32_t>(w + 32768) & 0xffff) | ((static_cast<std::uint32_t>(t.deck[k] + 32768) & 0xffff) << 16);
      texels[oB + 3] = 0;
      mix(texels[oA]);
      mix(texels[oA + 1]);
      mix(texels[oA + 2]);
      mix(texels[oA + 3]);
      mix(texels[oB]);
      mix(texels[oB + 1]);
      mix(texels[oB + 2]);
    }
  constexpr int R = 2;
  std::array<int, 16> ids{};
  std::array<double, 16> ws{};
  for (int cj = 0; cj <= dd; cj += 1)
    for (int cI = 0; cI <= dw; cI += 1) {
      const auto o = static_cast<std::size_t>((2 * dd + cj) * tw + cI) * 4;
      const int ci = i0 + cI, cjj = j0 + cj;
      if (!has_biome) {
        texels[o] = 0u | (255u << 8) | (255u << 16);
        texels[o + 1] = bits_of(1);
        continue;
      }
      int n = 0;
      double total = 0;
      for (int jj = cjj - R; jj < cjj + R; jj += 1) {
        const int b = jj < 0 ? 0 : jj >= D ? D - 1 : jj;
        const double wz = R + 0.5 - std::fabs(jj + 0.5 - cjj);
        for (int ii = ci - R; ii < ci + R; ii += 1) {
          const int a = ii < 0 ? 0 : ii >= W ? W - 1 : ii;
          const int bi = surface->biome[static_cast<std::size_t>(b * W + a)];
          const double w = (R + 0.5 - std::fabs(ii + 0.5 - ci)) * wz;
          int m = 0;
          while (m < n && ids[static_cast<std::size_t>(m)] != bi) m += 1;
          if (m == n) {
            ids[static_cast<std::size_t>(n)] = bi;
            ws[static_cast<std::size_t>(n)] = w;
            n += 1;
          } else ws[static_cast<std::size_t>(m)] += w;
          total += w;
        }
      }
      std::uint32_t packed = 0xffffff;
      for (int s0 = 0; s0 < std::min(3, n); s0 += 1) {
        int best = -1;
        for (int m = 0; m < n; m += 1)
          if (ws[static_cast<std::size_t>(m)] >= 0 && (best < 0 || ws[static_cast<std::size_t>(m)] > ws[static_cast<std::size_t>(best)])) best = m;
        packed = (packed & ~(0xffu << (8 * s0))) | (static_cast<std::uint32_t>(ids[static_cast<std::size_t>(best)]) << (8 * s0));
        texels[o + 1 + static_cast<std::size_t>(s0)] = bits_of(ws[static_cast<std::size_t>(best)] / total);
        ws[static_cast<std::size_t>(best)] = -1;
      }
      texels[o] = packed;
      mix(packed);
      mix(texels[o + 1]);
    }
  out.tw = tw;
  out.th = th;
  out.dw = dw;
  out.dd = dd;
  out.i0 = i0;
  out.j0 = j0;
  out.hash = hash;
  return out;
}

GpuChunkData gpu_chunk_data(const GpuChunkInput& input) {
  AutoTiles computed;
  const AutoTiles* au = input.auto_tiles;
  if (!au) {
    computed = auto_tile(*input.terrain);
    au = &computed;
  }
  return build_mesh(input, au, std::nullopt);
}
GpuChunkData gpu_part_mesh(const GpuChunkInput& input, std::uint32_t id) { return build_mesh(input, nullptr, id); }

std::vector<std::uint8_t> save_gpu_chunk(const GpuChunkData& d) {
  PlainWriter w;
  w.array(d.tiles.texels);
  for (const int v : {d.tiles.tw, d.tiles.th, d.tiles.dw, d.tiles.dd, d.tiles.i0, d.tiles.j0}) w.value(static_cast<std::int32_t>(v));
  w.value(d.tiles.hash);
  w.array(d.vertices);
  w.array(d.info);
  w.array(d.part);
  for (const int v : {d.parts.chunk, d.parts.i0, d.parts.j0, d.parts.oi, d.parts.oj}) w.value(static_cast<std::int32_t>(v));
  w.array(d.parts.ids);
  w.value(static_cast<std::int32_t>(d.count));
  w.value(d.anchor);
  w.value(static_cast<std::uint32_t>(d.materials.size()));
  for (const std::string& m : d.materials) w.text(m);
  w.value(d.size);
  w.value(d.origin);
  w.value(d.rect);
  w.value(d.bounds);
  return w.take();
}
GpuChunkData load_gpu_chunk(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  GpuChunkData d;
  d.tiles.texels = r.array<std::uint32_t>();
  for (int* v : {&d.tiles.tw, &d.tiles.th, &d.tiles.dw, &d.tiles.dd, &d.tiles.i0, &d.tiles.j0}) *v = r.value<std::int32_t>();
  d.tiles.hash = r.value<std::uint32_t>();
  d.vertices = r.array<float>();
  d.info = r.array<std::uint32_t>();
  d.part = r.array<std::uint32_t>();
  for (int* v : {&d.parts.chunk, &d.parts.i0, &d.parts.j0, &d.parts.oi, &d.parts.oj}) *v = r.value<std::int32_t>();
  d.parts.ids = r.array<std::uint32_t>();
  d.count = r.value<std::int32_t>();
  d.anchor = r.value<V3>();
  d.materials.resize(r.value<std::uint32_t>());
  for (std::string& m : d.materials) m = r.text();
  d.size = r.value<std::array<int, 2>>();
  d.origin = r.value<std::array<int, 2>>();
  d.rect = r.value<std::array<int, 4>>();
  d.bounds = r.value<std::array<double, 6>>();
  return d;
}

}  // namespace keel::terrain
