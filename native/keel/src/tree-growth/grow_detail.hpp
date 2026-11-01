// What tree-growth's files share: its small vector maths and `values[index] ?? 0`.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/tree_growth.hpp"

namespace keel::tree {

struct Vec {
  double x = 0, y = 0, z = 0;
};

inline double clamp01(double value) { return js::min(1, js::max(0, value)); }
inline double ramp(double value, double start, double end) { return clamp01((value - start) / js::max(end - start, 1e-6)); }
inline double smooth(double value) { return value * value * (3 - 2 * value); }
/** Out of range reads as 0, as `values[index] ?? 0`; -1 included. */
template <class T>
double at(const std::vector<T>& values, int index) {
  return index >= 0 && static_cast<std::size_t>(index) < values.size() ? static_cast<double>(values[static_cast<std::size_t>(index)]) : 0.0;
}
inline int at(const std::vector<int>& values, int index) { return index >= 0 && static_cast<std::size_t>(index) < values.size() ? values[static_cast<std::size_t>(index)] : 0; }

inline Vec add(const Vec& a, const Vec& b, double scale = 1) { return {a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale}; }
inline double length_of(const Vec& a) { return dhypot(a.x, a.y, a.z); }
inline Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec normalize(const Vec& a, const Vec& fallback = {0, 1, 0}) {
  const double length = length_of(a);
  return length < 1e-9 ? fallback : Vec{a.x / length, a.y / length, a.z / length};
}
Vec rotate(const Vec& v, const Vec& axis, double angle);
Vec perpendicular(const Vec& a);

/** What slots hang from: how many nodes, each one's heading, and whether the tree is a palm. */
struct SlotSource {
  int count = 0;
  bool palm = false;
  std::function<Vec(int)> heading;
};
LeafSlots leaf_slots(const SlotSource& source, double per_node, double spread, double hang, std::uint32_t seed, const std::function<bool(int)>& eligible);

}  // namespace keel::tree
