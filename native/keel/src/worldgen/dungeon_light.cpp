// packages/worldgen/src/dungeon-light.ts.
#include <algorithm>
#include <cmath>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_crawl.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;

namespace {
bool solid_at(const DungeonScene& s, double x, double z) {
  const double fs = s.tile / SUB;
  const double fx = std::floor(x / fs), fz = std::floor(z / fs);
  if (fx < 0 || fz < 0 || fx >= s.fw || fz >= s.fd) return true;
  const int k = s.fine[static_cast<std::size_t>(fz * s.fw + fx)];
  return k == kFineWall || k == kFinePillar;
}
}  // namespace

LightMask light_mask(const DungeonScene& s, double x, double z, double radius) {
  const double m = MASK_PER_METRE;
  const int size = static_cast<int>(std::ceil(radius * 2 * m)) + 2;
  LightMask out;
  out.size = size;
  out.x0 = std::floor(x * m) / m - (size >> 1) / m;
  out.z0 = std::floor(z * m) / m - (size >> 1) / m;
  out.data.assign(at(size * size), 0);
  const double step = 0.2;
  for (int b = 0; b < size; ++b)
    for (int a = 0; a < size; ++a) {
      const double tx = out.x0 + (a + 0.5) / m, tz = out.z0 + (b + 0.5) / m;
      const double dx = tx - x, dz = tz - z, len = dhypot(dx, dz);
      if (len > radius + 0.5) continue;
      const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
      int lit = 255;
      const double fs = s.tile / SUB;
      const double own = std::floor(tx / fs) + std::floor(tz / fs) * 1e5;
      for (int q = 1; q < n; ++q) {
        const double px = x + (dx * q) / n, pz = z + (dz * q) / n;
        if (std::floor(px / fs) + std::floor(pz / fs) * 1e5 == own) break;
        if (solid_at(s, px, pz)) {
          lit = 0;
          break;
        }
      }
      out.data[at(b * size + a)] = static_cast<std::uint8_t>(lit);
    }
  return out;
}

Fog::Fog(const DungeonDressing& dressing, double radius, double remembered) : S_(dressing), radius_(radius), rem_(static_cast<int>(js_round(remembered * 255))) {
  const std::size_t N = at(dressing.w * dressing.d);
  seen.assign(N, 0);
  visible.assign(N, 0);
  shown.assign(N, 0);
  level.assign(N, 0);
}

void Fog::set_visible(int k) {
  if (!visible[at(k)]) {
    visible[at(k)] = 1;
    visible_count += 1;
  }
  if (!seen[at(k)]) {
    seen[at(k)] = 1;
    seen_count += 1;
  }
}

void Fog::look(double x, double z, const Closed& closed) {
  const int w = S_.w, d = S_.d;
  const double tile = S_.tile;
  std::fill(visible.begin(), visible.end(), std::uint8_t{0});
  visible_count = 0;
  const int ci = static_cast<int>(std::floor(x / tile)), cj = static_cast<int>(std::floor(z / tile));
  const int R = static_cast<int>(std::ceil(radius_ / tile));
  for (int dj = -R; dj <= R; ++dj)
    for (int di = -R; di <= R; ++di) {
      const int i = ci + di, j = cj + dj;
      if (i < 0 || j < 0 || i >= w || j >= d || dhypot(di, dj) * tile > radius_) continue;
      const int n = std::max(1, static_cast<int>(std::ceil(dhypot(di, dj) * 3)));
      bool ok = true;
      for (int q = 1; q < n; ++q) {
        const int a = static_cast<int>(std::floor(ci + 0.5 + static_cast<double>(di * q) / n)), b = static_cast<int>(std::floor(cj + 0.5 + static_cast<double>(dj * q) / n));
        if (a == i && b == j) break;
        const int k = b * w + a;
        const bool wall = k >= 0 && k < w * d && S_.cells[at(k)] == kWall;
        if (wall || (closed && closed(k))) {
          ok = false;
          break;
        }
      }
      if (ok) set_visible(j * w + i);
    }
  const int k0 = cj * w + ci;
  const int room = ci >= 0 && cj >= 0 && ci < w && cj < d ? S_.room_of[at(k0)] : -1;
  if (room < 0) return;
  for (const int k : S_.rooms[at(room)].cells) {
    set_visible(k);
    const int i = k % w, j = k / w;
    for (int dj = -1; dj <= 1; ++dj)
      for (int di = -1; di <= 1; ++di) {
        const int a = i + di, b = j + dj;
        if (a >= 0 && b >= 0 && a < w && b < d && S_.cells[at(b * w + a)] == kWall) set_visible(b * w + a);
      }
  }
}

bool Fog::ease(double dt) {
  bool changed = false;
  const double k = js::min(1, dt * 5);
  for (std::size_t q = 0; q < level.size(); ++q) {
    const double target = visible[q] ? 255 : seen[q] ? rem_ : 0;
    const double cur = level[q];
    if (cur == target) continue;
    const double next = std::fabs(target - cur) < 2 ? target : cur + (target - cur) * k;
    level[q] = static_cast<float>(next);
    const int b = static_cast<int>(js_round(next));
    if (b != shown[q]) {
      shown[q] = static_cast<std::uint8_t>(b);
      changed = true;
    }
  }
  return changed;
}

void Fog::reveal_all() {
  std::fill(seen.begin(), seen.end(), std::uint8_t{1});
  std::fill(visible.begin(), visible.end(), std::uint8_t{1});
  std::fill(level.begin(), level.end(), 255.0F);
  std::fill(shown.begin(), shown.end(), std::uint8_t{255});
  seen_count = visible_count = static_cast<int>(level.size());
}

}  // namespace keel::worldgen
