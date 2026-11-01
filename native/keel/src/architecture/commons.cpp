// commons.ts: a block given over whole to a park, or to a lake in a ring of park. Every lot draws its own share of one design.
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel::arch {
namespace {

constexpr double kPath = 0.9;

bool inside(const Rect& r, double u, double v) { return u >= r.x0 && u < r.x1 && v >= r.z0 && v < r.z1; }
std::optional<Rect> meet(const Rect& a, const Rect& b) {
  const Rect r{js::max(a.x0, b.x0), js::min(a.x1, b.x1), js::max(a.z0, b.z0), js::min(a.z1, b.z1)};
  if (r.x1 - r.x0 > 0.05 && r.z1 - r.z0 > 0.05) return r;
  return std::nullopt;
}
Rect grow(const Rect& r, double d) { return {r.x0 - d, r.x1 + d, r.z0 - d, r.z1 + d}; }
double dist(double a, double b) { return std::sqrt(a * a + b * b); }
double away(const Rect& r, double u, double v) { return dist(js::max(r.x0 - u, 0, u - r.x1), js::max(r.z0 - v, 0, v - r.z1)); }

struct Paths {
  Rect loop;
  std::vector<Rect> segs;
};
Paths paths(const CommonsBlock& c) {
  const Rect R = c.rect, loop = c.water ? grow(*c.water, 3.2) : grow(R, -3.5);
  std::vector<Rect> segs{{loop.x0 - kPath, loop.x1 + kPath, loop.z0 - kPath, loop.z0 + kPath}, {loop.x0 - kPath, loop.x1 + kPath, loop.z1 - kPath, loop.z1 + kPath}, {loop.x0 - kPath, loop.x0 + kPath, loop.z0, loop.z1}, {loop.x1 - kPath, loop.x1 + kPath, loop.z0, loop.z1}};
  if (!c.water) {
    segs.push_back({R.x0, R.x1, -kPath, kPath});
    segs.push_back({-kPath, kPath, R.z0, R.z1});
  } else {
    segs.push_back({-kPath, kPath, R.z0, loop.z0});
    segs.push_back({-kPath, kPath, loop.z1, R.z1});
    segs.push_back({R.x0, loop.x0, -kPath, kPath});
    segs.push_back({loop.x1, R.x1, -kPath, kPath});
  }
  return {loop, std::move(segs)};
}

std::vector<Point2> round_box(const Rect& r, double step) {
  std::vector<Point2> out;
  const double w = r.x1 - r.x0, d = r.z1 - r.z0, len = 2 * (w + d);
  for (double t = step / 2; t < len; t += step) {
    if (t < w) out.push_back({r.x0 + t, r.z0});
    else if (t < w + d) out.push_back({r.x1, r.z0 + t - w});
    else if (t < 2 * w + d) out.push_back({r.x1 - (t - w - d), r.z1});
    else out.push_back({r.x0, r.z1 - (t - 2 * w - d)});
  }
  return out;
}

}  // namespace

void commons(Build& b) {
  if (!b.commons) return;
  const CommonsSite site = *b.commons;
  const CommonsBlock& c = *site.info;
  const Draws D = c.D;
  const Rect own = c.lots.at(b.key), ext = meet(grow(own, 1.2), c.rect).value_or(own);
  const auto fx = [&](double u) { return u - site.u; };
  const auto fz = [&](double v) { return v - site.v; };
  const auto box = [&](const Rect& r, int lod, double y, double h, AnySlot slot) { add_box(b, lod, fx((r.x0 + r.x1) / 2), y, fz((r.z0 + r.z1) / 2), (r.x1 - r.x0) / 2, h, (r.z1 - r.z0) / 2, slot); };
  const auto prop = [&](PropKind kind, double u, double v, double r, bool breaks) {
    if (r <= 0) return;
    const auto w = to_world(b, fx(u), 0, fz(v));
    b.out.props.push_back({std::nullopt, kind, w[0], w[2], r, breaks});
  };
  box(ext, 2, 0.04, 0.04, S::grass);
  const std::optional<Rect>& W = c.water;
  const double level = site.level;
  const std::optional<Rect> wet = W ? meet(ext, *W) : std::nullopt;
  const std::size_t lake_from = b.solids.size();
  const double floor_y = js::min(level - 0.3, site.floor.value_or(-0.2)) - 0.1;
  if (wet && W) {
    box(*wet, 2, (level + floor_y) / 2, (level - floor_y) / 2, S::water);
    b.out.masses.push_back(thing({fx((wet->x0 + wet->x1) / 2), fz((wet->z0 + wet->z1) / 2), (wet->x1 - wet->x0) / 2, (wet->z1 - wet->z0) / 2, 0, level, S::concreteDark}));
    const auto w = to_world(b, fx((wet->x0 + wet->x1) / 2), level, fz((wet->z0 + wet->z1) / 2));
    b.out.water.push_back({Obb{w[0], w[2], (wet->x1 - wet->x0) / 2, (wet->z1 - wet->z0) / 2, b.frame.yaw}, w[1]});
    const Rect edge = grow(*W, 0.5);
    const std::array<Rect, 4> edges{{{edge.x0, edge.x1, edge.z0, W->z0}, {edge.x0, edge.x1, W->z1, edge.z1}, {edge.x0, W->x0, W->z0, W->z1}, {W->x1, edge.x1, W->z0, W->z1}}};
    for (const Rect& e : edges) {
      if (const auto r = meet(e, ext)) box(*r, 1, (level + 0.12 + floor_y) / 2, (level + 0.12 - floor_y) / 2, S::plinth);
    }
    keep_level(b, lake_from);
  }
  const Paths P = paths(c);
  const Rect& loop = P.loop;
  const std::vector<Rect>& segs = P.segs;
  ground_cover(b, {fx((own.x0 + own.x1) / 2), fz((own.z0 + own.z1) / 2), (own.x1 - own.x0) / 2, (own.z1 - own.z0) / 2}, [&](double x, double z, double r) {
    const double u = x + site.u, v = z + site.v;
    for (const Rect& path : segs) {
      if (!(away(path, u, v) > r)) return false;
    }
    if (W && !(away(*W, u, v) > r + 1)) return false;
    for (const Feature& f : c.features) {
      if (!(dist(f.u - u, f.v - v) > f.r + r)) return false;
    }
    return true;
  });

  for (std::size_t i = 0; i < segs.size(); ++i) {
    const Rect& segment = segs[i];
    if (const auto r = meet(segment, ext)) box(*r, 2, .09, .02, W ? S::paving : S::gravel);
    const auto own_path = meet(segment, own);
    if (!own_path) continue;
    const bool horizontal = segment.x1 - segment.x0 > segment.z1 - segment.z0;
    std::vector<Point2> points;
    if (horizontal) points = {{own_path->x0, (segment.z0 + segment.z1) / 2}, {own_path->x1, (segment.z0 + segment.z1) / 2}};
    else points = {{(segment.x0 + segment.x1) / 2, own_path->z0}, {(segment.x0 + segment.x1) / 2, own_path->z1}};
    if (dhypot(points[1][0] - points[0][0], points[1][1] - points[0][1]) < 4) continue;
    bool blocked = false;
    for (const Feature& f : c.features) {
      bool on = false;
      for (const Point2& q : points) on = on || dhypot(q[0] - f.u, q[1] - f.v) < f.r + .6;
      blocked = blocked || on || (horizontal && std::fabs((segment.z0 + segment.z1) / 2 - f.v) < f.r + .6 && f.u > own_path->x0 && f.u < own_path->x1) ||
                (!horizontal && std::fabs((segment.x0 + segment.x1) / 2 - f.u) < f.r + .6 && f.v > own_path->z0 && f.v < own_path->z1);
    }
    if (blocked) continue;
    for (Point2& q : points) {
      const auto p = to_world(b, fx(q[0]), .11, fz(q[1]));
      q = {p[0], p[2]};
    }
    b.out.walks.push_back({b.key + ":commons:" + std::to_string(i), kPath * 2, 2.4, std::move(points)});
  }

  for (const Feature& f : c.features) {
    if (f.lot != b.key) continue;
    const double x = fx(f.u), z = fz(f.v);
    if (f.kind == FeatureKind::pond || f.kind == FeatureKind::fountain) {
      Placer sub = sub_placer(b, x, z);
      prop(PropKind::art, f.u, f.v, art(sub, f.kind == FeatureKind::pond ? ArtKind::pond : ArtKind::fountain), false);
    } else if (f.kind == FeatureKind::playground) {
      box({f.u - f.r, f.u + f.r, f.v - f.r, f.v + f.r}, 1, 0.1, 0.03, S::gravel);
      for (double sx : {-1.0, 1.0}) add_box(b, 0, x - 2 + sx * 1.6, 1.2, z - 2, 0.06, 1.2, 0.06, S::frame);
      add_box(b, 0, x - 2, 2.4, z - 2, 1.7, 0.06, 0.06, S::frame);
      add_box(b, 0, x + 2, 1, z + 1.5, 0.5, 1, 1.4, S::artNeon, {.wedge = true, .lo = 0.05});
      add_box(b, 0, x + 2, 1.1, z - 2, 1, 1.1, 1, S::frame);
    } else {
      add_box(b, 1, x, 0.35, z, f.r * 0.8, 0.35, f.r * 0.8, S::plinth);
      add_box(b, 1, x, 0.35, z, f.r * 0.8, 0.35, f.r * 0.8, S::plinth, {.turn = kPi / 4});
      for (const auto& q : std::array<std::array<double, 2>, 4>{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}}) add_capsule(b, 1, {x + q[0] * f.r * 0.6, 0.7, z + q[1] * f.r * 0.6}, {x + q[0] * f.r * 0.6, 3.3, z + q[1] * f.r * 0.6}, 0.12, S::frame);
      for (double side : {1.0, -1.0}) add_box(b, 1, x, 4.1, z + (side * f.r * 0.45), f.r * 0.9, 0.8, f.r * 0.45, S::roof, {.wedge = true, .turn = side > 0 ? 0 : kPi});
      add_box(b, 0, x, 3.2, z, 0.3, 0.1, 0.3, S::lampWarm);
      const auto w = to_world(b, x, 0, z);
      b.out.lights.push_back({w[0], w[2], 8});
    }
  }
  const std::size_t pier_from = b.solids.size();
  if (c.pier && W && c.pier->lot == b.key) {
    const Pier& p = *c.pier;
    const double ex = p.u + p.du * p.len, ez = p.v + p.dv * p.len, x = fx((p.u + ex) / 2), z = fz((p.v + ez) / 2);
    const double hw = p.du != 0 ? p.len / 2 + 0.5 : 0.8, hd = p.dv != 0 ? p.len / 2 + 0.5 : 0.8, deck = level + 0.35;
    add_box(b, 1, x, deck, z, hw, 0.1, hd, S::wood);
    for (double t = 0; t <= p.len; t += 3) {
      for (double s : {-0.75, 0.75}) add_box(b, 0, fx(p.u + p.du * t + (p.dv != 0 ? s : 0)), deck / 2 - 0.1, fz(p.v + p.dv * t + (p.du != 0 ? s : 0)), 0.08, deck / 2 + 0.1, 0.08, S::wood);
    }
    {
      Placer sub = sub_placer(b, fx(ex), fz(ez));
      const Lamp end = lamp(sub, kLantern);
      b.out.lights.insert(b.out.lights.end(), end.lights.begin(), end.lights.end());
    }
    const double bu = p.u - p.du * 1 + p.dv * 4.5, bv = p.v - p.dv * 1 + p.du * 4.5, bx = fx(bu), bz = fz(bv);
    b.out.masses.push_back({bx, bz, 2.6, 2.6, 0, 3.4, S::timber});
    add_box(b, 2, bx, 1.7, bz, 2.6, 1.7, 2.6, S::timber);
    for (double side : {1.0, -1.0}) add_box(b, 1, bx, 4.1, bz + side * 1.4, 2.9, 0.7, 1.4, S::roof, {.wedge = true, .turn = side > 0 ? 0 : kPi});
    const double boats = 1 + std::floor(D.u("boats") * 3);
    for (double k = 0; k < boats; k += 1) {
      const double u = W->x0 + 3 + (W->x1 - W->x0 - 6) * D.u("boatU", k), v = W->z0 + 3 + (W->z1 - W->z0 - 6) * D.u("boatV", k);
      add_box(b, 0, fx(u), level + 0.2, fz(v), 0.7, 0.2, 1.7, S::wood, {.wedge = true, .lo = 0.4, .turn = D.flat("boatTurn", k) * 3});
    }
    keep_level(b, pier_from);
  }
  const std::vector<Point2> ring = round_box(loop, 21);
  for (std::size_t n = 0; n < ring.size(); ++n) {
    const double u = ring[n][0], v = ring[n][1];
    const double out = u <= loop.x0 + 0.01 ? -1 : u >= loop.x1 - 0.01 ? 1 : 0, out_z = v <= loop.z0 + 0.01 ? -1 : v >= loop.z1 - 0.01 ? 1 : 0;
    const double lu = u + out * 1.5, lv = v + out_z * 1.5;
    if (inside(own, lu, lv)) {
      Placer sub = sub_placer(b, fx(lu), fz(lv));
      const Lamp l = lamp(sub, kLantern);
      b.out.lights.insert(b.out.lights.end(), l.lights.begin(), l.lights.end());
    }
    const double su = u - out * 1.6 + (out_z != 0 ? 7 : 0), sv = v - out_z * 1.6 + (out != 0 ? 7 : 0);
    if (n % 2 == 0 && inside(own, su, sv) && !(W && inside(grow(*W, 0.5), su, sv))) {
      const double turn = out != 0 ? (out > 0 ? -kPi / 2 : kPi / 2) : out_z > 0 ? kPi : 0;
      Placer sub = sub_placer(b, fx(su), fz(sv), W ? turn + kPi : turn);
      bench(sub);
    }
  }
  const Rect R = c.rect;
  for (double i = 0; R.x0 + 4 + 8 * i < R.x1; i += 1) {
    for (double j = 0; R.z0 + 4 + 8 * j < R.z1; j += 1) {
      const double u = R.x0 + 4 + 8 * i + D.flat("treeU", i, j) * 2.5, v = R.z0 + 4 + 8 * j + D.flat("treeV", i, j) * 2.5;
      if (!inside(own, u, v)) continue;
      if (D.u("tree", i, j) > (D.u("grove", std::floor(i / 4), std::floor(j / 4)) < 0.55 ? 0.75 : 0.2)) continue;
      const double r = D.u("treeKind", i, j), size = 0.8 + 0.4 * D.u("treeS", i, j);
      const PlantKind kind = r < 0.3 ? PlantKind::conifer : r < 0.9 ? PlantKind::tree : PlantKind::bush;
      const double crown_r = (kind == PlantKind::tree ? 3.5 : kind == PlantKind::conifer ? 2.6 : 1.4) * size;
      if (u - R.x0 < crown_r + 0.5 || R.x1 - u < crown_r + 0.5 || v - R.z0 < crown_r + 0.5 || R.z1 - v < crown_r + 0.5) continue;
      bool skip = false;
      for (const Rect& s : segs) skip = skip || away(s, u, v) < 1.8;
      if (W && away(*W, u, v) < crown_r + 0.5) skip = true;
      for (const Feature& f : c.features) skip = skip || dist(f.u - u, f.v - v) < f.r + crown_r;
      if (skip) continue;
      if (c.pier && dist(c.pier->u - u, c.pier->v - v) < 9) continue;
      tree(b, fx(u), fz(v), size, kind);
    }
  }
  int activity = 0;
  const double key_len = static_cast<double>(b.key.size());
  for (int attempt = 0; attempt < 16 && activity < 2; attempt++) {
    const double u = own.x0 + 3 + (own.x1 - own.x0 - 6) * D.u("activityU", attempt, key_len), v = own.z0 + 3 + (own.z1 - own.z0 - 6) * D.u("activityV", attempt, key_len);
    if (own.x1 - own.x0 < 8 || own.z1 - own.z0 < 8) continue;
    bool skip = false;
    for (const Rect& path : segs) skip = skip || away(path, u, v) < 2;
    if (W && away(*W, u, v) < 2.5) skip = true;
    for (const Feature& f : c.features) skip = skip || dist(f.u - u, f.v - v) < f.r + 2;
    if (c.pier && dist(c.pier->u - u, c.pier->v - v) < 9) skip = true;
    if (skip) continue;
    if (park_activity(b, fx(u), fz(v), activity)) activity++;
  }
  if (b.out.lights.empty() && b.plants.empty() && b.out.props.empty()) {
    const double u = (own.x0 + own.x1) / 2, v = (own.z0 + own.z1) / 2;
    if (W && inside(*W, u, v)) {
      add_capsule(b, 1, {fx(u), level, fz(v)}, {fx(u), level + 4, fz(v)}, 0.25, S::jet);
      const auto w = to_world(b, fx(u), 0, fz(v));
      b.out.lights.push_back({w[0], w[2], 6});
    } else {
      Placer sub = sub_placer(b, fx(u), fz(v));
      const Lamp l = lamp(sub, kLantern);
      b.out.lights.insert(b.out.lights.end(), l.lights.begin(), l.lights.end());
    }
  }
}

}  // namespace keel::arch
