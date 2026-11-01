// keel/bake's capsule-shader-mesh.ts, lod-mesh.ts, solid-lod.ts, shader-mesh-detail.ts, mesh-detail.ts, mesh-pool.ts, cards.ts
// and cloud-lobe.ts.
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/bake_detail.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/json.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double pi = 3.141592653589793, inf = std::numeric_limits<double>::infinity();
using D3 = std::array<double, 3>;
using js::max;
using js::min;
double fround(double x) { return static_cast<double>(static_cast<float>(x)); }
int floor_log2(double x) {
  const auto bits = [](double v) { return static_cast<int>((std::bit_cast<std::uint64_t>(v) >> 52) & 0x7ff); };
  const int e = bits(x);
  if (e != 0) return e - 1023;
  return bits(x * 18446744073709551616.0) - 1023 - 64;  // subnormal: scale into the normal range first
}
bool finite_capsule(const BakeCapsule& c) {
  if (!std::isfinite(c.r)) return false;
  for (std::size_t i = 0; i < 3; i += 1) if (!std::isfinite(c.a[i]) || !std::isfinite(c.b[i])) return false;
  return true;
}
const double tiny_float = std::ldexp(1.0, -126);
D3 cross(const D3& p, const D3& q) { return {p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]}; }
bool eligible(const BakeCapsule& c) { return c.r > 0 && fround(c.r) >= tiny_float && finite_capsule(c); }

/** Keep run-order part ids even though a world groups solids by type. */
LookMesh layered_shader_detail(std::span<const BakeWorld> runs, LookMesh mesh, const LookMeshOptions& options) {
  BakeWorld world;
  for (const BakeWorld& w : runs) world.boxes.insert(world.boxes.end(), w.boxes.begin(), w.boxes.end());
  for (const BakeWorld& w : runs) world.wedges.insert(world.wedges.end(), w.wedges.begin(), w.wedges.end());
  for (const BakeWorld& w : runs) world.capsules.insert(world.capsules.end(), w.capsules.begin(), w.capsules.end());
  LookMesh detail = automatic_shader_detail(world, std::move(mesh), options);
  if (!detail.shader_detail) return detail;
  std::vector<std::size_t> offsets;
  std::size_t part = 0;
  for (const BakeWorld& w : runs) {
    offsets.push_back(part);
    part += w.boxes.size() + w.wedges.size() + w.capsules.size();
  }
  std::vector<double> mapping;
  for (int kind = 0; kind < 3; kind += 1) for (std::size_t i = 0; i < runs.size(); i += 1) {
    const BakeWorld& w = runs[i];
    const std::size_t start = offsets[i] + (kind == 0 ? 0 : w.boxes.size() + (kind == 2 ? w.wedges.size() : 0));
    const std::size_t n = kind == 0 ? w.boxes.size() : kind == 1 ? w.wedges.size() : w.capsules.size();
    for (std::size_t j = 0; j < n; j += 1) mapping.push_back(static_cast<double>(start + j));
  }
  auto copy = std::make_shared<ShaderDetail>(*detail.shader_detail);
  for (std::size_t i = 3; i < copy->mesh.attrs.size(); i += 4) copy->mesh.attrs[i] = static_cast<float>(mapping[static_cast<std::size_t>(copy->mesh.attrs[i])]);
  detail.shader_detail = std::move(copy);
  return detail;
}
LayeredMesh finish_layers(std::span<const BakeWorld> runs, const std::vector<LookMesh>& parts, std::vector<MeshLayer> layers, const LookMeshOptions& options) {
  LookMesh merged = merge_meshes(parts);
  merged.bodies = body_space(merged.positions, options.bounds ? *options.bounds : mesh_bounds(merged.positions));
  LayeredMesh out;
  static_cast<LookMesh&>(out) = layered_shader_detail(runs, std::move(merged), options);
  out.layers = std::move(layers);
  return out;
}
std::string number(double x) { return json::number_text(x); }

}  // namespace

double capsule_surface_error(double radius, int around, int rings) {
  if (!(radius >= 0) || !std::isfinite(radius) || around < 4 || rings < 1) return inf;
  return radius * (2 - dcos(pi / around) - dcos(pi / (4 * rings)));
}

double capsule_reference_error(const BakeCapsule& c, int around, int rings) {
  const auto endpoint = [](const D3& p) { return dlen({fround(p[0]) - p[0], fround(p[1]) - p[1], fround(p[2]) - p[2]}); };
  D3 vertex{};
  for (std::size_t i = 0; i < 3; i += 1) {
    const double extent = max(std::fabs(c.a[i]), std::fabs(c.b[i])) + c.r;
    vertex[i] = extent > 0 ? max(std::ldexp(1.0, -150), jsmath::pow(2, floor_log2(extent) - 24)) : 0;
  }
  return capsule_surface_error(c.r, around, rings) + max(endpoint(c.a), endpoint(c.b)) + std::fabs(fround(c.r) - c.r) + dlen(vertex);
}

LookMesh capsule_shader_mesh(const BakeWorld& world, double max_error, const LookMeshOptions& options) {
  if (!(max_error > 0) || !std::isfinite(max_error)) throw std::range_error("maxError must be finite and positive");
  if (options.chord_error != 0) throw std::invalid_argument("shader reference must use the full tessellation");
  const auto& caps = world.capsules;
  const int around = options.around, rings = options.rings;
  std::vector<char> fit;
  bool any = false;
  for (const BakeCapsule& c : caps) {
    const bool ok = eligible(c) && capsule_reference_error(c, around, rings) <= max_error;
    fit.push_back(ok);
    any = any || ok;
  }
  LookMeshOptions plain = options;
  plain.shader_lod = false;
  if (!any) return look_mesh(world, plain);
  const Bounds reference = options.bounds ? *options.bounds : worlds_bounds(std::span<const BakeWorld>(&world, 1), options);
  std::vector<std::size_t> retained;
  for (std::size_t i = 0; i < caps.size(); i += 1) if (!fit[i]) retained.push_back(i);
  BakeWorld kept = world;
  kept.capsules.clear();
  for (const std::size_t i : retained) kept.capsules.push_back(caps[i]);
  plain.bounds = reference;
  const LookMesh base = look_mesh(kept, plain);
  const std::size_t first_cap = world.boxes.size() + world.wedges.size();
  std::size_t count = 0;
  for (const char x : fit) count += x ? 1 : 0;
  const std::size_t bv = base.positions.size() / 3, nv = bv + count * 8;
  LookMesh out;
  out.positions.assign(nv * 3, 0);
  out.normals.assign(nv * 3, 0);
  out.attrs.assign(nv * 4, 0);
  std::vector<float> a(nv * 4, 0), b(nv * 4, 0);
  out.indices.assign(base.indices.size() + count * 36, 0);
  std::copy(base.positions.begin(), base.positions.end(), out.positions.begin());
  std::copy(base.normals.begin(), base.normals.end(), out.normals.begin());
  std::copy(base.attrs.begin(), base.attrs.end(), out.attrs.begin());
  std::copy(base.indices.begin(), base.indices.end(), out.indices.begin());
  for (std::size_t v = 0; v < bv; v += 1) {
    const double part = out.attrs[v * 4 + 3];
    if (part >= static_cast<double>(first_cap)) out.attrs[v * 4 + 3] = static_cast<float>(first_cap + retained[static_cast<std::size_t>(part) - first_cap]);
  }
  // Outward faces of an eight-vertex prism, axis-aligned in capsule space.
  static constexpr int cube[36] = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
  std::size_t at = bv, ii = base.indices.size();
  for (std::size_t ci = 0; ci < caps.size(); ci += 1) {
    if (!fit[ci]) continue;
    const BakeCapsule& c = caps[ci];
    const D3& A = c.a;
    const D3& B = c.b;
    const D3 delta{B[0] - A[0], B[1] - A[1], B[2] - A[2]};
    const double len = dhypot(delta[0], delta[1], delta[2]);
    const D3 axis = len > 1e-6 ? D3{delta[0] / len, delta[1] / len, delta[2] / len} : D3{0, 1, 0};
    const D3 e = cross(axis, std::fabs(axis[1]) < .9 ? D3{0, 1, 0} : D3{1, 0, 0});
    const double el = dhypot(e[0], e[1], e[2]);
    const D3 x_axis{e[0] / el, e[1] / el, e[2] / el}, z_axis = cross(x_axis, axis);
    const std::size_t start = at;
    // Expand by float32 rounding slack, so the proxy never clips a valid analytic surface.
    double most = 1e-6;
    for (std::size_t j = 0; j < 3; j += 1) most = max(most, std::fabs(A[j]));
    for (std::size_t j = 0; j < 3; j += 1) most = max(most, std::fabs(B[j]));
    const double pad = max(most, c.r) * 2e-6;
    for (int k = 0; k < 8; k += 1, at += 1) {
      const double x = (k & 1 ? 1 : -1) * (c.r + pad), y = (k & 2 ? 1 : -1) * (len / 2 + c.r + pad), zz = (k & 4 ? 1 : -1) * (c.r + pad);
      for (std::size_t j = 0; j < 3; j += 1) out.positions[at * 3 + j] = static_cast<float>((A[j] + B[j]) / 2 + x_axis[j] * x + axis[j] * y + z_axis[j] * zz);
      out.attrs[at * 4] = static_cast<float>(c.mat);
      out.attrs[at * 4 + 3] = static_cast<float>(first_cap + ci);
      for (std::size_t j = 0; j < 3; j += 1) {
        a[at * 4 + j] = static_cast<float>(A[j]);
        b[at * 4 + j] = static_cast<float>(B[j]);
      }
      a[at * 4 + 3] = static_cast<float>(c.r);
    }
    for (const int index : cube) out.indices[ii++] = static_cast<std::uint32_t>(start) + static_cast<std::uint32_t>(index);
  }
  if (base.facade) {
    out.facade = std::vector<float>(nv, -1.0f);
    std::copy(base.facade->begin(), base.facade->end(), out.facade->begin());
  }
  out.bodies = body_space(out.positions, reference);
  auto data = std::make_shared<CapsuleShaderData>();
  data->a = std::move(a);
  data->b = std::move(b);
  data->bounds = reference;
  data->capsules = static_cast<int>(count);
  out.capsule_shader = std::move(data);
  return out;
}

LookMesh automatic_shader_detail(const BakeWorld& world, LookMesh mesh, const LookMeshOptions& options) {
  if (!options.shader_lod || options.chord_error != 0 || world.capsules.empty()) return mesh;
  // Small polygon templates are already cheaper than analytic fragment work.
  if (options.around * (4 * options.rings + 2) <= 48) return mesh;
  double error = 0;
  for (const BakeCapsule& c : world.capsules) {
    if (!eligible(c)) continue;
    const double e = capsule_reference_error(c, options.around, options.rings);
    if (std::isfinite(e)) error = max(error, e);
  }
  if (!(error > 0)) return mesh;
  LookMeshOptions o = options;
  o.bounds = options.bounds ? *options.bounds : mesh_bounds(mesh.positions);
  o.shader_lod = false;
  LookMesh candidate = capsule_shader_mesh(world, error, o);
  if (!candidate.capsule_shader || static_cast<double>(candidate.indices.size()) >= static_cast<double>(mesh.indices.size()) * .25) return mesh;
  auto detail = std::make_shared<ShaderDetail>();
  detail->mesh = std::move(candidate);
  detail->error = error;
  detail->max_pixels = 24;
  mesh.shader_detail = std::move(detail);
  return mesh;
}

LayeredMesh layered_mesh(std::span<const BakeWorld> runs, const LookMeshOptions& options) {
  LookMeshOptions o = options;
  o.shader_lod = false;
  std::vector<LookMesh> parts;
  std::vector<MeshLayer> layers;
  std::size_t indices = 0, vertices = 0;
  for (const BakeWorld& w : runs) parts.push_back(look_mesh(w, o));
  for (const LookMesh& p : parts) {
    indices += p.indices.size();
    vertices += p.positions.size() / 3;
    layers.push_back({indices, vertices});
  }
  return finish_layers(runs, parts, std::move(layers), options);
}

LayeredMeshSteps::LayeredMeshSteps(std::span<const BakeWorld> runs, const LookMeshOptions& options) : runs_(runs.begin(), runs.end()), options_(options), part_(options) { part_.shader_lod = false; }
bool LayeredMeshSteps::step() {
  if (finished_) return false;
  if (at_ == runs_.size()) {
    mesh_ = finish_layers(runs_, parts_, std::move(layers_), options_);
    finished_ = true;
    return false;
  }
  if (!run_) run_.emplace(runs_[at_], part_);
  if (run_->step()) return true;
  LookMesh mesh = run_->mesh();
  run_.reset();
  indices_ += mesh.indices.size();
  vertices_ += mesh.positions.size() / 3;
  layers_.push_back({indices_, vertices_});
  parts_.push_back(std::move(mesh));
  at_ += 1;
  return true;
}

LayeredMesh coarse_layer_mesh(std::span<const BakeWorld> runs, const LookMeshOptions& options) {
  LookMeshOptions o = options;
  o.bounds = options.bounds ? *options.bounds : worlds_bounds(runs, options);
  std::vector<BakeWorld> only(runs.size());
  if (!runs.empty()) only[0] = runs[0];
  return layered_mesh(only, o);
}

LookMesh prefix_mesh(const LayeredMesh& mesh, int count) {
  const int n = static_cast<int>(mesh.layers.size()), at = std::max(0, std::min(n, count) - 1);
  const MeshLayer* layer = at < n ? &mesh.layers[static_cast<std::size_t>(at)] : nullptr;
  const std::size_t nv = count > 0 && layer ? layer->vertices : 0, ni = count > 0 && layer ? layer->indices : 0;
  LookMesh out;
  out.positions.assign(mesh.positions.begin(), mesh.positions.begin() + static_cast<std::ptrdiff_t>(nv * 3));
  out.normals.assign(mesh.normals.begin(), mesh.normals.begin() + static_cast<std::ptrdiff_t>(nv * 3));
  out.attrs.assign(mesh.attrs.begin(), mesh.attrs.begin() + static_cast<std::ptrdiff_t>(nv * 4));
  out.bodies.assign(mesh.bodies.begin(), mesh.bodies.begin() + static_cast<std::ptrdiff_t>(nv * 3));
  out.indices.assign(mesh.indices.begin(), mesh.indices.begin() + static_cast<std::ptrdiff_t>(ni));
  if (mesh.facade) out.facade = std::vector<float>(mesh.facade->begin(), mesh.facade->begin() + static_cast<std::ptrdiff_t>(nv));
  return out;
}

double solid_size(const BakeBox& solid) {
  std::array<double, 3> e = solid.h;
  std::sort(e.begin(), e.end());
  return 2 * e[1];
}
double solid_size(const BakeCapsule& solid) { return 2 * solid.r; }

double world_error(const BakeWorld& world) {
  double e = 0;
  for (const BakeBox& b : world.boxes) e = max(e, solid_size(b));
  for (const BakeBox& b : world.wedges) e = max(e, solid_size(b));
  for (const BakeCapsule& c : world.capsules) e = max(e, solid_size(c));
  return e;
}

std::array<SolidLodStep, 2> solid_lod_steps(std::span<const std::vector<LodSolid>> plans, int layer) {
  std::array<double, 2> free{0, 0}, roof{0, 0}, roof_y{inf, inf};
  struct Mass {
    double x, zz, top, radius;
  };
  for (const std::vector<LodSolid>& p : plans) {
    std::vector<Mass> masses;
    for (const LodSolid& s : p) if (s.lod == 2 && s.box && s.layer == layer) {
      const BakeBox& m = *s.box;
      masses.push_back({m.c[0], m.c[2], m.c[1] + m.h[1], dhypot(m.h[0], m.h[2]) + 0.5});
    }
    for (const LodSolid& s : p) {
      const int l = s.lod;
      if ((l != 0 && l != 1) || s.layer != layer) continue;
      const double y = s.box ? s.box->c[1] - s.box->h[1] : s.capsule ? min(s.capsule->a[1], s.capsule->b[1]) - s.capsule->r : 0;
      const D3& at = s.box ? s.box->c : s.capsule.value().a;
      // Street-level details cannot be roof terms.
      bool under = false;
      if (y > 4) for (const Mass& m : masses) if (std::fabs(m.top - y) < 1.2 && dhypot(at[0] - m.x, at[2] - m.zz) <= m.radius) {
        under = true;
        break;
      }
      const double size = s.box ? solid_size(*s.box) : s.capsule ? solid_size(*s.capsule) : 0;
      const std::size_t q = static_cast<std::size_t>(l);
      if (under && y > 4) {
        roof[q] = max(roof[q], size);
        roof_y[q] = min(roof_y[q], y);
      } else free[q] = max(free[q], size);
    }
  }
  const auto step = [&](std::size_t l) {
    SolidLodStep o;
    o.terms.push_back({free[l], false, 0});
    if (roof[l] > 0) o.terms.push_back({roof[l], true, roof_y[l]});
    return o;
  };
  return {step(0), step(1)};
}

MeshDetailKeys prepare_mesh_detail(const std::string& key, const std::function<BakeWorld()>& world, const MeshHolder& hold, double chord_error, const LookMeshOptions& options) {
  if (!(chord_error > 0) || !std::isfinite(chord_error)) throw std::range_error("chordError must be finite and positive");
  std::optional<BakeWorld> posed;
  std::optional<LookMesh> fine;
  const auto pose = [&]() -> const BakeWorld& {
    if (!posed) posed = world();
    return *posed;
  };
  MeshDetailKeys out;
  out.mesh = hold(key, [&] {
    fine = look_mesh(pose(), options);
    return *fine;
  });
  out.lod = hold(key + ":capsule-lod1:" + std::to_string(options.around) + ":" + std::to_string(options.rings) + ":" + number(chord_error), [&] {
    LookMeshOptions o = options;
    o.bounds = options.bounds ? *options.bounds : fine ? mesh_bounds(fine->positions) : worlds_bounds(std::span<const BakeWorld>(&pose(), 1), options);
    o.chord_error = chord_error;
    return look_mesh(pose(), o);
  });
  // Both polygon meshes approximate the analytic surface, so reserve both error bounds when replacing one.
  out.error = 2 * chord_error;
  return out;
}

MeshDetailKeys prepare_shader_mesh_detail(const std::string& key, const std::function<BakeWorld()>& world, const MeshHolder& hold, double chord_error, const LookMeshOptions& options) {
  std::optional<BakeWorld> recipe;
  const auto pose = [&]() -> BakeWorld {
    if (!recipe) recipe = world();
    return *recipe;
  };
  LookMeshOptions plain = options;
  plain.shader_lod = false;
  MeshDetailKeys detail = prepare_mesh_detail(key, pose, hold, chord_error, plain);
  detail.shader = hold(key + ":capsule-shader1:" + std::to_string(options.around) + ":" + std::to_string(options.rings) + ":" + number(chord_error), [&] { return capsule_shader_mesh(pose(), chord_error, options); });
  detail.shader_error = chord_error;
  detail.shader_max_pixels = 24;
  return detail;
}

MeshDetailReport mesh_detail_report(const LookMesh& mesh) {
  const auto cost = [](const LookMesh& m) {
    const double bytes = 4.0 * (m.positions.size() + m.normals.size() + m.attrs.size() + m.bodies.size() + m.indices.size()) + (m.facade ? 4.0 * m.facade->size() : 0) + (m.capsule_shader ? 4.0 * (m.capsule_shader->a.size() + m.capsule_shader->b.size()) : 0);
    return MeshCost{static_cast<double>(m.indices.size()) / 3, static_cast<double>(m.positions.size()) / 3, bytes};
  };
  MeshDetailReport out;
  out.full = cost(mesh);
  if (const ShaderDetail* d = mesh.shader_detail.get()) {
    out.candidate = cost(d->mesh);
    out.triangle_saving = out.full.triangles != 0 ? 1 - static_cast<double>(d->mesh.indices.size()) / static_cast<double>(mesh.indices.size()) : 0;
    out.local_error = d->error;
    out.max_pixels = d->max_pixels;
    out.capsules = d->mesh.capsule_shader ? d->mesh.capsule_shader->capsules : 0;
  }
  return out;
}

std::string MeshPool::acquire(const std::string& key, const std::function<LookMesh()>& make) {
  for (Held& h : held_) if (h.key == key) {
    h.references += 1;
    return key;
  }
  const LookMesh mesh = make();
  const MeshDetailReport report = mesh_detail_report(mesh);
  upload_(key, &mesh);
  held_.push_back({key, 1, report.full.geometry_bytes + (report.candidate ? report.candidate->geometry_bytes : 0), report.candidate.has_value()});
  return key;
}
void MeshPool::release(const std::string& key) {
  for (std::size_t i = 0; i < held_.size(); i += 1) if (held_[i].key == key) {
    if (held_[i].references > 1) {
      held_[i].references -= 1;
      return;
    }
    upload_(key, nullptr);
    held_.erase(held_.begin() + static_cast<std::ptrdiff_t>(i));
    return;
  }
  throw std::logic_error("Mesh pool release without acquire: " + key);
}
void MeshPool::clear() {
  for (const Held& h : held_) upload_(h.key, nullptr);
  held_.clear();
}
MeshPool::Stats MeshPool::stats() const {
  Stats s;
  s.meshes = static_cast<int>(held_.size());
  for (const Held& h : held_) {
    s.references += h.references;
    s.prepared_geometry_bytes += h.bytes;
    s.shader_candidates += h.shader ? 1 : 0;
  }
  return s;
}

namespace {

std::uint32_t round100(double x) {
  const double v = js_round(x * 100);
  if (!std::isfinite(v)) return 0;
  double m = std::fmod(v, 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::uint32_t>(m);
}
double seed_of(double x, double zz) {
  std::uint32_t h = (round100(x) * 0x9e3779b1u) ^ (round100(zz) * 0x85ebca77u);
  h = (h ^ (h >> 15)) * 0x2c1b3c6du;
  return (h ^ (h >> 13)) % 1024;
}

}  // namespace

LookMesh cards_mesh(std::span<const CardSpot> spots, const CardsOptions& options) {
  const int cards = options.cards == 2 ? 2 : 3;
  const double round = max(0.0, min(1.0, options.round));
  const std::size_t nv = spots.size() * static_cast<std::size_t>(cards) * 4, ni = spots.size() * static_cast<std::size_t>(cards) * 6;
  LookMesh out;
  out.positions.assign(nv * 3, 0);
  out.normals.assign(nv * 3, 0);
  out.attrs.assign(nv * 4, 0);
  out.indices.assign(ni, 0);
  std::size_t v = 0, i = 0;
  for (std::size_t part = 0; part < spots.size(); part += 1) {
    const CardSpot& s = spots[part];
    const int kind = static_cast<int>(s.kind ? *s.kind : options.kind ? *options.kind : CardKind::grass);
    const double seed = max(0.0, min(1023.0, std::floor(s.seed ? *s.seed : seed_of(s.x, s.z))));
    const double id = seed * 4 + kind, slot = s.slot ? *s.slot : options.slot ? *options.slot : 0;
    const double hw = (s.width ? *s.width : kind == 1 || kind == 2 ? s.height : s.height * 0.8) / 2;
    const double yaw0 = s.yaw ? *s.yaw : (seed / 1024) * pi;
    for (int c = 0; c < cards; c += 1) {
      const double a = yaw0 + (c * pi) / cards, ca = dcos(a), sa = dsin(a), n0x = -sa, n0z = ca;
      const auto base = static_cast<std::uint32_t>(v);
      static constexpr int corners[4][2] = {{-1, 0}, {1, 0}, {1, 1}, {-1, 1}};
      for (const auto& q : corners) {
        const int side = q[0], up = q[1];
        const std::size_t o = v * 3;
        out.positions[o] = static_cast<float>(s.x + ca * hw * side);
        out.positions[o + 1] = static_cast<float>(s.y + s.height * up);
        out.positions[o + 2] = static_cast<float>(s.z + sa * hw * side);
        // Out from the middle along the card, a little of its face, and up.
        const double nx = ca * side * round + n0x * (1 - round) * 0.5, nz = sa * side * round + n0z * (1 - round) * 0.5, ny = 0.8 + 0.4 * up;
        double l = dhypot(nx, ny, nz);
        if (l == 0 || std::isnan(l)) l = 1;
        out.normals[o] = static_cast<float>(nx / l);
        out.normals[o + 1] = static_cast<float>(ny / l);
        out.normals[o + 2] = static_cast<float>(nz / l);
        out.attrs[v * 4] = static_cast<float>(slot);
        out.attrs[v * 4 + 1] = static_cast<float>((side + 1) / 2 + 2 * id);
        out.attrs[v * 4 + 2] = static_cast<float>(-(1 + up));
        out.attrs[v * 4 + 3] = static_cast<float>(part & 65535);
        v += 1;
      }
      for (const std::uint32_t k : {base, base + 1, base + 2, base, base + 2, base + 3}) out.indices[i++] = k;
    }
  }
  out.bodies = body_space(out.positions, options.bounds ? *options.bounds : mesh_bounds(out.positions));
  return out;
}

void cloud_lobe(double x, double y, double zz, double radius, double height, double top, double under, const std::function<void(const std::array<double, 9>&, const std::array<double, 9>&, double)>& emit, double turn, double squash) {
  constexpr int sides = 10, bands = 3;
  struct Vert {
    D3 p, n;
  };
  for (const int sign : {1, -1}) for (int band = 0; band < bands; band += 1) for (int k = 0; k < sides; k += 1) {
    const auto point = [&](int j, int q) {
      const double a = turn + j * pi * 2 / sides, t = q * pi / (2 * bands), c = dcos(t), s = dsin(t);
      const double h = height * (sign > 0 ? 1 : .3), nx = dsin(a) * c / radius, ny = sign * s / h, nz = dcos(a) * c / (radius * squash);
      double l = dhypot(nx, ny, nz);
      if (l == 0 || std::isnan(l)) l = 1;
      return Vert{{x + dsin(a) * radius * c, y + sign * h * s, zz + dcos(a) * radius * c * squash}, {nx / l, ny / l, nz / l}};
    };
    const Vert a = point(k, band), b = point(k + 1, band), c = point(k + 1, band + 1), d = point(k, band + 1);
    const double slot = sign > 0 ? top : under;
    const auto triangle = [&](const Vert& p, const Vert& q, const Vert& r) {
      const std::array<const Vert*, 3> v = sign > 0 ? std::array<const Vert*, 3>{&p, &q, &r} : std::array<const Vert*, 3>{&p, &r, &q};
      std::array<double, 9> ps, ns;
      for (std::size_t i = 0; i < 3; i += 1) for (std::size_t j = 0; j < 3; j += 1) {
        ps[i * 3 + j] = v[i]->p[j];
        ns[i * 3 + j] = v[i]->n[j];
      }
      emit(ps, ns, slot);
    };
    triangle(a, b, c);
    if (band + 1 < bands) triangle(a, c, d);
  }
}

}  // namespace keel
