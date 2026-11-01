// packages/elevation/src/shape.ts. Each cell a corridor touches takes its nearest point on the line, the first found on a tie,
// which is what all three of the TS's raster paths compute; one flat window does it here.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/elevation.hpp"
#include "keel/js_math.hpp"
#include "keel/noise.hpp"

namespace keel {
namespace {

double own(double d, double blend) { return d <= 0 ? 1 : blend <= 0 ? 0 : 1 - smooth(0, blend, d); }

template <class F>
double level(HeightGrid& g, double xa, double za, double xb, double zb, F dist, const LevelOptions& o) {
  const int i0 = static_cast<int>(js::max(0, std::floor((xa - g.x0) / g.cell))), i1 = static_cast<int>(js::min(g.w - 1, std::ceil((xb - g.x0) / g.cell)));
  const int j0 = static_cast<int>(js::max(0, std::floor((za - g.z0) / g.cell))), j1 = static_cast<int>(js::min(g.h - 1, std::ceil((zb - g.z0) / g.cell)));
  double target;
  if (o.height) {
    target = *o.height;
  } else {
    double sum = 0;
    int n = 0;
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i)
        if (dist(cell_x(g, i), cell_z(g, j)) <= 0) {
          sum += g.data[static_cast<std::size_t>(j) * g.w + i];
          n += 1;
        }
    target = n ? sum / n : sample(g, (xa + xb) / 2, (za + zb) / 2);
  }
  for (int j = j0; j <= j1; ++j) {
    for (int i = i0; i <= i1; ++i) {
      const double d = dist(cell_x(g, i), cell_z(g, j)), w = own(d, o.blend);
      const std::size_t k = static_cast<std::size_t>(j) * g.w + i;
      if (o.lock && (*o.lock)[k]) continue;
      if (w > 0) g.data[k] = static_cast<float>(g.data[k] + (target - g.data[k]) * w);
      if (o.lock && d <= 0) (*o.lock)[k] = 1;
    }
  }
  return target;
}

double locked_at(const HeightGrid& g, const LockGrid& lock, double x, double z) {
  const double u = js::max(0, js::min(g.w - 1, (x - g.x0) / g.cell)), v = js::max(0, js::min(g.h - 1, (z - g.z0) / g.cell));
  const int i = static_cast<int>(js::min(g.w - 2, std::floor(u))), j = static_cast<int>(js::min(g.h - 2, std::floor(v)));
  const double fu = u - i, fv = v - j;
  double sum = 0, wt = 0;
  const struct { int di, dj; double w; } corners[4] = {{0, 0, (1 - fu) * (1 - fv)}, {1, 0, fu * (1 - fv)}, {0, 1, (1 - fu) * fv}, {1, 1, fu * fv}};
  for (const auto& c : corners) {
    const std::size_t k = static_cast<std::size_t>(j + c.dj) * g.w + i + c.di;
    if (lock[k]) {
      sum += g.data[k] * c.w;
      wt += c.w;
    }
  }
  return wt > 0 ? sum / wt : sample(g, x, z);
}

struct Fixed {
  double s, y;
};

}  // namespace

int seed_int(std::string_view seed) {
  std::uint32_t h = 0x811c9dc5;
  // charCodeAt: UTF-16 units from UTF-8.
  for (std::size_t i = 0; i < seed.size();) {
    const auto b = static_cast<unsigned char>(seed[i]);
    const int extra = b < 0x80 ? 0 : b < 0xe0 ? 1 : b < 0xf0 ? 2 : 3;
    std::uint32_t c = extra == 0 ? b : b & (0x3f >> extra);
    for (int k = 1; k <= extra; ++k) c = (c << 6) | (static_cast<unsigned char>(seed[i + k]) & 0x3f);
    i += extra + 1;
    if (c >= 0x10000) {
      c -= 0x10000;
      h = (h ^ (0xd800 + (c >> 10))) * 0x01000193u;
      h = (h ^ (0xdc00 + (c & 0x3ff))) * 0x01000193u;
    } else {
      h = (h ^ c) * 0x01000193u;
    }
  }
  return static_cast<int>(h);
}

HillSteps::HillSteps(HeightGrid& grid, int seed, HillOptions options, long long max_cells) : g_(grid), o_(std::move(options)), seed_(seed), max_cells_(max_cells) {
  if (max_cells < 1) throw std::range_error("Hill slice must contain a positive whole number of cells");
}

bool HillSteps::step() {
  const long long total = static_cast<long long>(g_.w) * g_.h, end = js::min(static_cast<double>(total), static_cast<double>(done_ + max_cells_));
  const double k = 1 / o_.scale;
  for (; done_ < end; ++done_) {
    const int i = static_cast<int>(done_ % g_.w), j = static_cast<int>(done_ / g_.w);
    const double x = cell_x(g_, i), z = cell_z(g_, j), amp = o_.amplitude_at ? o_.amplitude_at(x, z) : o_.amplitude;
    float& cell = g_.data[static_cast<std::size_t>(done_)];
    cell = static_cast<float>(cell + (fbm2(x * k, z * k, seed_, o_.octaves) - 0.5) * 2 * amp);
  }
  return done_ < total;
}

double HillSteps::progress() const { return static_cast<double>(done_) / (static_cast<double>(g_.w) * g_.h); }

void add_hills(HeightGrid& g, int seed, const HillOptions& options) {
  HillSteps steps(g, seed, options, static_cast<long long>(g.w) * g.h);
  while (steps.step()) {
  }
}

CorridorProfile grade_corridor(HeightGrid& g, std::span<const double> xs, std::span<const double> zs, const CorridorOptions& o) {
  constexpr double kInf = std::numeric_limits<double>::infinity();
  std::vector<double> px, pz, ps;
  double run = 0;
  for (std::size_t n = 0; n < xs.size(); ++n) {
    if (n > 0) {
      const double dx = xs[n] - xs[n - 1], dz = zs[n] - zs[n - 1], l = std::sqrt(dx * dx + dz * dz);
      const int steps = static_cast<int>(js::max(1, std::ceil(l / g.cell)));
      for (int k = 1; k <= steps; ++k) {
        px.push_back(xs[n - 1] + (dx * k) / steps);
        pz.push_back(zs[n - 1] + (dz * k) / steps);
        ps.push_back(run + (l * k) / steps);
      }
      run += l;
    } else {
      px.push_back(xs[0]);
      pz.push_back(zs[0]);
      ps.push_back(0);
    }
  }
  const std::size_t m = px.size();
  std::vector<double> y(m), s = ps;
  for (std::size_t n = 0; n < m; ++n) y[n] = sample(g, px[n], pz[n]);
  std::vector<std::size_t> held;
  std::vector<double> held_y;
  if (o.lock) {
    for (std::size_t n = 0; n < m; ++n) {
      const double i = js_round((px[n] - g.x0) / g.cell), j = js_round((pz[n] - g.z0) / g.cell);
      if (i >= 0 && j >= 0 && i < g.w && j < g.h && (*o.lock)[static_cast<std::size_t>(j) * g.w + static_cast<std::size_t>(i)]) {
        held.push_back(n);
        held_y.push_back(locked_at(g, *o.lock, px[n], pz[n]));
      }
    }
  }
  const long long win = static_cast<long long>(js::max(1, js_round(o.smoothing / g.cell / 2)));
  const std::vector<double> raw = y;
  for (long long n = 0; n < static_cast<long long>(m); ++n) {
    double sum = 0;
    int c = 0;
    for (long long k = std::max(0LL, n - win); k <= std::min(static_cast<long long>(m) - 1, n + win); ++k) {
      sum += raw[static_cast<std::size_t>(k)];
      c += 1;
    }
    y[static_cast<std::size_t>(n)] = sum / c;
  }
  if (o.end_a) y[0] = *o.end_a;
  if (o.end_b) y[m - 1] = *o.end_b;
  for (int pass = 0; pass < 2; ++pass) {
    for (std::size_t n = 1; n < m; ++n) {
      const double lim = o.max_grade * (s[n] - s[n - 1]);
      y[n] = js::max(y[n - 1] - lim, js::min(y[n - 1] + lim, y[n]));
    }
    for (std::size_t n = m - 1; n-- > 0;) {
      const double lim = o.max_grade * (s[n + 1] - s[n]);
      y[n] = js::max(y[n + 1] - lim, js::min(y[n + 1] + lim, y[n]));
    }
  }
  const double L = s[m - 1], fa = o.end_flat[0], fb = o.end_flat[1];
  std::vector<Fixed> fixed;
  if (o.end_a) fixed.push_back({fa, *o.end_a});
  for (std::size_t k = 0; k < held.size(); ++k) fixed.push_back({s[held[k]], held_y[k]});
  if (o.end_b) fixed.push_back({L - fb, *o.end_b});
  std::stable_sort(fixed.begin(), fixed.end(), [](const Fixed& p, const Fixed& q) { return p.s < q.s; });
  if (!fixed.empty()) {
    std::size_t k = 0;
    for (std::size_t n = 0; n < m; ++n) {
      const double sn = s[n];
      while (k < fixed.size() && fixed[k].s < sn) k += 1;
      const Fixed* p = k > 0 ? &fixed[k - 1] : nullptr;
      const Fixed* q = k < fixed.size() ? &fixed[k] : nullptr;
      if (o.end_a && sn <= fa) {
        y[n] = *o.end_a;
        continue;
      }
      if (o.end_b && sn >= L - fb) {
        y[n] = *o.end_b;
        continue;
      }
      double lo = -kInf, hi = kInf;
      if (p) {
        lo = js::max(lo, p->y - o.max_grade * (sn - p->s));
        hi = js::min(hi, p->y + o.max_grade * (sn - p->s));
      }
      if (q) {
        lo = js::max(lo, q->y - o.max_grade * (q->s - sn));
        hi = js::min(hi, q->y + o.max_grade * (q->s - sn));
      }
      if (lo <= hi) y[n] = js::max(lo, js::min(hi, y[n]));
      else if (p && q) y[n] = p->y + ((q->y - p->y) * (sn - p->s)) / js::max(1e-9, q->s - p->s);
    }
  }
  const double reach = o.half + o.blend;
  double min_x = kInf, max_x = -kInf, min_z = kInf, max_z = -kInf;
  for (std::size_t n = 0; n < m; ++n) {
    min_x = js::min(min_x, px[n]);
    max_x = js::max(max_x, px[n]);
    min_z = js::min(min_z, pz[n]);
    max_z = js::max(max_z, pz[n]);
  }
  const int wi0 = static_cast<int>(js::max(0, std::floor((min_x - reach - g.x0) / g.cell))), wi1 = static_cast<int>(js::min(g.w - 1, std::ceil((max_x + reach - g.x0) / g.cell)));
  const int wj0 = static_cast<int>(js::max(0, std::floor((min_z - reach - g.z0) / g.cell))), wj1 = static_cast<int>(js::min(g.h - 1, std::ceil((max_z + reach - g.z0) / g.cell)));
  const int ww = wi1 - wi0 + 1, wh = wj1 - wj0 + 1;
  if (!(ww > 0 && wh > 0)) return {std::move(s), std::move(y)};
  const std::size_t window = static_cast<std::size_t>(ww) * wh;
  std::vector<double> best_d(window, kInf), best_y(window, 0);
  std::vector<std::uint8_t> seen(window, 0);
  std::vector<std::size_t> touched;
  for (std::size_t n = 1; n < m; ++n) {
    const double ax = px[n - 1], az = pz[n - 1], dx = px[n] - ax, dz = pz[n] - az;
    const double squared = dx * dx + dz * dz, l2 = squared != 0 ? squared : 1;
    const int i0 = static_cast<int>(js::max(0, std::floor((js::min(ax, px[n]) - reach - g.x0) / g.cell))), i1 = static_cast<int>(js::min(g.w - 1, std::ceil((js::max(ax, px[n]) + reach - g.x0) / g.cell)));
    const int j0 = static_cast<int>(js::max(0, std::floor((js::min(az, pz[n]) - reach - g.z0) / g.cell))), j1 = static_cast<int>(js::min(g.h - 1, std::ceil((js::max(az, pz[n]) + reach - g.z0) / g.cell)));
    for (int j = j0; j <= j1; ++j) {
      for (int i = i0; i <= i1; ++i) {
        const double cx = cell_x(g, i), cz = cell_z(g, j), t = js::max(0, js::min(1, ((cx - ax) * dx + (cz - az) * dz) / l2));
        const double ex = ax + dx * t - cx, ez = az + dz * t - cz, d = std::sqrt(ex * ex + ez * ez);
        if (d > reach) continue;
        const std::size_t at = static_cast<std::size_t>(j - wj0) * ww + (i - wi0);
        if (!seen[at] || d < best_d[at]) {
          if (!seen[at]) {
            seen[at] = 1;
            touched.push_back(at);
          }
          best_d[at] = d;
          best_y[at] = y[n - 1] + (y[n] - y[n - 1]) * t;
        }
      }
    }
  }
  const auto global = [&](std::size_t at) { return (at / ww + wj0) * static_cast<std::size_t>(g.w) + (at % ww + wi0); };
  for (const std::size_t at : touched) {
    const std::size_t k = global(at);
    if (o.lock && (*o.lock)[k]) continue;
    const double w = own(best_d[at] - o.half, o.blend);
    g.data[k] = static_cast<float>(g.data[k] + (best_y[at] - g.data[k]) * w);
  }
  if (o.lock)
    for (const std::size_t at : touched)
      if (best_d[at] <= o.half) (*o.lock)[global(at)] = 1;
  return {std::move(s), std::move(y)};
}

double level_disc(HeightGrid& g, double x, double z, double r, const LevelOptions& o) {
  const auto dist = [&](double cx, double cz) { return std::sqrt((cx - x) * (cx - x) + (cz - z) * (cz - z)) - r; };
  return level(g, x - r - o.blend, z - r - o.blend, x + r + o.blend, z + r + o.blend, dist, o);
}

double level_rect(HeightGrid& g, double x, double z, double width, double depth, double yaw, const LevelOptions& o) {
  const double c = dcos(yaw), sn = dsin(yaw), hw = width / 2, hd = depth / 2, reach = std::sqrt(hw * hw + hd * hd) + o.blend;
  const auto dist = [&](double cx, double cz) {
    const double lx = (cx - x) * c - (cz - z) * sn, lz = (cx - x) * sn + (cz - z) * c;
    const double qx = std::fabs(lx) - hw, qz = std::fabs(lz) - hd;
    const double ox = js::max(qx, 0), oz = js::max(qz, 0);
    return js::max(qx, qz) <= 0 ? js::max(qx, qz) : std::sqrt(ox * ox + oz * oz);
  };
  return level(g, x - reach, z - reach, x + reach, z + reach, dist, o);
}

}  // namespace keel
