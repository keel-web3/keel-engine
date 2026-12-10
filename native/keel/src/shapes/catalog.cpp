// packages/shapes/src/catalog.ts: every primitive shape, once, in the same order. A shape's parameters are read by their
// place in its specs (named beside each), so a distance never looks a name up.
#include <algorithm>
#include <stdexcept>

#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {
namespace {

using js::PI;

ParamSpec m(std::string key, std::string label, double def, double min = 0.001, double max = 100) { return {std::move(key), std::move(label), min, max, def, 0, Unit::m}; }
ParamSpec count(std::string key, std::string label, double def, double min, double max) { return {std::move(key), std::move(label), min, max, def, 1, Unit::count}; }
ParamSpec ratio(std::string key, std::string label, double def, double min = 0, double max = 1) { return {std::move(key), std::move(label), min, max, def, 0, Unit::ratio}; }

template <typename F>
Mesh built(F fill) {
  MeshBuilder b;
  fill(b);
  return b.done();
}
/** Moves every vertex by dy. */
void lift(MeshBuilder& b, double dy) {
  for (std::size_t k = 1; k < b.p.size(); k += 3) b.p[k] += dy;
}
/** Stands a mesh built as an xz polygon extruded along y on its side: the polygon in xy, the depth along z. */
void stand_up(MeshBuilder& b) {
  for (std::vector<double>* arr : {&b.p, &b.n}) {
    for (std::size_t k = 0; k < arr->size(); k += 3) {
      const double y = (*arr)[k + 1], z = (*arr)[k + 2];
      (*arr)[k + 1] = -z;
      (*arr)[k + 2] = y;
    }
  }
}
Profile round_cone_profile(double r0, double r1, double h, int steps) {
  const double phi = js::asin(js::max(-1, js::min(1, (r0 - r1) / js::max(h, 1e-9))));
  Profile low = arc(0, -h / 2, r0, -PI / 2, phi, steps);
  const Profile high = arc(0, h / 2, r1, phi, PI / 2, steps);
  low.insert(low.end(), high.begin() + 1, high.end());
  return low;
}
std::vector<V2> centred(std::vector<V2> poly) {
  double x0 = js::INF, x1 = -js::INF, y0 = js::INF, y1 = -js::INF;
  for (const V2& q : poly) {
    x0 = js::min(x0, q[0]);
    x1 = js::max(x1, q[0]);
    y0 = js::min(y0, q[1]);
    y1 = js::max(y1, q[1]);
  }
  const double mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
  for (V2& q : poly) q = {q[0] - mx, q[1] - my};
  return poly;
}
V3 outline_half(const std::vector<V2>& poly, double h) {
  double x = -js::INF, z = -js::INF;
  for (const V2& q : poly) {
    x = js::max(x, js::abs(q[0]));
    z = js::max(z, js::abs(q[1]));
  }
  return {x, h, z};
}
std::vector<V2> regular(double n, double r, double start = PI / 2) {
  std::vector<V2> out;
  for (int k = 0; k < n; k += 1) out.push_back({r * js::cos(start + (k * 2 * PI) / n), r * js::sin(start + (k * 2 * PI) / n)});
  return centred(std::move(out));
}
std::vector<V2> star_outline(double points, double outer, double inner) {
  std::vector<V2> out;
  for (int k = 0; k < points * 2; k += 1) {
    const double a = PI / 2 + (k * PI) / points, r = k % 2 == 0 ? outer : inner;
    out.push_back({r * js::cos(a), r * js::sin(a)});
  }
  return centred(std::move(out));
}
std::vector<V2> gear_outline(double teeth, double radius, double depth) {
  std::vector<V2> out;
  const double pitch = (2 * PI) / teeth, root = radius - depth;
  const auto at = [](double a, double r) -> V2 { return {r * js::cos(a), r * js::sin(a)}; };
  for (int i = 0; i < teeth; i += 1) {
    const double t = i * pitch;
    out.push_back(at(t - 0.3 * pitch, root));
    out.push_back(at(t - 0.15 * pitch, radius));
    out.push_back(at(t + 0.15 * pitch, radius));
    out.push_back(at(t + 0.3 * pitch, root));
    out.push_back(at(t + 0.5 * pitch, root));
  }
  return centred(std::move(out));
}
// A boolean or voxel pass samples the same polygon at thousands of points.
Field polygon_field(std::vector<V2> points, double half_height) {
  return [points = std::move(points), half_height](double x, double y, double z) {
    return sd::extrusion(sd::polygon(x, -z, points), y, half_height);
  };
}
std::vector<V2> arch_outline(double w, double h, double opening, double crown, int steps) {
  const double bottom = -h / 2, spring = js::max(0, h - crown - opening / 2), half = opening / 2;
  std::vector<V2> out = {{-w / 2, bottom}, {-half, bottom}};
  for (int s = 0; s <= steps; s += 1) {
    const double a = PI - (PI * s) / steps;
    out.push_back({half * js::cos(a), bottom + spring + half * js::sin(a)});
  }
  out.insert(out.end(), {{half, bottom}, {w / 2, bottom}, {w / 2, h / 2}, {-w / 2, h / 2}});
  return out;
}
// width, height, depth, opening, crown
double arch_sdf(const Params& p, double x, double y) {
  const double w = p[0], h = p[1], o = p[3], bottom = -h / 2;
  const double spring = js::max(0, h - p[4] - o / 2);
  const double outer = sd::polygon(x, y, {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}});
  const double shaft = sd::polygon(x, y, {{-o / 2, bottom - 1}, {o / 2, bottom - 1}, {o / 2, bottom + spring}, {-o / 2, bottom + spring}});
  const double crown_hole = js::hypot(x, y - bottom - spring) - o / 2;
  return sd::cut(outer, js::min(shaft, crown_hole));
}
double sp(double v, double e) { return js::sign(v) * js::pow(js::abs(v), e); }
// radius, tube, pitch, turns
std::vector<CurvePoint> helix_curve(const Params& p, int sides) {
  const double R = p[0], pitch = p[2], turns = p[3];
  const double n = js::max(8, js::ceil(sides * turns));
  std::vector<CurvePoint> out;
  for (int i = 0; i <= n; i += 1) {
    const double t = -turns / 2 + (turns * i) / n, a = t * 2 * PI, c = js::cos(a), s = js::sin(a);
    const V3 T = {-2 * PI * R * s, pitch, 2 * PI * R * c};
    const double tl = js::hypot(T[0], T[1], T[2]);
    const V3 t3 = {T[0] / tl, T[1] / tl, T[2] / tl}, N = {c, 0, s};
    const V3 B = {t3[1] * N[2] - t3[2] * N[1], t3[2] * N[0] - t3[0] * N[2], t3[0] * N[1] - t3[1] * N[0]};
    out.push_back({{R * c, t * pitch, R * s}, N, B});
  }
  return out;
}

std::vector<ShapeDef> make_catalog() {
  std::vector<ShapeDef> out;
  const auto add = [&](ShapeDef def) { out.push_back(std::move(def)); };

  // radius
  add({"sphere", "Sphere", "round", "exact", {m("radius", "Radius", 0.5)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[0], p[0]}; },
       [](const Params& p, double x, double y, double z) { return sd::sphere(x, y, z, p[0]); },
       [](const Params& p, Detail d) { return built([&](MeshBuilder& b) { revolve(b, {arc(0, 0, p[0], -PI / 2, PI / 2, sides_part(d, 2))}, sides_at(d)); }); },
       [](const Params& p) { Solid s; s.kind = Solid::Kind::capsule; s.r = p[0]; return std::vector<Solid>{s}; }});
  // rx, ry, rz
  add({"ellipsoid", "Ellipsoid", "round", "estimate", {m("rx", "Radius across", 0.5), m("ry", "Radius up", 0.35), m("rz", "Radius deep", 0.4)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[1], p[2]}; },
       [](const Params& p, double x, double y, double z) { return sd::ellipsoid(x, y, z, p[0], p[1], p[2]); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double rx = p[0], ry = p[1], rz = p[2];
           parametric(b, [&](double lat, double lon) -> SurfacePoint {
             const V3 q = {rx * js::cos(lat) * js::cos(lon), ry * js::sin(lat), rz * js::cos(lat) * js::sin(lon)};
             return {q, {q[0] / (rx * rx), q[1] / (ry * ry), q[2] / (rz * rz)}};
           }, sides_part(d, 2), sides_at(d));
         });
       },
       nullptr});
  // width, height, depth
  add({"box", "Box", "box", "exact", {m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1)}, nullptr,
       [](const Params& p) -> V3 { return {p[0] / 2, p[1] / 2, p[2] / 2}; },
       [](const Params& p, double x, double y, double z) { return sd::box(x, y, z, p[0] / 2, p[1] / 2, p[2] / 2); },
       [](const Params& p, Detail) { return built([&](MeshBuilder& b) { rounded_box(b, p[0] / 2, p[1] / 2, p[2] / 2, 0, 1); }); },
       [](const Params& p) { Solid s; s.kind = Solid::Kind::box; s.h = {p[0] / 2, p[1] / 2, p[2] / 2}; return std::vector<Solid>{s}; }});
  // width, height, depth, round
  add({"rounded-box", "Rounded box", "box", "exact", {m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1), m("round", "Rounding", 0.1, 0)},
       [](Params& p) { p[3] = js::min({p[3], p[0] / 2, p[1] / 2, p[2] / 2}); },
       [](const Params& p) -> V3 { return {p[0] / 2, p[1] / 2, p[2] / 2}; },
       [](const Params& p, double x, double y, double z) { return sd::box(x, y, z, p[0] / 2, p[1] / 2, p[2] / 2, p[3]); },
       [](const Params& p, Detail d) { return built([&](MeshBuilder& b) { rounded_box(b, p[0] / 2, p[1] / 2, p[2] / 2, p[3], sides_part(d, 4) + 1); }); },
       nullptr});
  // radius, height
  add({"cylinder", "Cylinder", "round", "exact", {m("radius", "Radius", 0.5), m("height", "Height", 1)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[1] / 2, p[0]}; },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(js::hypot(x, z) - p[0], y, p[1] / 2); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r = p[0], h = p[1] / 2;
           revolve(b, {line({0, -h}, {r, -h}), line({r, -h}, {r, h}), line({r, h}, {0, h})}, sides_at(d));
         });
       },
       nullptr});
  // radius, height
  add({"cone", "Cone", "round", "exact", {m("radius", "Radius", 0.5), m("height", "Height", 1)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[1] / 2, p[0]}; },
       [](const Params& p, double x, double y, double z) { return sd::frustum(x, y, z, p[1] / 2, p[0], 0); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r = p[0], h = p[1] / 2;
           revolve(b, {line({0, -h}, {r, -h}), line({r, -h}, {0, h}, sides_part(d, 8))}, sides_at(d));
         });
       },
       nullptr});
  // bottom, top, height
  add({"frustum", "Frustum", "round", "exact", {m("bottom", "Bottom radius", 0.5, 0), m("top", "Top radius", 0.25, 0), m("height", "Height", 1)}, nullptr,
       [](const Params& p) -> V3 { return {js::max(p[0], p[1]), p[2] / 2, js::max(p[0], p[1])}; },
       [](const Params& p, double x, double y, double z) { return sd::frustum(x, y, z, p[2] / 2, p[0], p[1]); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r0 = p[0], r1 = p[1], h = p[2] / 2;
           revolve(b, {line({0, -h}, {r0, -h}), line({r0, -h}, {r1, h}), line({r1, h}, {0, h})}, sides_at(d));
         });
       },
       nullptr});
  // bottom, top, length
  add({"round-cone", "Round cone", "round", "exact", {m("bottom", "Bottom radius", 0.4), m("top", "Top radius", 0.2), m("length", "Length between ends", 1)},
       [](Params& p) { p[2] = js::max(p[2], js::abs(p[0] - p[1]) + 1e-3); },
       [](const Params& p) -> V3 {
         const double r = js::max(p[0], p[1]);
         return {r, (p[2] + p[0] + p[1]) / 2, r};
       },
       [](const Params& p, double x, double y, double z) { return sd::round_cone(x, y + (p[1] - p[0]) / 2, z, p[0], p[1], p[2]); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           revolve(b, {round_cone_profile(p[0], p[1], p[2], sides_part(d, 4))}, sides_at(d));
           lift(b, -(p[1] - p[0]) / 2);
         });
       },
       nullptr});
  // radius, length
  add({"capsule", "Capsule", "round", "exact", {m("radius", "Radius", 0.25), m("length", "Straight length", 0.5, 0)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[1] / 2 + p[0], p[0]}; },
       [](const Params& p, double x, double y, double z) { return sd::capsule(x, y, z, p[0], p[1] / 2); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r = p[0], h = p[1] / 2;
           const int q = sides_part(d, 4);
           Profile seg = arc(0, -h, r, -PI / 2, 0, q);
           const Profile top = arc(0, h, r, 0, PI / 2, q);
           seg.insert(seg.end(), top.begin(), top.end());
           revolve(b, {seg}, sides_at(d));
         });
       },
       [](const Params& p) {
         Solid s;
         s.kind = Solid::Kind::capsule;
         s.a = {0, -p[1] / 2, 0};
         s.b = {0, p[1] / 2, 0};
         s.r = p[0];
         return std::vector<Solid>{s};
       }});
  // radius
  add({"dome", "Dome", "round", "exact", {m("radius", "Radius", 0.5)}, nullptr,
       [](const Params& p) -> V3 { return {p[0], p[0] / 2, p[0]}; },
       [](const Params& p, double x, double y, double z) {
         const double r = p[0], yy = y + r / 2;
         // (A half ball: outside its base disc the distance is to the disc's rim, not the plane.)
         if (yy >= 0) return js::max(sd::sphere(x, yy, z, r), -yy);
         const double q = js::hypot(x, z);
         return q <= r ? -yy : js::hypot(q - r, yy);
       },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r = p[0];
           revolve(b, {line({0, -r / 2}, {r, -r / 2}), arc(0, -r / 2, r, 0, PI / 2, sides_part(d, 4))}, sides_at(d));
         });
       },
       nullptr});
  // radius, tube
  add({"torus", "Torus", "ring", "exact", {m("radius", "Ring radius", 0.4), m("tube", "Tube radius", 0.12)},
       [](Params& p) { p[1] = js::min(p[1], p[0] * 0.999); },
       [](const Params& p) -> V3 { return {p[0] + p[1], p[1], p[0] + p[1]}; },
       [](const Params& p, double x, double y, double z) { return sd::torus(x, y, z, p[0], p[1]); },
       [](const Params& p, Detail d) { return built([&](MeshBuilder& b) { revolve(b, {arc(p[0], 0, p[1], -PI / 2, (3 * PI) / 2, sides_part(d, 2))}, sides_at(d)); }); },
       nullptr});
  // radius, wall, height
  add({"tube", "Tube", "ring", "exact", {m("radius", "Radius", 0.5), m("wall", "Wall", 0.1), m("height", "Height", 1)},
       [](Params& p) { p[1] = js::min(p[1], p[0] * 0.999); },
       [](const Params& p) -> V3 { return {p[0], p[2] / 2, p[0]}; },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(js::abs(js::hypot(x, z) - (p[0] - p[1] / 2)) - p[1] / 2, y, p[2] / 2); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double r = p[0], ri = r - p[1], h = p[2] / 2;
           revolve(b, {line({ri, -h}, {r, -h}), line({r, -h}, {r, h}), line({r, h}, {ri, h}), line({ri, h}, {ri, -h})}, sides_at(d));
         });
       },
       nullptr});
  // width, depth, height
  add({"pyramid", "Pyramid", "prism", "bound", {m("width", "Width", 1), m("depth", "Depth", 1), m("height", "Height", 1)}, nullptr,
       [](const Params& p) -> V3 { return {p[0] / 2, p[2] / 2, p[1] / 2}; },
       [](const Params& p, double x, double y, double z) {
         const double w = p[0] / 2, d = p[1] / 2, h = p[2];
         const double lx = js::hypot(h, w), lz = js::hypot(h, d), yy = y + h / 2;
         return js::max({-yy, (h * js::abs(x) + w * yy - w * h) / lx, (h * js::abs(z) + d * yy - d * h) / lz});
       },
       [](const Params& p, Detail) {
         return built([&](MeshBuilder& b) {
           const double w = p[0] / 2, d = p[1] / 2;
           extrude(b, {{-w, -d}, {w, -d}, {w, d}, {-w, d}}, p[2] / 2, 0);
         });
       },
       nullptr});
  // width, height, depth, low
  add({"wedge", "Wedge", "box", "exact", {m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1), ratio("low", "Low side (share of height)", 0)}, nullptr,
       [](const Params& p) -> V3 { return {p[0] / 2, p[1] / 2, p[2] / 2}; },
       [](const Params& p, double x, double y, double z) {
         const double w = p[0] / 2, h = p[1] / 2;
         return sd::extrusion(sd::polygon(x, y, {{-w, -h}, {w, -h}, {w, -h + 2 * h * p[3]}, {-w, h}}), z, p[2] / 2);
       },
       [](const Params& p, Detail) {
         return built([&](MeshBuilder& b) {
           const double w = p[0] / 2, h = p[1] / 2;
           const double low = -h + 2 * h * p[3];
           const std::vector<V2> poly = p[3] > 1e-6 ? std::vector<V2>{{-w, -h}, {w, -h}, {w, low}, {-w, h}} : std::vector<V2>{{-w, -h}, {w, -h}, {-w, h}};
           extrude(b, poly, p[2] / 2);
           stand_up(b);
         });
       },
       [](const Params& p) {
         Solid s;
         s.kind = Solid::Kind::wedge;
         s.h = {p[0] / 2, p[1] / 2, p[2] / 2};
         s.low = p[3];
         return std::vector<Solid>{s};
       }});
  // sides, radius, height
  add({"prism", "Prism", "prism", "exact", {count("sides", "Sides", 6, 3, 16), m("radius", "Radius", 0.5), m("height", "Height", 1)}, nullptr,
       [](const Params& p) { return outline_half(regular(p[0], p[1]), p[2] / 2); },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(sd::polygon(x, -z, regular(p[0], p[1])), y, p[2] / 2); },
       [](const Params& p, Detail) { return built([&](MeshBuilder& b) { extrude(b, regular(p[0], p[1]), p[2] / 2); }); },
       nullptr, [](const Params& p) { return polygon_field(regular(p[0], p[1]), p[2] / 2); }});
  // points, outer, inner, height
  add({"star", "Star", "prism", "exact", {count("points", "Points", 5, 3, 16), m("outer", "Outer radius", 0.5), m("inner", "Inner radius", 0.22), m("height", "Thickness", 0.2)},
       [](Params& p) { p[2] = js::min(p[2], p[1] * 0.99); },
       [](const Params& p) { return outline_half(star_outline(p[0], p[1], p[2]), p[3] / 2); },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(sd::polygon(x, -z, star_outline(p[0], p[1], p[2])), y, p[3] / 2); },
       [](const Params& p, Detail) { return built([&](MeshBuilder& b) { extrude(b, star_outline(p[0], p[1], p[2]), p[3] / 2); }); },
       nullptr, [](const Params& p) { return polygon_field(star_outline(p[0], p[1], p[2]), p[3] / 2); }});
  // teeth, radius, tooth, height
  add({"gear", "Gear", "prism", "exact", {count("teeth", "Teeth", 12, 4, 64), m("radius", "Tip radius", 0.5), m("tooth", "Tooth depth", 0.08), m("height", "Thickness", 0.2)},
       [](Params& p) { p[2] = js::min(p[2], p[1] * 0.5); },
       [](const Params& p) { return outline_half(gear_outline(p[0], p[1], p[2]), p[3] / 2); },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(sd::polygon(x, -z, gear_outline(p[0], p[1], p[2])), y, p[3] / 2); },
       [](const Params& p, Detail) { return built([&](MeshBuilder& b) { extrude(b, gear_outline(p[0], p[1], p[2]), p[3] / 2); }); },
       nullptr, [](const Params& p) { return polygon_field(gear_outline(p[0], p[1], p[2]), p[3] / 2); }});
  // width, height, depth, opening, crown
  add({"arch", "Arch", "special", "bound", {m("width", "Width", 1.2), m("height", "Height", 1.5), m("depth", "Depth", 0.3), m("opening", "Opening", 0.7), m("crown", "Crown", 0.15)},
       [](Params& p) {
         p[3] = js::min(p[3], p[0] * 0.95);
         p[4] = js::min(p[4], p[1] - p[3] / 2);
       },
       [](const Params& p) -> V3 { return {p[0] / 2, p[1] / 2, p[2] / 2}; },
       [](const Params& p, double x, double y, double z) { return sd::extrusion(arch_sdf(p, x, y), z, p[2] / 2); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           extrude(b, arch_outline(p[0], p[1], p[3], p[4], sides_part(d, 2)), p[2] / 2);
           stand_up(b);
         });
       },
       nullptr});
  // radius, tube, pitch, turns
  add({"helix", "Helix", "special", "estimate", {m("radius", "Coil radius", 0.4), m("tube", "Wire radius", 0.05), m("pitch", "Rise per turn", 0.3), m("turns", "Turns", 3, 0.25, 64)},
       [](Params& p) { p[1] = js::min({p[1], p[0] * 0.999, p[2] * 0.499}); },
       [](const Params& p) -> V3 { return {p[0] + p[1], (p[3] * p[2]) / 2 + p[1], p[0] + p[1]}; },
       [](const Params& p, double x, double y, double z) { return sd::helix(x, y, z, p[0], p[1], p[2], p[3]); },
       [](const Params& p, Detail d) { return built([&](MeshBuilder& b) { sweep(b, helix_curve(p, sides_at(d)), p[1], std::max(6, sides_part(d, 2))); }); },
       nullptr});
  // rx, ry, rz, e1, e2
  add({"superquadric", "Superquadric", "round", "estimate",
       {m("rx", "Radius across", 0.5), m("ry", "Radius up", 0.5), m("rz", "Radius deep", 0.5), ratio("e1", "Squareness top to bottom", 0.4, 0.1, 2), ratio("e2", "Squareness around", 0.4, 0.1, 2)},
       nullptr,
       [](const Params& p) -> V3 { return {p[0], p[1], p[2]}; },
       [](const Params& p, double x, double y, double z) { return sd::superquadric(x, y, z, p[0], p[1], p[2], p[3], p[4]); },
       [](const Params& p, Detail d) {
         return built([&](MeshBuilder& b) {
           const double rx = p[0], ry = p[1], rz = p[2], e1 = p[3], e2 = p[4];
           parametric(b, [&](double lat, double lon) -> SurfacePoint {
             const double cl = js::cos(lat), sl = js::sin(lat), co = js::cos(lon), so = js::sin(lon);
             return {{rx * sp(cl, e1) * sp(co, e2), ry * sp(sl, e1), rz * sp(cl, e1) * sp(so, e2)},
                     {sp(cl, 2 - e1) * sp(co, 2 - e2) / rx, sp(sl, 2 - e1) / ry, sp(cl, 2 - e1) * sp(so, 2 - e2) / rz}};
           }, sides_at(d), sides_at(d) * 2);
         });
       },
       nullptr});
  return out;
}

}  // namespace

const std::vector<ShapeDef>& catalog() {
  static const std::vector<ShapeDef> shapes = make_catalog();
  return shapes;
}

const ShapeDef& shape(std::string_view id) {
  for (const ShapeDef& def : catalog()) if (def.id == id) return def;
  std::string names;
  for (const ShapeDef& def : catalog()) names += (names.empty() ? "" : ", ") + def.id;
  throw std::range_error("Unknown shape \"" + std::string(id) + "\"; the shapes are " + names);
}

Params shape_params(std::string_view id, const Input& input) {
  const ShapeDef& def = shape(id);
  Params out;
  for (const ParamSpec& spec : def.params) {
    // (A key given twice is the last one, as a JavaScript object keeps it.)
    const double* v = nullptr;
    for (const auto& [key, value] : input) if (key == spec.key) v = &value;
    double n = v && std::isfinite(*v) ? js::min(spec.max, js::max(spec.min, *v)) : spec.def;
    if (spec.step != 0) n = js::round(n / spec.step) * spec.step;
    out.push_back(n);
  }
  if (def.fix) def.fix(out);
  return out;
}

}  // namespace keel::shapes
