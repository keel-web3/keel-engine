// packages/worldgen/src/dungeon-scene.ts.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>

#include "keel/codec.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_crawl.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;

DungeonScene build_dungeon_scene(const DungeonDressing& S, bool all) {
  const int w = S.w, d = S.d;
  const double tile = S.tile;
  const CrawlTheme& theme = S.theme;
  const int sub = SUB;
  const double fs = tile / sub;
  const int fw = w * sub, fd = d * sub, FN = fw * fd;
  DungeonScene out;
  std::vector<std::uint8_t>& fine = out.fine;
  std::vector<float>& height = out.height;
  fine.assign(at(FN), 0);
  height.assign(at(FN), 0);
  const std::vector<std::uint8_t>& cells = S.cells;
  const double abyss = theme.abyss_depth;
  const std::set<int> pillar_set(S.pillars.begin(), S.pillars.end());
  const auto cell_of = [=](int fx, int fz) { return (fz / sub) * w + fx / sub; };
  const auto liquid = [](int f) { return f == kFloorWater || f == kFloorLava; };
  const auto floor_at = [&S](int k) { return k >= 0 && at(k) < S.floor.size() ? static_cast<int>(S.floor[at(k)]) : -1; };

  for (int fz = 0; fz < fd; ++fz)
    for (int fx = 0; fx < fw; ++fx) {
      const int k = cell_of(fx, fz), f = S.floor[at(k)], q = fz * fw + fx;
      if (cells[at(k)] == kWall) fine[at(q)] = pillar_set.count(k) ? kFineFloor : kFineVoid;
      else if (f == kFloorPit) fine[at(q)] = kFinePit;
      else if (liquid(f)) fine[at(q)] = kFineLiquid;
      else fine[at(q)] = kFineFloor;
    }
  const double T = theme.wall_thickness, rough = theme.wall_rough;
  std::vector<std::uint8_t> dist(at(FN), 255);
  std::vector<int> q0;
  for (int q = 0; q < FN; ++q)
    if (fine[at(q)] != kFineVoid) {
      dist[at(q)] = 0;
      q0.push_back(q);
    }
  for (std::size_t h = 0; h < q0.size(); ++h) {
    const int q = q0[h], fx = q % fw, fz = (q - fx) / fw;
    if (dist[at(q)] >= T + 2) continue;
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        const int x = fx + dx, z = fz + dz;
        if ((dx || dz) && x >= 0 && z >= 0 && x < fw && z < fd && dist[at(z * fw + x)] > dist[at(q)] + 1) {
          dist[at(z * fw + x)] = static_cast<std::uint8_t>(dist[at(q)] + 1);
          q0.push_back(z * fw + x);
        }
      }
  }
  const int seed_n = static_cast<int>(std::floor(hash2(w, d, 77) * 1e6));
  for (int q = 0; q < FN; ++q) {
    if (fine[at(q)] != kFineVoid || cells[at(cell_of(q % fw, q / fw))] != kWall) continue;
    const int fx = q % fw, fz = (q - fx) / fw;
    const double t = rough > 0 ? T + js_round((vnoise2(fx * 0.35, fz * 0.35, seed_n) - 0.5) * 2.6 * rough) : T;
    if (dist[at(q)] <= js::max(1, t)) fine[at(q)] = kFineWall;
  }
  if (rough > 0.5) {
    for (int q = 0; q < FN; ++q) {
      if (fine[at(q)] != kFineFloor) continue;
      const int fx = q % fw, fz = (q - fx) / fw, k = cell_of(fx, fz), f = S.floor[at(k)];
      if (f != kFloorRoom && f != kFloorCave) continue;
      bool touch = false;
      for (int dz = 0; dz <= 1 && !touch; ++dz)
        for (int dx = 0; dx <= 1; ++dx) {
          const int x = fx + dx, z = fz + dz;
          if ((dx || dz) && x >= 0 && z >= 0 && x < fw && z < fd && fine[at(z * fw + x)] == kFineWall && cells[at(cell_of(x, z))] == kWall) {
            touch = true;
            break;
          }
        }
      if (touch && vnoise2(fx * 0.5 + 3, fz * 0.5, seed_n + 1) > 0.56 && !S.blocked[at(k)]) fine[at(q)] = kFineWall;
    }
  }
  const double h0 = theme.wall_height[0], h1 = theme.wall_height[1];
  for (int q = 0; q < FN; ++q) {
    if (fine[at(q)] != kFineWall) continue;
    const int fx = q % fw, fz = (q - fx) / fw;
    double H = h1;
    if (h1 > h0) {
      const double n = theme.wall_style == 3 ? vnoise2(fx * 0.3, fz * 0.3, seed_n + 2) * 0.7 + hash2(fx >> 1, fz >> 1, seed_n + 3) * 0.3 : vnoise2(fx * 0.09, fz * 0.09, seed_n + 2);
      H = h0 + (h1 - h0) * n;
      const double grain = theme.wall_style == 3 ? 0.25 : 0.125;
      H = js_round(H / grain) * grain;
    }
    height[at(q)] = static_cast<float>(H);
  }
  for (const DressedDoor& dr : S.doors)
    for (int fz = dr.j * sub - 2; fz < (dr.j + 1) * sub + 2; ++fz)
      for (int fx = dr.i * sub - 2; fx < (dr.i + 1) * sub + 2; ++fx) {
        const int q = fz * fw + fx;
        if (fx >= 0 && fz >= 0 && fx < fw && fz < fd && fine[at(q)] == kFineWall) height[at(q)] = static_cast<float>(js::max(height[at(q)], h1));
      }

  // ---------------------------------------------------------------- quads
  std::vector<float>& data = out.quads;
  int part = -1;
  const auto push = [&](int kind, int mat, double px, double py, double pz, double ux, double uy, double uz, double vx, double vy, double vz, double seed, double bits, double cx = NO_COLUMN, double cz = NO_COLUMN, double nx = NO_COLUMN, double nz = NO_COLUMN) {
    for (const double x : {px, py, pz, ux, uy, uz, vx, vy, vz, static_cast<double>(mat), seed, bits + 256 * kind, cx, cz, nx, nz}) data.push_back(static_cast<float>(x));
    out.part.push_back(part);
  };
  std::vector<std::int32_t> rug_at(at(w * d), -1);
  for (std::size_t ri = 0; ri < S.rugs.size(); ++ri) {
    const Rug& r = S.rugs[ri];
    for (int j = r.j0; j < r.j1; ++j)
      for (int i = r.i0; i < r.i1; ++i)
        if (i >= 0 && j >= 0 && i < w && j < d) rug_at[at(j * w + i)] = static_cast<std::int32_t>(ri);
  }
  const auto level_of = [abyss](int f) -> double { return f == kFloorWater ? -0.28 : f == kFloorLava ? -0.22 : f == kFloorPit ? -abyss : f == kFloorWall ? 0 : f == kFloorBridge ? -abyss : 0; };

  int floors = 0;
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const int k = j * w + i, f = pillar_set.count(k) ? static_cast<int>(kFloorRoom) : static_cast<int>(S.floor[at(k)]);
      part = S.room_of[at(k)];
      if (f == kFloorWall) continue;
      if (f == kFloorPit || f == kStairsDown) continue;
      const double x = i * tile, z = j * tile;
      const int v = S.variant[at(k)];
      if (f == kFloorBridge) {
        const int along_x = floor_at(k - 1) != kFloorPit && floor_at(k + 1) != kFloorPit ? 1 : floor_at(k - w) != kFloorPit && floor_at(k + w) != kFloorPit ? 0 : 1;
        push(kQuadFlat, kMatBridge, x, -0.08, z, tile, 0, 0, 0, 0, tile, v, along_x);
        if (along_x) push(kQuadFree, kMatBeam, x, -0.45, z + 0.15, tile, 0, 0, 0, 0.37, 0, v, 0);
        else push(kQuadFree, kMatBeam, x + 0.15, -0.45, z + tile, 0, 0, -tile, 0, 0.37, 0, v, 0);
        floors += 1;
        continue;
      }
      const int mat = liquid(f) ? (f == kFloorLava ? kMatLava : kMatWater) : f == kFloorCorridor ? kMatCorridor : f == kFloorCave ? kMatCave : kMatFloor;
      const int ri = rug_at[at(k)];
      double rx = NO_COLUMN, rz = NO_COLUMN, seed = v;
      if (ri >= 0 && !liquid(f)) {
        const Rug& r = S.rugs[at(ri)];
        rx = (i - r.i0) + 64 * (r.i1 - r.i0);
        rz = (j - r.j0) + 64 * (r.j1 - r.j0);
        seed = v + 256 * (r.style + 1);
      }
      push(kQuadFlat, mat, x, level_of(f), z, tile, 0, 0, 0, 0, tile, seed, S.decor[at(k)], NO_COLUMN, NO_COLUMN, rx, rz);
      floors += 1;
    }
  part = -1;
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const int k = j * w + i;
      if (S.floor[at(k)] != kFloorWall || pillar_set.count(k)) continue;
      push(kQuadFlat, kMatBedrock, i * tile, 0, j * tile, tile, 0, 0, 0, 0, tile, S.variant[at(k)], 0);
    }
  static constexpr std::array<std::size_t, 4> kFour{0, 1, 2, 3}, kNearFaces{2, 3}, kAllColumnFaces{3, 2, 1, 0}, kColumnFaces{3, 2};
  const auto drop_dirs = [&]() { return all ? std::vector<std::size_t>(kFour.begin(), kFour.end()) : std::vector<std::size_t>{kNearFaces[0], kNearFaces[1]}; }();
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const int k = j * w + i, f = S.floor[at(k)];
      part = S.room_of[at(k)];
      if (f == kFloorWall || f == kFloorPit || f == kFloorBridge) continue;
      const double top = level_of(f == kStairsDown ? static_cast<int>(kFloorRoom) : f);
      for (const std::size_t dir : drop_dirs) {
        const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
        const int fn = a < 0 || b < 0 || a >= w || b >= d ? static_cast<int>(kFloorWall) : S.floor[at(b * w + a)];
        if (fn == kFloorWall) continue;
        const double low = level_of(fn);
        if (low >= top - 1e-3) continue;
        const double v = S.variant[at(k)];
        if (dir == 3) push(kQuadFree, kMatDrop, i * tile, low, j * tile, tile, 0, 0, 0, top - low, 0, v, 0);
        else if (dir == 2) push(kQuadFree, kMatDrop, i * tile, low, (j + 1) * tile, 0, 0, -tile, 0, top - low, 0, v, 0);
        else if (dir == 1) push(kQuadFree, kMatDrop, (i + 1) * tile, low, (j + 1) * tile, -tile, 0, 0, 0, top - low, 0, v, 0);
        else push(kQuadFree, kMatDrop, (i + 1) * tile, low, j * tile, 0, 0, tile, 0, top - low, 0, v, 0);
      }
    }
  part = -1;

  int columns = 0;
  const auto kind_at = [&](int fx, int fz) -> int { return fx < 0 || fz < 0 || fx >= fw || fz >= fd ? static_cast<int>(kFineVoid) : fine[at(fz * fw + fx)]; };
  const auto floorish = [](int k) { return k == kFineFloor || k == kFineLiquid || k == kFinePit || k == kFinePillar; };
  const auto ground = [](int k) { return k == kFineFloor || k == kFineLiquid || k == kFinePillar; };
  std::vector<std::uint8_t> front(at(FN));
  for (int fz = 0; fz < fd; ++fz)
    for (int fx = 0; fx < fw; ++fx) {
      const int q = fz * fw + fx;
      if (fine[at(q)] != kFineWall) continue;
      bool behind = false, before = false;
      for (int d2 = 1; d2 <= 4 && !behind; ++d2) behind = floorish(kind_at(fx + d2, fz)) || floorish(kind_at(fx, fz + d2)) || floorish(kind_at(fx + d2, fz + d2));
      for (int d2 = 1; d2 <= 2 && !before; ++d2) before = ground(kind_at(fx - d2, fz)) || ground(kind_at(fx, fz - d2));
      if (behind && !before && !all) front[at(q)] = 1;
    }
  const auto column_dirs = [&]() { return all ? std::vector<std::size_t>(kAllColumnFaces.begin(), kAllColumnFaces.end()) : std::vector<std::size_t>{kColumnFaces[0], kColumnFaces[1]}; }();
  for (int fz = 0; fz < fd; ++fz)
    for (int fx = 0; fx < fw; ++fx) {
      const int q = fz * fw + fx;
      if (fine[at(q)] != kFineWall) continue;
      columns += 1;
      const double H = height[at(q)], x = fx * fs, z = fz * fs, cx = x + fs / 2, cz = z + fs / 2;
      const double seed = std::floor(hash2(fx, fz, 5) * 256);
      part = S.room_of[at(cell_of(fx, fz))];
      const int rim = (kind_at(fx - 1, fz) != kFineWall ? 1 : 0) | (kind_at(fx, fz - 1) != kFineWall ? 2 : 0);
      const int fr = front[at(q)] ? 32 : 0;
      push(kQuadCap, kMatCap, x, H, z, fs, 0, 0, 0, 0, fs, seed, rim | fr, cx, cz);
      for (const std::size_t dir : column_dirs) {
        const int ax = fx + DIR_X[dir], az = fz + DIR_Z[dir];
        const int nk = kind_at(ax, az);
        const double px = dir == 1 || dir == 0 ? x + fs : x, pz = dir == 2 || dir == 1 ? z + fs : z;
        const double ux = dir == 3 ? fs : dir == 1 ? -fs : 0, uz = dir == 2 ? -fs : dir == 0 ? fs : 0;
        if (nk == kFineWall) {
          const double Hn = height[at(az * fw + ax)];
          push(kQuadInner, kMatWall, px, Hn, pz, ux, 0, uz, 0, H - Hn, 0, seed, static_cast<int>(dir) | fr | (front[at(az * fw + ax)] ? 64 : 0), cx, cz, ax * fs + fs / 2, az * fs + fs / 2);
        } else {
          const double yb = nk == kFineFloor || nk == kFinePillar || nk == kFineVoid ? 0 : nk == kFineLiquid ? -0.28 : -abyss;
          push(kQuadFace, kMatWall, px, yb, pz, ux, 0, uz, 0, H - yb, 0, seed, static_cast<int>(dir) | (nk == kFineVoid ? 16 : 0) | fr, cx, cz);
        }
      }
    }
  part = -1;

  static constexpr int OCT = 8;
  for (const int k : S.pillars) {
    const int i = k % w, j = k / w;
    const double cx = (i + 0.5) * tile, cz = (j + 0.5) * tile, H = h1;
    const double seed = S.variant[at(k)];
    for (int f = 0; f < 4; ++f) {
      const int q = (j * sub + 1 + (f >> 1)) * fw + i * sub + 1 + (f & 1);
      fine[at(q)] = kFinePillar;
      height[at(q)] = static_cast<float>(H);
    }
    const auto box = [&, cx = cx, cz = cz, seed = seed](double hx, double y0, double y1, int mat) {
      push(kQuadCap, mat, cx - hx, y1, cz - hx, hx * 2, 0, 0, 0, 0, hx * 2, seed, 1, cx, cz);
      push(kQuadFace, mat, cx - hx, y0, cz - hx, hx * 2, 0, 0, 0, y1 - y0, 0, seed, 3, cx, cz);
      push(kQuadFace, mat, cx - hx, y0, cz + hx, 0, 0, -hx * 2, 0, y1 - y0, 0, seed, 2, cx, cz);
      if (all) {
        push(kQuadFace, mat, cx + hx, y0, cz + hx, -hx * 2, 0, 0, 0, y1 - y0, 0, seed, 1, cx, cz);
        push(kQuadFace, mat, cx + hx, y0, cz - hx, 0, 0, hx * 2, 0, y1 - y0, 0, seed, 0, cx, cz);
      }
    };
    box(0.62, 0, 0.32, kMatTrim);
    const double r = 0.42;
    for (int s = 0; s < OCT; ++s) {
      const double a0 = (static_cast<double>(s) / OCT) * kPi * 2 + kPi / OCT, a1 = (static_cast<double>(s + 1) / OCT) * kPi * 2 + kPi / OCT;
      const double x0 = cx + dcos(a0) * r, z0 = cz + dsin(a0) * r, x1 = cx + dcos(a1) * r, z1 = cz + dsin(a1) * r;
      const double nx = dcos((a0 + a1) / 2), nz = dsin((a0 + a1) / 2);
      if (!all && nx + nz > 0.05) continue;
      push(kQuadFace, kMatPillar, x0, 0.32, z0, x1 - x0, 0, z1 - z0, 0, H - 0.62, 0, seed, 8 + s, cx, cz);
    }
    box(0.58, H - 0.3, H, kMatTrim);
  }

  for (std::size_t index = 0; index < S.doors.size(); ++index) {
    const DressedDoor& dr = S.doors[index];
    const double x0 = dr.i * tile, z0 = dr.j * tile, H = h1;
    const double cx = x0 + tile / 2, cz = z0 + tile / 2;
    const double seed = S.variant[at(dr.cell)];
    bool is_front = false;
    for (int t = 0; t < sub; ++t)
      for (const int o : {-1, -2, sub, sub + 1}) {
        const int a = dr.axis == 1 ? dr.i * sub + o : dr.i * sub + t, b = dr.axis == 1 ? dr.j * sub + t : dr.j * sub + o;
        if (a >= 0 && b >= 0 && a < fw && b < fd && front[at(b * fw + a)] == 1) is_front = true;
      }
    const int F = is_front ? 32 : 0;
    out.doors.push_back({static_cast<int>(index), x0, z0, dr.axis, dr.locked, tile / 2, is_front});
    if (!dr.jambs) continue;
    if (dr.axis == 1) {
      push(kQuadFace, kMatLintel, x0, 1.45, z0, tile, 0, 0, 0, H - 1.45, 0, seed, 3 | F, cx, cz);
      push(kQuadCap, kMatCap, x0, H, z0, tile, 0, 0, 0, 0, tile, seed, F, cx, cz);
      push(kQuadFace, kMatTrim, x0, 0, z0, 0.22, 0, 0, 0, 1.5, 0, seed, 3 | F, cx, cz);
      push(kQuadFace, kMatTrim, x0 + tile - 0.22, 0, z0, 0.22, 0, 0, 0, 1.5, 0, seed, 3 | F, cx, cz);
      push(kQuadFace, kMatTrim, x0 + tile - 0.22, 0, z0 + tile, 0, 0, -tile, 0, 1.5, 0, seed, 2 | F, cx, cz);
    } else {
      push(kQuadFace, kMatLintel, x0, 1.45, z0 + tile, 0, 0, -tile, 0, H - 1.45, 0, seed, 2 | F, cx, cz);
      push(kQuadCap, kMatCap, x0, H, z0, tile, 0, 0, 0, 0, tile, seed, F, cx, cz);
      push(kQuadFace, kMatTrim, x0, 0, z0 + tile, 0, 0, -0.22, 0, 1.5, 0, seed, 2 | F, cx, cz);
      push(kQuadFace, kMatTrim, x0, 0, z0 + 0.22, 0, 0, -0.22, 0, 1.5, 0, seed, 2 | F, cx, cz);
      push(kQuadFace, kMatTrim, x0, 0, z0 + tile - 0.22, tile, 0, 0, 0, 1.5, 0, seed, 3 | F, cx, cz);
    }
  }

  if (S.stairs_up) {
    const int i = S.stairs_up->i, j = S.stairs_up->j, dir = S.stairs_up->dir;
    part = S.room_of[at(j * w + i)];
    const double x0 = i * tile, z0 = j * tile, rise = 0.24;
    const int steps = 6;
    const double run = tile / steps;
    for (int s = 0; s < steps; ++s) {
      const double y = (s + 1) * rise;
      if (dir == 1) {
        push(kQuadFlat, kMatStair, x0, y, z0 + s * run, tile, 0, 0, 0, 0, run, s, 1);
        push(kQuadFree, kMatStair, x0, y - rise, z0 + s * run, tile, 0, 0, 0, rise, 0, s, 2);
        push(kQuadFree, kMatTrim, x0, 0, z0 + (s + 1) * run, 0, 0, -run, 0, y, 0, s, 0);
      } else {
        push(kQuadFlat, kMatStair, x0 + s * run, y, z0, run, 0, 0, 0, 0, tile, s, 1);
        push(kQuadFree, kMatStair, x0 + s * run, y - rise, z0 + tile, 0, 0, -tile, 0, rise, 0, s, 2);
        push(kQuadFree, kMatTrim, x0 + s * run, 0, z0, run, 0, 0, 0, y, 0, s, 0);
      }
    }
    if (dir == 1) push(kQuadFree, kMatOpening, x0 + 0.25, 1.2, z0 + tile - 0.03, tile - 0.5, 0, 0, 0, 1.5, 0, 0, 0);
    else push(kQuadFree, kMatOpening, x0 + tile - 0.03, 1.2, z0 + tile - 0.25, 0, 0, -(tile - 0.5), 0, 1.5, 0, 0, 0);
  }
  if (S.stairs_down) {
    const int i = S.stairs_down->i, j = S.stairs_down->j, dir = S.stairs_down->dir;
    part = S.room_of[at(j * w + i)];
    const double x0 = i * tile, z0 = j * tile, drop = 0.13;
    const int steps = 7;
    const double run = tile / steps;
    for (int s = 0; s < steps; ++s) {
      const double y = -(s + 1) * drop;
      if (dir == 1) {
        push(kQuadFlat, kMatStair, x0, y, z0 + s * run, tile, 0, 0, 0, 0, run, s, 3);
        push(kQuadFree, kMatStair, x0, y, z0 + s * run, tile, 0, 0, 0, drop, 0, s, 2);
      } else {
        push(kQuadFlat, kMatStair, x0 + s * run, y, z0, run, 0, 0, 0, 0, tile, s, 3);
        push(kQuadFree, kMatStair, x0 + s * run, y, z0 + tile, 0, 0, -tile, 0, drop, 0, s, 2);
      }
    }
    const double deep = -(steps + 1) * drop;
    if (dir == 1) {
      push(kQuadFree, kMatDrop, x0 + tile, deep, z0 + tile, 0, 0, -tile, 0, -deep, 0, 1, 0);
      push(kQuadFree, kMatDrop, x0, deep, z0 + tile, tile, 0, 0, 0, -deep, 0, 1, 0);
      push(kQuadFree, kMatOpening, x0 + 0.25, deep - 1.1, z0 + tile - 0.02, tile - 0.5, 0, 0, 0, 1.5, 0, 0, 0);
    } else {
      push(kQuadFree, kMatDrop, x0, deep, z0 + tile, tile, 0, 0, 0, -deep, 0, 1, 0);
      push(kQuadFree, kMatDrop, x0 + tile, deep, z0 + tile, 0, 0, -tile, 0, -deep, 0, 1, 0);
      push(kQuadFree, kMatOpening, x0 + tile - 0.02, deep - 1.1, z0 + tile - 0.25, 0, 0, -(tile - 0.5), 0, 1.5, 0, 0, 0);
    }
  }

  std::vector<std::uint8_t>& walk = out.walk;
  walk.assign(at(FN), 0);
  for (int q = 0; q < FN; ++q) {
    const int f = S.floor[at(cell_of(q % fw, q / fw))];
    walk[at(q)] = (fine[at(q)] == kFineFloor && f != kStairsUp) || f == kFloorBridge ? 1 : 0;
  }
  for (const DressedProp& p : S.props) {
    if (!p.block) continue;
    const double r = p.id == "sarcophagus" ? 0.7 : p.id == "table" ? 0.6 : p.id == "throne" ? 0.9 : p.id == "bookshelf" || p.id == "weapon-rack" ? 0.35 : 0.3;
    for (double fz = std::floor((p.z - r) / fs); fz <= std::floor((p.z + r) / fs); fz += 1)
      for (double fx = std::floor((p.x - r) / fs); fx <= std::floor((p.x + r) / fs); fx += 1) {
        if (fx < 0 || fz < 0 || fx >= fw || fz >= fd) continue;
        if (dhypot((fx + 0.5) * fs - p.x, (fz + 0.5) * fs - p.z) <= r + fs * 0.35) walk[static_cast<std::size_t>(fz * fw + fx)] = 0;
      }
  }
  for (std::size_t li = 0; li < S.lights.size(); ++li) {
    const DressedLight& L = S.lights[li];
    if (!L.flame) continue;
    const int kind = L.kind == "torch" ? 0 : L.kind == "brazier" ? 1 : L.kind == "candle" ? 2 : L.kind == "sconce" ? 3 : 0;
    out.flames.push_back({L.x, L.y, L.z, kind, L.kind == "brazier" ? 1 : L.kind == "candle" ? 0.28 : L.kind == "sconce" ? 0.7 : 0.62, L.seed, static_cast<int>(li)});
  }
  out.w = w;
  out.d = d;
  out.tile = tile;
  out.fw = fw;
  out.fd = fd;
  out.count = static_cast<int>(data.size()) / QUAD_FLOATS;
  out.abyss = abyss;
  out.stats.set("quads", out.count);
  out.stats.set("floors", floors);
  out.stats.set("columns", columns);
  out.stats.set("pillars", static_cast<int>(S.pillars.size()));
  out.stats.set("doors", static_cast<int>(out.doors.size()));
  out.stats.set("flames", static_cast<int>(out.flames.size()));
  return out;
}

std::shared_ptr<const DungeonScene> shared_scene(const DungeonDressing& S, bool all_faces) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const DungeonScene>> kept;
  const std::string key = json::canonical(to_json(S)) + (all_faces ? "|all" : "|near");
  const std::lock_guard<std::mutex> guard(lock);
  std::weak_ptr<const DungeonScene>& slot = kept[key];
  if (std::shared_ptr<const DungeonScene> have = slot.lock()) return have;
  auto made = std::make_shared<const DungeonScene>(build_dungeon_scene(S, all_faces));
  slot = made;
  return made;
}

bool walkable_at(const DungeonScene& s, double x, double z) {
  const double fs = s.tile / SUB;
  const double fx = std::floor(x / fs), fz = std::floor(z / fs);
  return fx >= 0 && fz >= 0 && fx < s.fw && fz < s.fd && s.walk[static_cast<std::size_t>(fz * s.fw + fx)] == 1;
}

std::vector<float> scene_part(const DungeonScene& s, int part) {
  std::vector<float> out;
  for (std::size_t q = 0; q < s.part.size(); ++q)
    if (s.part[q] == part) out.insert(out.end(), s.quads.begin() + static_cast<std::ptrdiff_t>(q * QUAD_FLOATS), s.quads.begin() + static_cast<std::ptrdiff_t>((q + 1) * QUAD_FLOATS));
  return out;
}

namespace {

template <class T>
std::string text_of(const std::vector<T>& list) {
  std::vector<std::uint8_t> bytes(list.size() * sizeof(T));
  if (!list.empty()) std::memcpy(bytes.data(), list.data(), bytes.size());
  return to_base64(bytes);
}
template <class T>
std::vector<T> list_of(const Value& v) {
  const std::vector<std::uint8_t> bytes = from_base64(v.as_string());
  std::vector<T> out(bytes.size() / sizeof(T));
  if (!out.empty()) std::memcpy(out.data(), bytes.data(), bytes.size());
  return out;
}

}  // namespace

Value to_json(const DungeonScene& s) {
  json::Array flames, doors;
  for (const SceneFlame& f : s.flames) {
    Value v(json::Object{});
    v.set("x", f.x);
    v.set("y", f.y);
    v.set("z", f.z);
    v.set("kind", f.kind);
    v.set("size", f.size);
    v.set("seed", f.seed);
    v.set("light", f.light);
    flames.push_back(std::move(v));
  }
  for (const SceneDoor& d : s.doors) {
    Value v(json::Object{});
    v.set("index", d.index);
    v.set("x0", d.x0);
    v.set("z0", d.z0);
    v.set("axis", d.axis);
    v.set("locked", d.locked);
    v.set("at", d.at);
    v.set("front", d.front);
    doors.push_back(std::move(v));
  }
  Value v(json::Object{});
  v.set("w", s.w);
  v.set("d", s.d);
  v.set("tile", s.tile);
  v.set("fw", s.fw);
  v.set("fd", s.fd);
  v.set("fine", text_of(s.fine));
  v.set("height", text_of(s.height));
  v.set("walk", text_of(s.walk));
  v.set("quads", text_of(s.quads));
  v.set("part", text_of(s.part));
  v.set("count", s.count);
  v.set("flames", Value(std::move(flames)));
  v.set("doors", Value(std::move(doors)));
  v.set("abyss", s.abyss);
  v.set("stats", s.stats);
  return v;
}

DungeonScene scene_of(const Value& v) {
  const auto int_of = [](const Value& x, std::string_view key) { return static_cast<int>(x[key].as_number()); };
  DungeonScene s;
  s.w = int_of(v, "w");
  s.d = int_of(v, "d");
  s.tile = v["tile"].as_number();
  s.fw = int_of(v, "fw");
  s.fd = int_of(v, "fd");
  s.fine = list_of<std::uint8_t>(v["fine"]);
  s.height = list_of<float>(v["height"]);
  s.walk = list_of<std::uint8_t>(v["walk"]);
  s.quads = list_of<float>(v["quads"]);
  s.part = list_of<std::int32_t>(v["part"]);
  s.count = int_of(v, "count");
  for (const Value& f : v["flames"].as_array()) s.flames.push_back({f["x"].as_number(), f["y"].as_number(), f["z"].as_number(), int_of(f, "kind"), f["size"].as_number(), f["seed"].as_number(), int_of(f, "light")});
  for (const Value& d : v["doors"].as_array()) s.doors.push_back({int_of(d, "index"), d["x0"].as_number(), d["z0"].as_number(), int_of(d, "axis"), d["locked"].as_bool(), d["at"].as_number(), d["front"].as_bool()});
  s.abyss = v["abyss"].as_number();
  s.stats = v["stats"];
  return s;
}

}  // namespace keel::worldgen
