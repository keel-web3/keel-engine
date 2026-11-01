// The ops behind bake's mesh detail: vectors/tools/bake-mesh-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_detail.hpp"
#include "keel/jsmath.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string hex(const std::vector<T>& a) { return sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))); }
template <class T>
std::string sha(const std::vector<T>& a) { return s(hex(a)); }
std::string text(const std::string& t) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size()))); }

BakeBox draw_box(Draw& r, bool wedge, double far) {
  BakeBox b;
  for (const std::size_t i : {0u, 1u, 2u}) b.c[i] = i == 1 ? r() * far : r() * far * 2 - far;
  for (double& x : b.h) x = 0.1 + r() * 3;
  b.yaw = r() < 0.3 ? 0 : r() * 6.3 - 3.1;
  b.mat = drawn(r, 8);
  b.lo = r() < 0.5 ? 0 : r() * 0.5;
  const bool griddy = r() < 0.3;
  const double bay = 1 + r() * 3, storey = 2 + r() * 2;
  const bool tip = r() < 0.4;
  const double t0 = -r(), t1 = r();
  if (griddy && !wedge) b.grid = std::array<double, 4>{bay, storey, 0, 0};
  if (wedge && tip) b.top = std::array<double, 2>{t0, t1};
  return b;
}
BakeWorld draw_world(Draw& r, int boxes, int wedges, int capsules, double far = 8) {
  BakeWorld w;
  for (int i = 0; i < boxes; i += 1) w.boxes.push_back(draw_box(r, false, far));
  for (int i = 0; i < wedges; i += 1) w.wedges.push_back(draw_box(r, true, far));
  for (int i = 0; i < capsules; i += 1) {
    BakeCapsule c;
    for (const std::size_t k : {0u, 1u, 2u}) c.a[k] = k == 1 ? r() * far : r() * far * 2 - far;
    const bool same = r() < 0.15;
    c.b = c.a;
    if (!same) for (std::size_t k = 0; k < 3; k += 1) c.b[k] = c.a[k] + r() * 2 - 1;
    c.r = 0.02 + r() * 0.6;
    c.mat = drawn(r, 8);
    w.capsules.push_back(c);
  }
  return w;
}
}  // namespace

BakeWorld draw_bake_world(Draw& r, int boxes, int wedges, int capsules, double far) { return draw_world(r, boxes, wedges, capsules, far); }

namespace {

std::string digest(const LookMesh& m) {
  std::string out = hex(m.positions) + " " + hex(m.normals) + " " + hex(m.attrs) + " " + hex(m.bodies) + " " + hex(m.indices) + " " + (m.facade ? hex(*m.facade) : "-") + " ";
  if (const CapsuleShaderData* c = m.capsule_shader.get()) out += hex(c->a) + "/" + hex(c->b) + "/" + hex(std::vector<double>(c->bounds.begin(), c->bounds.end())) + "/" + std::to_string(c->capsules);
  else out += "-";
  out += " ";
  if (const ShaderDetail* d = m.shader_detail.get()) out += digest(d->mesh) + "/" + hex(std::vector<double>{d->error, d->max_pixels});
  else out += "-";
  return out;
}
LookMeshOptions options_of(const std::string& around, const std::string& rings, const std::string& chord, const std::string& lod) {
  LookMeshOptions o;
  o.around = static_cast<int>(u(around));
  o.rings = static_cast<int>(u(rings));
  o.chord_error = d(chord);
  o.shader_lod = u(lod) != 0;
  return o;
}
BakeWorld counts(const Tokens& in) {
  Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
  return draw_world(r, static_cast<int>(u(in[1])), static_cast<int>(u(in[2])), static_cast<int>(u(in[3])));
}
std::vector<BakeWorld> runs_of(const std::string& seed, const std::string& n) {
  Draw r = drawer(static_cast<std::uint32_t>(u(seed)));
  std::vector<BakeWorld> out;
  for (unsigned long long i = 0; i < u(n); i += 1) {
    const int b = 1 + drawn(r, 6), w = drawn(r, 3), c = drawn(r, 24);
    out.push_back(draw_world(r, b, w, c));
  }
  return out;
}
std::string layer_list(const LayeredMesh& m) {
  std::string o;
  for (std::size_t i = 0; i < m.layers.size(); i += 1) o += (i ? "," : "") + std::to_string(m.layers[i].indices) + ":" + std::to_string(m.layers[i].vertices);
  return o;
}

}  // namespace

void add_bake_mesh_ops(Table& t) {
  t["bake.host.mesh.look"] = [](const Tokens& in) -> Tokens { return {text(digest(look_mesh(counts(in), options_of(in[4], in[5], in[6], in[7]))))}; };
  t["bake.host.mesh.steps"] = [](const Tokens& in) -> Tokens {
    const LookMeshOptions o = options_of(in[4], in[5], in[6], in[7]);
    const BakeWorld world = counts(in);
    LookMeshSteps g(world, o);
    unsigned long long steps = 0;
    while (g.step()) steps += 1;
    const std::string a = digest(g.mesh());
    return {u(steps), text(a), u(a == digest(look_mesh(world, o)) ? 1 : 0)};
  };
  t["bake.host.mesh.merge"] = [](const Tokens& in) -> Tokens {
    LookMeshOptions o;
    o.shader_lod = false;
    std::vector<LookMesh> r;
    for (const BakeWorld& w : runs_of(in[0], in[1])) r.push_back(look_mesh(w, o));
    return {text(digest(merge_meshes(r)))};
  };
  t["bake.host.mesh.merge-refuses"] = [](const Tokens& in) -> Tokens {
    LookMeshOptions o;
    o.shader_lod = false;
    Draw a = drawer(static_cast<std::uint32_t>(u(in[0])));
    const LookMesh m = look_mesh(draw_world(a, 1, 0, 4), o);
    Draw b = drawer(static_cast<std::uint32_t>(u(in[0])));
    const LookMesh c = capsule_shader_mesh(draw_world(b, 0, 0, 4), 1);
    std::string thrown = "none";
    try {
      const std::vector<LookMesh> both{m, c};
      merge_meshes(both);
    } catch (const std::exception& e) {
      thrown = e.what();
    }
    return {s(thrown)};
  };
  t["bake.host.mesh.matrix"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double x = r() * 20 - 10, y = r() * 20 - 10, zz = r() * 20 - 10, yaw = r() < 0.3 ? 0 : r() * 13 - 6.5, pitch = r() < 0.3 ? 0 : r() * 13 - 6.5, roll = r() < 0.3 ? 0 : r() * 13 - 6.5, scale = 0.1 + r() * 3;
      const auto a = mesh_matrix({x, y, zz, yaw, pitch, roll, scale}), b = mesh_matrix({y, zz, x, pitch, roll, yaw, 1});
      for (const float q : a) out.push_back(static_cast<double>(q));
      for (const float q : mul_matrix(a, b)) out.push_back(static_cast<double>(q));
    }
    return {sha(out)};
  };
  t["bake.host.mesh.pose"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    const int b = static_cast<int>(u(in[1])), w = static_cast<int>(u(in[2])), c = static_cast<int>(u(in[3]));
    const BakeWorld rest = draw_world(r, b, w, c), posed = draw_world(r, b, w > 1 ? w - 1 : 0, c);
    return {sha(pose_matrices(rest, posed))};
  };
  t["bake.host.mesh.capsule-error"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double scale = jsmath::pow(10, drawn(r, 7)) * 0.001;
      BakeCapsule c;
      for (double& x : c.a) x = (r() * 2 - 1) * scale;
      for (double& x : c.b) x = (r() * 2 - 1) * scale;
      c.r = r() * scale;
      const int around = 4 + drawn(r, 30), rings = 1 + drawn(r, 6);
      out.push_back(capsule_surface_error(c.r, around, rings));
      out.push_back(capsule_reference_error(c, around, rings));
    }
    out.push_back(capsule_surface_error(-1));
    out.push_back(capsule_surface_error(1, 3));
    out.push_back(capsule_surface_error(1, 12, 0));
    out.push_back(capsule_surface_error(0));
    return {sha(out)};
  };
  t["bake.host.mesh.capsule-shader"] = [](const Tokens& in) -> Tokens {
    LookMeshOptions o;
    o.around = static_cast<int>(u(in[4]));
    o.rings = static_cast<int>(u(in[5]));
    return {text(digest(capsule_shader_mesh(counts(in), d(in[6]), o)))};
  };
  t["bake.host.mesh.layered"] = [](const Tokens& in) -> Tokens {
    const std::vector<BakeWorld> runs = runs_of(in[0], in[1]);
    LookMeshOptions o;
    o.around = 16;
    o.rings = 4;
    const LayeredMesh m = layered_mesh(runs), big = layered_mesh(runs, o), coarse = coarse_layer_mesh(runs);
    LayeredMeshSteps g(runs);
    unsigned long long steps = 0;
    while (g.step()) steps += 1;
    const LayeredMesh v = g.mesh();
    return {text(digest(m)), s(layer_list(m)), text(digest(big)), text(digest(coarse)), s(layer_list(coarse)), text(digest(prefix_mesh(m, static_cast<int>(u(in[2]))))), text(digest(prefix_mesh(m, 0))), u(steps), text(digest(v)), s(layer_list(v))};
  };
  t["bake.host.mesh.solids"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const int b = 1 + drawn(r, 5), wd = drawn(r, 3), c = drawn(r, 5);
      const BakeWorld w = draw_world(r, b, wd, c);
      out.push_back(world_error(w));
      out.push_back(solid_size(w.boxes[0]));
      if (!w.capsules.empty()) out.push_back(solid_size(w.capsules[0]));
    }
    out.push_back(world_error({}));
    return {sha(out)};
  };
  t["bake.host.mesh.solid-lod"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<std::vector<LodSolid>> plans;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      std::vector<LodSolid> solids;
      const int nb = 3 + drawn(r, 30), nc = 3 + drawn(r, 10);
      const BakeWorld w = draw_world(r, nb, 0, nc, 3);
      for (BakeBox b : w.boxes) {
        const int lod = drawn(r, 4), l = drawn(r, 2);
        b.c[1] += r() * 12;
        solids.push_back({lod, l, b, std::nullopt});
      }
      for (BakeCapsule c : w.capsules) {
        const int lod = drawn(r, 4), l = drawn(r, 2);
        c.a[1] += r() * 12;
        solids.push_back({lod, l, std::nullopt, c});
      }
      plans.push_back(std::move(solids));
    }
    std::vector<double> out;
    for (const SolidLodStep& st : solid_lod_steps(plans, static_cast<int>(u(in[2])))) for (const SolidLodTerm& q : st.terms) {
      out.push_back(q.error);
      out.push_back(q.roof ? 1 : 0);
      out.push_back(q.roof_y);
    }
    return {sha(out)};
  };
  t["bake.host.mesh.prepare"] = [](const Tokens& in) -> Tokens {
    const BakeWorld world = counts(in);
    std::vector<std::pair<std::string, LookMesh>> held;
    std::string calls;
    double worlds = 0;
    const MeshHolder hold = [&](const std::string& key, const std::function<LookMesh()>& make) {
      calls += (calls.empty() ? "" : ",") + key;
      for (const auto& h : held) if (h.first == key) return key;
      LookMesh m = make();
      held.emplace_back(key, std::move(m));
      return key;
    };
    const auto make = [&] {
      worlds += 1;
      return world;
    };
    const double chord = d(in[4]);
    const MeshDetailKeys a = prepare_shader_mesh_detail("thing", make, hold, chord);
    const double first = worlds;
    worlds = 0;
    const MeshDetailKeys b = prepare_mesh_detail("thing", make, hold, chord);
    std::string list;
    for (std::size_t i = 0; i < held.size(); i += 1) list += (i ? "|" : "") + held[i].first + " " + digest(held[i].second);
    return {s(calls), s(a.mesh), s(a.lod), sha(std::vector<double>{a.error, a.shader_error, a.shader_max_pixels, first, worlds}), s(*a.shader), s(b.lod), text(list)};
  };
  t["bake.host.mesh.report"] = [](const Tokens& in) -> Tokens {
    LookMeshOptions o;
    o.around = 16;
    o.rings = 4;
    const LookMesh m = look_mesh(counts(in), o);
    const MeshDetailReport x = mesh_detail_report(m);
    std::vector<double> out{x.full.triangles, x.full.vertices, x.full.geometry_bytes};
    if (x.candidate) for (const double v : {x.candidate->triangles, x.candidate->vertices, x.candidate->geometry_bytes, x.triangle_saving, x.local_error, x.max_pixels, static_cast<double>(x.capsules)}) out.push_back(v);
    return {sha(out), u(m.shader_detail ? 1 : 0)};
  };
  t["bake.host.mesh.pool"] = [](const Tokens& in) -> Tokens {
    std::string log;
    MeshPool pool([&](const std::string& k, const LookMesh* m) { log += (log.empty() ? "" : ",") + k + ":" + (m ? "1" : "0"); });
    Tokens args{in[0], u(2), u(1), u(12)};
    const BakeWorld world = counts(args);
    double makes = 0;
    LookMeshOptions fine;
    fine.around = 16;
    fine.rings = 4;
    LookMeshOptions flat;
    flat.shader_lod = false;
    const auto make = [&] {
      makes += 1;
      return look_mesh(world, fine);
    };
    std::vector<double> out;
    const auto stat = [&] {
      const MeshPool::Stats x = pool.stats();
      for (const double v : {static_cast<double>(x.meshes), static_cast<double>(x.references), x.prepared_geometry_bytes, static_cast<double>(x.shader_candidates)}) out.push_back(v);
    };
    pool.acquire("a", make);
    pool.acquire("a", make);
    pool.acquire("b", [&] { return look_mesh(world, flat); });
    stat();
    pool.release("a");
    stat();
    pool.release("a");
    stat();
    std::string thrown = "none";
    try {
      pool.release("a");
    } catch (const std::exception& e) {
      thrown = e.what();
    }
    pool.clear();
    stat();
    out.push_back(makes);
    return {sha(out), s(log), s(thrown)};
  };
  t["bake.host.mesh.cards"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<CardSpot> spots;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      CardSpot c;
      c.x = r() * 200 - 100;
      c.y = r() * 5;
      c.z = r() * 200 - 100;
      c.height = 0.2 + r() * 2;
      if (!(r() < 0.5)) c.width = r() * 2;
      if (!(r() < 0.5)) c.yaw = r() * 6;
      if (!(r() < 0.5)) c.slot = drawn(r, 8);
      if (!(r() < 0.5)) c.kind = static_cast<CardKind>(drawn(r, 4));
      if (!(r() < 0.5)) c.seed = r() * 2000 - 100;
      spots.push_back(c);
    }
    CardsOptions o;
    o.cards = static_cast<int>(u(in[2]));
    o.slot = 3;
    o.kind = CardKind::reed;
    o.round = 0.4;
    return {text(digest(cards_mesh(spots, o))), text(digest(cards_mesh(spots)))};
  };
  t["bake.host.mesh.cloud"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    const auto emit = [&](const std::array<double, 9>& p, const std::array<double, 9>& n, double slot) {
      out.insert(out.end(), p.begin(), p.end());
      out.insert(out.end(), n.begin(), n.end());
      out.push_back(slot);
    };
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      const double x = r() * 20, y = r() * 20, zz = r() * 20, radius = 0.5 + r() * 4, height = 0.5 + r() * 3;
      const int top = drawn(r, 8), under = drawn(r, 8);
      const double turn = r() * 6, squash = 0.5 + r();
      cloud_lobe(x, y, zz, radius, height, top, under, emit, turn, squash);
    }
    cloud_lobe(0, 0, 0, 1, 1, 1, 2, emit);
    return {sha(out)};
  };
}

}  // namespace keel::vectors
