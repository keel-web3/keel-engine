// keel/bake: a design's solids as one look mesh, the pose matrices that bend it, and the matrix product a draw runs.
#include "keel/mesh.hpp"
#include "kp.hpp"

namespace {
using keel::BakeWorld;
using keel::LookMesh;

LookMesh held;
BakeWorld held_world, held_posed;
keel::LookMeshOptions held_options;
std::vector<float> posed;
float mul_a[16], mul_b[16], mul_o[16];

/** A world as doubles: boxes, wedges, capsules counts, then 19 numbers a box or wedge and 8 a capsule. */
BakeWorld world_of(const double* a) {
  BakeWorld w;
  const int boxes = static_cast<int>(a[0]), wedges = static_cast<int>(a[1]), capsules = static_cast<int>(a[2]);
  a += 3;
  auto box = [&](bool forced) {
    keel::BakeBox b;
    b.c = {a[0], a[1], a[2]}; b.h = {a[3], a[4], a[5]}; b.yaw = a[6]; b.mat = static_cast<int>(a[7]);
    b.wedge = forced || a[8] != 0;
    b.lo = a[9]; b.skin = a[10];
    if (a[11] != 0) b.top = std::array<double, 2>{a[12], a[13]};
    if (a[14] != 0) b.grid = std::array<double, 4>{a[15], a[16], a[17], a[18]};
    a += 19;
    return b;
  };
  w.boxes.reserve(static_cast<std::size_t>(boxes));
  for (int i = 0; i < boxes; i += 1) w.boxes.push_back(box(false));
  for (int i = 0; i < wedges; i += 1) w.wedges.push_back(box(true));
  for (int i = 0; i < capsules; i += 1) {
    keel::BakeCapsule c;
    c.a = {a[0], a[1], a[2]}; c.b = {a[3], a[4], a[5]}; c.r = a[6]; c.mat = static_cast<int>(a[7]);
    a += 8;
    w.capsules.push_back(c);
  }
  return w;
}
keel::LookMeshOptions options_of(int around, int rings, double chord, int lod, const double* bounds) {
  keel::LookMeshOptions o;
  o.around = around; o.rings = rings; o.chord_error = chord; o.shader_lod = lod != 0;
  if (bounds) o.bounds = keel::Bounds{bounds[0], bounds[1], bounds[2], bounds[3], bounds[4], bounds[5]};
  return o;
}
struct Table {
  const void* a[12];
  int n[6];
  const keel::CapsuleShaderData* capsule;
  const LookMesh* detail;
} table;
double numbers[8];
}  // namespace

KP_EXPORT int kp_look_mesh(const double* world, int around, int rings, double chord, int lod, const double* bounds) {
  KP_GUARD(held = keel::look_mesh(world_of(world), options_of(around, rings, chord, lod, bounds));)
}
KP_EXPORT const LookMesh* kp_look_held() { return &held; }
/** Six arrays and lengths of a mesh: positions, normals, attrs, bodies, indices, facade. */
KP_EXPORT const Table* kp_look_table(const LookMesh* m) {
  const void* a[6] = {m->positions.data(), m->normals.data(), m->attrs.data(), m->bodies.data(), m->indices.data(), m->facade ? m->facade->data() : nullptr};
  std::copy(a, a + 6, table.a);
  const std::size_t n[6] = {m->positions.size(), m->normals.size(), m->attrs.size(), m->bodies.size(), m->indices.size(), m->facade ? m->facade->size() : 0};
  std::copy(n, n + 6, table.n);
  table.capsule = m->capsule_shader.get();
  table.detail = m->shader_detail ? &m->shader_detail->mesh : nullptr;
  table.a[6] = table.capsule ? table.capsule->a.data() : nullptr;
  table.a[7] = table.capsule ? table.capsule->b.data() : nullptr;
  table.a[8] = reinterpret_cast<const void*>(table.capsule ? table.capsule->a.size() : 0);
  table.a[9] = reinterpret_cast<const void*>(table.capsule ? table.capsule->b.size() : 0);
  table.a[10] = reinterpret_cast<const void*>(table.capsule ? table.capsule->capsules : 0);
  table.a[11] = nullptr;
  return &table;
}
/** Bounds of the capsule data, then the detail's error and maxPixels. */
KP_EXPORT const double* kp_look_numbers(const LookMesh* m) {
  if (m->capsule_shader) std::copy(m->capsule_shader->bounds.begin(), m->capsule_shader->bounds.end(), numbers);
  if (m->shader_detail) { numbers[6] = m->shader_detail->error; numbers[7] = m->shader_detail->max_pixels; }
  return numbers;
}
KP_EXPORT void kp_look_prepare(const double* world, int around, int rings) {
  held_world = world_of(world);
  held_options = options_of(around, rings, 0, 1, nullptr);
}
KP_EXPORT double kp_look_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_world.capsules[0].r += 1e-9;
    sum += keel::look_mesh(held_world, held_options).positions[0];
  }
  return sum;
}

KP_EXPORT int kp_pose(const double* rest, const double* to) { KP_GUARD(kp::out(keel::pose_matrices(world_of(rest), world_of(to)));) }
KP_EXPORT void kp_pose_prepare(const double* rest, const double* to) { held_world = world_of(rest); held_posed = world_of(to); }
KP_EXPORT double kp_pose_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_posed.capsules[0].r += 1e-9;
    sum += keel::pose_matrices(held_world, held_posed)[0];
  }
  return sum;
}

KP_EXPORT float* kp_mul_a() { return mul_a; }
KP_EXPORT float* kp_mul_b() { return mul_b; }
KP_EXPORT const float* kp_mul() {
  const auto o = keel::mul_matrix(mul_a, mul_b);
  std::copy(o.begin(), o.end(), mul_o);
  return mul_o;
}
KP_EXPORT double kp_mul_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    mul_a[0] = static_cast<float>(i & 3) * 0.25f;
    sum += keel::mul_matrix(mul_a, mul_b)[0];
  }
  return sum;
}
