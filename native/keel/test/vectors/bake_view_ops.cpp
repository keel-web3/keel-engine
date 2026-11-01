// The ops behind bake's views, culling and detail maths: vectors/tools/bake-view-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_view.hpp"
#include "keel/dmath.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using M = std::array<double, 16>;

std::string sha(const std::vector<double>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))));
}
template <class C>
void add(std::vector<double>& out, const C& c) {
  for (const auto x : c) out.push_back(static_cast<double>(x));
}
int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
V3d v3(Draw& r, double k) {
  const double a = (r() - 0.5) * k, b = (r() - 0.5) * k, c = (r() - 0.5) * k;
  return {a, b, c};
}
Shot shot_of(Draw& r) {
  Shot o;
  if (r() < 0.5) {
    o.center = v3(r, 40);
    o.yaw = r() * 7;
    o.pitch = 0.1 + r() * 1.3;
    o.k = 1 + r() * 40;
    return o;
  }
  o.persp = true;
  o.eye = v3(r, 40);
  if (r() < 0.05) o.target = o.eye;
  else if (r() < 0.1) o.target = {o.eye[0], o.eye[1] - 5, o.eye[2]};
  else o.target = v3(r, 40);
  o.fov = 0.3 + r() * 1.8;
  return o;
}
Projection projection_from(Draw& r) {
  const Shot shot = shot_of(r);
  const int w = 64 + drawn(r, 1000), h = 64 + drawn(r, 800);
  const double far_plane = 30 + r() * 400, pick = r();
  if (pick < 0.3) return projection_of(shot, w, h);
  if (pick < 0.6) return projection_of(shot, w, h, far_plane);
  const double focal = 1 + r() * 20, near_plane = 0.1 + r(), hw = 200 + r() * 300;
  ClipPlanes clip;
  if (pick < 0.9) clip.near_plane = near_plane;
  clip.far_plane = hw;
  return projection_of(shot, w, h, far_plane, pick < 0.8 ? std::optional<double>(focal) : std::nullopt, &clip);
}
M model(Draw& r) {
  const double pick = r(), s0 = 0.2 + r() * 3, a = r() * 7;
  const V3d t = v3(r, 30);
  const double c = dcos(a), n = dsin(a);
  M m{c * s0, 0, -n * s0, 0, 0, s0, 0, 0, n * s0, 0, c * s0, 0, t[0], t[1], t[2], 1};
  if (pick < 0.3) return m;
  if (pick < 0.5) { m[5] = m[5] * (1 + (r() - 0.5) * 1e-6); return m; }
  if (pick < 0.65) { m[0] = -m[0]; m[2] = -m[2]; return m; }
  if (pick < 0.8) { m[4] = m[4] + r() * 0.4; m[9] = m[9] * (1 + r()); return m; }
  for (std::size_t i = 0; i < 16; i += 1) m[i] = i == 15 ? 1 : (i == 3 || i == 7 || i == 11) ? 0 : (r() - 0.5) * 6;
  return m;
}
struct Box { V3d lo, hi; };
Box box(Draw& r) {
  const V3d c = v3(r, 6);
  const double a = r() * 2, b = r() * 2, e = r() * 2;
  return {{c[0] - a, c[1] - b, c[2] - e}, {c[0] + a, c[1] + b, c[2] + e}};
}
void nums(std::vector<double>& out, const Projection& p) {
  add(out, p.origin); add(out, p.right); add(out, p.up); add(out, p.forward); add(out, p.clip);
  out.push_back(p.depth_range);
  out.push_back(p.clip_near.value_or(-1));
  out.push_back(p.clip_far.value_or(-1));
  out.push_back(p.k);
  out.push_back(p.tan_half_fov);
  out.push_back(p.width);
  out.push_back(p.height);
}
std::optional<double> opt(const Value& v, std::string_view k) {
  const Value* x = v.find(k);
  return x ? std::optional<double>(x->as_number()) : std::nullopt;
}
Tokens uniforms(const FilterUniforms& v) {
  Tokens out{u(static_cast<unsigned long long>(v.kind))};
  for (const auto* a : {&v.a, &v.b, &v.c}) for (const double x : *a) out.push_back(d(x));
  return out;
}

}  // namespace

void add_bake_view_ops(Table& t) {
  t["view.pixel"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      PixelViewSpec o;
      o.center = v3(r, 50);
      o.yaw = r() * 7;
      o.pitch = r() < 0.05 ? 0 : r() * 1.5;
      o.pixels_per_metre = 1 + r() * 60;
      o.width = 32 + drawn(r, 900);
      o.height = 32 + drawn(r, 700);
      const PixelView v = pixel_view(o);
      const V3d p = v3(r, 80);
      const double px = r() * o.width, py = r() * o.height, pad = r() * 4;
      add(out, v.right); add(out, v.up); add(out, v.forward); add(out, v.project(p)); add(out, v.ground(px, py)); add(out, v.ground_rect(pad));
      out.push_back(ortho_depth_range(v, r() * 200));
      out.push_back(ortho_depth_range(v, -1, 5));
      nums(out, projection_of(shot_of_view(v), o.width, o.height));
    }
    return {sha(out)};
  };
  t["bake.host.projection"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const Projection p = projection_from(r);
      const V3d q = v3(r, 80);
      const double yaw = r() * 7;
      Shot o;
      o.yaw = yaw;
      o.pitch = r();
      const Axes a = axes_of(o);
      nums(out, p);
      add(out, p.project(q)); add(out, p.anchor_pixel(q)); add(out, default_mesh_sun(p)); add(out, default_mesh_sun(p, yaw)); add(out, a.right); add(out, a.up); add(out, a.forward);
    }
    return {sha(out)};
  };
  t["bake.host.cull"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const Projection p = projection_from(r);
      const Planes planes = frustum_of(p);
      add(out, planes);
      std::array<Box, 6> boxes;
      std::array<M, 6> models;
      std::vector<PlacedBox> items;
      for (std::size_t k = 0; k < 6; k += 1) {
        boxes[k] = box(r);
        models[k] = model(r);
        const double pad = r() * 3;
        const Span lo = boxes[k].lo, hi = boxes[k].hi, m = models[k];
        add(out, box_corners(lo, hi, m));
        out.push_back(visible(planes, lo, hi, m, pad) ? 1 : 0);
        out.push_back(visible(planes, lo, hi, m) ? 1 : 0);
        add(out, screen_bounds(p, lo, hi, m));
        add(out, screen_bounds(p, lo, hi, m, pad));
        add(out, transformed_bounds({lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]}, m));
        items.push_back({lo, hi, m});
      }
      add(out, bounds_of(items));
      add(out, bounds_of({}));
    }
    return {sha(out)};
  };
  t["view.parts"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const auto n = static_cast<std::size_t>(u(in[1]));
    LookMesh mesh;
    mesh.positions.resize(n * 3);
    mesh.attrs.assign(n * 4, 0);
    const int parts = 7;
    std::vector<float> matrices(parts * 16);
    for (std::size_t v = 0; v < n; v += 1) {
      const V3d a = v3(r, 8);
      for (std::size_t k = 0; k < 3; k += 1) mesh.positions[v * 3 + k] = static_cast<float>(a[k]);
      mesh.attrs[v * 4 + 3] = static_cast<float>(drawn(r, parts));
    }
    for (std::size_t p = 0; p < parts; p += 1) {
      const M m = model(r);
      for (std::size_t k = 0; k < 16; k += 1) matrices[p * 16 + k] = static_cast<float>(m[k]);
    }
    const PartBounds b = part_bounds(mesh);
    std::vector<double> list, posed;
    for (const auto& [id, x] : b) { list.push_back(id); add(list, x); }
    add(posed, posed_bounds(b, matrices));
    return {sha(list), sha(posed)};
  };
  t["bake.host.lod"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const Projection p = projection_from(r);
      const Box b = box(r);
      const M m = model(r);
      const double pick = r();
      double error;
      if (pick < 0.05) error = -1;
      else if (pick < 0.1) error = std::numeric_limits<double>::infinity();
      else { const double e0 = r(), e1 = r(); error = e0 * e1 * 0.4; }
      const double max_px = pick > 0.9 ? 2 + r() * 8 : 24;
      const Span lo = b.lo, hi = b.hi, ms = m;
      out.push_back(projected_mesh_error(p, lo, hi, ms, error));
      out.push_back(shader_lod_footprint_eligible(p, lo, hi, ms) ? 1 : 0);
      out.push_back(shader_lod_footprint_eligible(p, lo, hi, ms, max_px) ? 1 : 0);
      out.push_back(shader_lod_eligible(p, lo, hi, ms, error) ? 1 : 0);
      out.push_back(shader_lod_eligible(p, lo, hi, ms, error, max_px) ? 1 : 0);
      const M light = model(r);
      const double size = pick > 0.95 ? -1 : 256 + r() * 2000;
      const ShadowError e = shadow_mesh_error(light, ms, lo, hi, error, size);
      out.push_back(e.pixels);
      out.push_back(e.depth);
    }
    return {sha(out)};
  };
  t["view.shadow"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    const auto boxes = [&](int n) {
      std::vector<ShadowBox> list;
      for (int k = 0; k < n; k += 1) {
        const Box b = box(r);
        const M m = model(r);
        list.push_back({{b.lo[0], b.lo[1], b.lo[2], b.hi[0], b.hi[1], b.hi[2]}, m});
      }
      return list;
    };
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const auto a = boxes(drawn(r, 4));
      const auto c = boxes(drawn(r, 8));
      V3d sun{0, 0, 0};
      if (!(r() < 0.05)) {
        if (r() < 0.1) sun = {0.01, -1, 0.02};
        else sun = v3(r, 2);
      }
      const int size = 128 + drawn(r, 2048);
      const bool cull = r() < 0.8;
      const auto v = shadow_view(a, c, sun, size, cull);
      if (!v) { out.push_back(-1); continue; }
      add(out, v->matrix);
      add(out, v->casters);
    }
    return {sha(out)};
  };
  t["view.grid"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const int n = static_cast<int>(u(in[3]));
    Grid g({std::stod(s_of(in[2])), n});
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double pick = r();
      const int id = drawn(r, n);
      const double x = (r() - 0.5) * 200, z = (r() - 0.5) * 200, q = r() * 30;
      std::vector<int> got;
      if (pick < 0.5) g.set(id, x, z, q * 0.1);
      else if (pick < 0.6) g.remove(id);
      else if (pick < 0.75) { g.near(x, z, q, got); add(out, got); }
      else if (pick < 0.9) { g.rect(x, z, x + q, z + q, got); add(out, got); }
      else if (pick < 0.995) {
        out.push_back(g.nearest(x, z, q));
        out.push_back(g.nearest(x, z, q * 3, [](int k) { return k % 2 == 0; }));
      } else g.clear();
      out.push_back(g.size());
      out.push_back(g.has(id) ? 1 : 0);
    }
    return {sha(out)};
  };
  t["view.fx"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double flash = r() * 1.4 - 0.2, dissolve = r() * 1.4 - 0.2, p = pack_fx(flash, dissolve);
      const Fx x = unpack_fx(p);
      const int idx = drawn(r, 12), len = 1 + drawn(r, 12), a = drawn(r, 50), b = drawn(r, 50);
      for (const double v : {p, x.flash, x.dissolve, fx_index(idx, len, flash), fx_index(idx, len, flash, true), fx_dropped(a, b, dissolve) ? 1.0 : 0.0}) out.push_back(v);
    }
    return {sha(out)};
  };
  t["view.filter"] = [](const Tokens& in) -> Tokens {
    const Value f = json::parse(s_of(in[0]));
    if (f.is_string()) return f.as_string() == "off" ? uniforms(filter_off()) : uniforms(filter_uniforms(filter_named(f.as_string())));
    MeshFilter m;
    m.kind = f["kind"].as_string() == "ghost" ? FilterKind::ghost : FilterKind::cel;
    if (const Value* c = f.find("cel")) {
      CelParams p;
      p.bands = opt(*c, "bands"); p.terminator = opt(*c, "terminator"); p.hardness = opt(*c, "hardness"); p.specular = opt(*c, "specular"); p.rim = opt(*c, "rim");
      p.rim_width = opt(*c, "rimWidth"); p.floor = opt(*c, "floor"); p.fill = opt(*c, "fill"); p.ink = opt(*c, "ink"); p.ink_entry = opt(*c, "inkEntry");
      m.cel = p;
    }
    if (const Value* c = f.find("ghost")) {
      GhostParams p;
      p.body = opt(*c, "body"); p.edge = opt(*c, "edge"); p.drain = opt(*c, "drain"); p.entry = opt(*c, "entry"); p.glitch = opt(*c, "glitch"); p.rate = opt(*c, "rate"); p.ink = opt(*c, "ink"); p.ink_entry = opt(*c, "inkEntry");
      m.ghost = p;
    }
    return uniforms(filter_uniforms(m));
  };
  t["view.filter-off"] = [](const Tokens&) -> Tokens {
    Tokens out = uniforms(filter_off());
    std::string names;
    for (const std::string_view n : filter_names()) { if (!names.empty()) names += ','; names += n; }
    out.push_back(s(names));
    return out;
  };
}

}  // namespace keel::vectors
