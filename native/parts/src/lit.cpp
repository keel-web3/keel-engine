// keel/lit: a generator, the triangulator and the matrix product a frame runs thousands of times.
#include "keel/lit_core.hpp"
#include "keel/lit_geometry.hpp"
#include "keel/lit_math.hpp"
#include "kp.hpp"

namespace {
using keel::lit::Attribute;
using keel::lit::GeneratedPtr;
GeneratedPtr held;
struct Table {
  const void* position; int positions;
  const void* normal; int normals;
  const void* uv; int uvs;
  const void* index; int indices; int wide;
} table;
double torus_args[5];
std::vector<double> earcut_data, earcut_holes;
int earcut_dim = 2;
double m4[48];
keel::lit::Matrix4 ma, mb, mo;
}  // namespace

KP_EXPORT const Table* kp_torus(double radius, double tube, double radial, double tubular, double arc) {
  held = keel::lit::torus(radius, tube, radial, tubular, arc);
  auto read = [](const char* name, const void*& at, int& n) { const auto a = held->getAttribute(name); at = a->array.bytes.data(); n = a->array.length(); };
  read("position", table.position, table.positions);
  read("normal", table.normal, table.normals);
  read("uv", table.uv, table.uvs);
  table.index = held->index->array.bytes.data();
  table.indices = held->index->array.length();
  table.wide = static_cast<int>(held->index->array.bytes.size()) / std::max(1, table.indices) == 4;
  return &table;
}
KP_EXPORT void kp_torus_prepare(double radius, double tube, double radial, double tubular, double arc) {
  torus_args[0] = radius; torus_args[1] = tube; torus_args[2] = radial; torus_args[3] = tubular; torus_args[4] = arc;
}
KP_EXPORT double kp_torus_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    auto g = keel::lit::torus(torus_args[0] + i * 1e-9, torus_args[1], torus_args[2], torus_args[3], torus_args[4]);
    sum += g->getAttribute("position")->array.get(0);
  }
  return sum;
}

KP_EXPORT int kp_earcut(const double* data, int count, const double* holes, int hole_count, int dim) {
  KP_GUARD(kp::out(keel::lit::earcut({data, static_cast<std::size_t>(count)}, {holes, static_cast<std::size_t>(hole_count)}, dim));)
}
KP_EXPORT void kp_earcut_prepare(const double* data, int count, const double* holes, int hole_count, int dim) {
  earcut_data.assign(data, data + count);
  earcut_holes.assign(holes, holes + hole_count);
  earcut_dim = dim;
}
KP_EXPORT double kp_earcut_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    earcut_data[0] += 1e-9;
    sum += static_cast<double>(keel::lit::earcut(earcut_data, earcut_holes, earcut_dim).size());
  }
  return sum;
}

KP_EXPORT double* kp_m4_scratch() { return m4; }
/** scratch: a at 0, b at 16; the product lands at 32. */
KP_EXPORT void kp_m4_mul() {
  std::copy(m4, m4 + 16, ma.elements.begin());
  std::copy(m4 + 16, m4 + 32, mb.elements.begin());
  mo.multiplyMatrices(ma, mb);
  std::copy(mo.elements.begin(), mo.elements.end(), m4 + 32);
}
KP_EXPORT double kp_m4_repeat(int n) {
  std::copy(m4, m4 + 16, ma.elements.begin());
  std::copy(m4 + 16, m4 + 32, mb.elements.begin());
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    ma.elements[0] += 1e-9;
    mo.multiplyMatrices(ma, mb);
    sum += mo.elements[15];
  }
  return sum;
}
