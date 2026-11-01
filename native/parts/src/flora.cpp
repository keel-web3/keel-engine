// keel/flora: a plant's geometry and the spring field. The motion object keeps its uniforms in JavaScript and takes its bytes from here.
#include "keel/flora.hpp"
#include "keel/lit_scene.hpp"
#include "kp.hpp"

// Something in the library links libc's environment, which asks for it at start. A part has none: answered here so nothing is imported.
extern "C" {
unsigned short kp_env_sizes(unsigned long*, unsigned long*) __asm__("__wasi_environ_sizes_get");
unsigned short kp_env_get(unsigned char**, unsigned char*) __asm__("__wasi_environ_get");
__attribute__((used)) unsigned short kp_env_sizes(unsigned long* count, unsigned long* bytes) { *count = 0; *bytes = 0; return 0; }
__attribute__((used)) unsigned short kp_env_get(unsigned char**, unsigned char*) { return 0; }
}

namespace {
using keel::flora::FloraBody;
using keel::flora::FloraMotion;
using keel::flora::FloraMotionSpec;

keel::flora::PlantShape shape;
struct Table {
  const void* position; int vertices;
  const void* normal;
  const void* part;
  const void* shade;
  const void* own;
  const void* index; int indices; int wide;
  double cx, cy, cz, radius;
} table;
std::string held_kind;
double held_seed = 1, held_detail = 1;

struct Motion {
  std::shared_ptr<FloraMotion> m;
  double at[3];
};
Motion* last = nullptr;
int version(Motion& h) {
  for (const auto& [name, u] : *h.m->uniforms())
    if (name == "uFloraMotion") return std::get<keel::lit::TexturePtr>(u.value)->version;
  return 0;
}
}  // namespace

KP_EXPORT int kp_plant(const char* kind, std::size_t bytes, double seed, double detail) {
  KP_GUARD(
      shape = keel::flora::plant_shape(kp::text(kind, bytes), seed, detail);
      auto& g = *shape.geometry;
      auto at = [&](const char* name) { return static_cast<const void*>(g.getAttribute(name)->array.bytes.data()); };
      table.position = at("position"); table.normal = at("normal"); table.part = at("aPart"); table.shade = at("aShade"); table.own = at("aOwn");
      table.vertices = g.getAttribute("position")->array.length();
      table.index = g.index->array.bytes.data();
      table.indices = g.index->array.length();
      table.wide = g.index->array.kind == keel::lit::ArrayKind::u32;
      table.cx = g.boundingSphere->center.x; table.cy = g.boundingSphere->center.y; table.cz = g.boundingSphere->center.z; table.radius = g.boundingSphere->radius;)
}
KP_EXPORT const Table* kp_plant_table() { return &table; }
KP_EXPORT void kp_plant_prepare(const char* kind, std::size_t bytes, double seed, double detail) { held_kind.assign(kind, bytes); held_seed = seed; held_detail = detail; }
KP_EXPORT double kp_plant_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(keel::flora::plant_shape(held_kind, held_seed + (i & 1), held_detail).geometry->getAttribute("position")->array.length());
  return sum;
}

KP_EXPORT int kp_motion_new(double x0, double z0, double x1, double z1, double cells, double stiffness, double damping, double coupling, double recovery) {
  KP_GUARD(
      FloraMotionSpec s;
      s.bounds = {x0, z0, x1, z1};
      s.cells = cells; s.stiffness = stiffness; s.damping = damping; s.coupling = coupling; s.recovery = recovery;
      last = new Motion{std::make_shared<FloraMotion>(s), {0, 0, 0}};)
}
KP_EXPORT Motion* kp_motion_last() { return last; }
KP_EXPORT void kp_motion_free(Motion* h) { delete h; }
/** Six numbers a body: x, z, radius, strength, vx, vz. */
KP_EXPORT void kp_motion_bodies(Motion* h, const double* a, int count) {
  std::vector<FloraBody> list(static_cast<std::size_t>(count));
  for (int i = 0; i < count; i += 1) { const double* n = a + i * 6; list[static_cast<std::size_t>(i)] = {n[0], n[1], n[2], n[3], n[4], n[5]}; }
  h->m->setBodies(std::move(list));
}
KP_EXPORT void kp_motion_impact(Motion* h, double x, double z, double radius, double strength, int along, double direction) {
  keel::flora::FloraImpact b{x, z, radius, strength, std::nullopt};
  if (along) b.direction = direction;
  h->m->impact(b);
}
/** The address of the field's bytes when it moved, else 0. */
KP_EXPORT const void* kp_motion_step(Motion* h, double dt) {
  const int before = version(*h);
  h->m->step(dt);
  return version(*h) == before ? nullptr : h->m->bytes().data();
}
KP_EXPORT double* kp_motion_at(Motion* h, double x, double z) {
  const auto a = h->m->at(x, z);
  std::copy(a.begin(), a.end(), h->at);
  return h->at;
}
/** n frames with nothing crossing: a body walks, the field steps and writes its bytes. */
KP_EXPORT double kp_motion_repeat(Motion* h, int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    h->m->setBodies({FloraBody{12 + (i % 240) * 0.1, 24, 3, 1, 6, 0}});
    h->m->step(1.0 / 60);
    sum += h->m->bytes()[0];
  }
  return sum;
}
KP_EXPORT double kp_motion_at_repeat(Motion* h, int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += h->m->at(10 + i * 1e-6, 24)[0];
  return sum;
}
