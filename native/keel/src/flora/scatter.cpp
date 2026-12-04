// Where plants grow, a jittered grid thinned by a density: packages/flora/src/scatter.ts.
#include <cmath>
#include <stdexcept>

#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/plain.hpp"

namespace keel::flora {

double hash3(double a, double b, double c) {
  std::uint32_t h = (js::to_uint32(a) * 0x27d4eb2du) ^ (js::to_uint32(b) * 0x165667b1u) ^ (js::to_uint32(c) * 0x9e3779b1u);
  h = (h ^ (h >> 15)) * 0x85ebca6bu;
  h = (h ^ (h >> 13)) * 0xc2b2ae35u;
  return (h ^ (h >> 16)) / 4294967296.0;
}

ScatterSteps::ScatterSteps(ScatterSpec spec) : spec_(std::move(spec)) {
  if (!(spec_.spacing > 0)) throw std::range_error("Scatter spacing must be positive.");
  cols_ = std::ceil((spec_.bounds[2] - spec_.bounds[0]) / spec_.spacing);
  rows_ = std::ceil((spec_.bounds[3] - spec_.bounds[1]) / spec_.spacing);
  if (cols_ * rows_ > 4000000) throw std::range_error("Scatter would test more than 4 million cells.");
}

bool ScatterSteps::step() {
  if (!(j_ < rows_) || !(static_cast<double>(out_.size()) < spec_.limit)) return false;
  const auto [x0, z0, x1, z1] = spec_.bounds;
  const double seed = spec_.seed, spacing = spec_.spacing, jitter = spec_.jitter, j = j_;
  for (int ii = 0; ii < cols_ && static_cast<double>(out_.size()) < spec_.limit; ii += 1) {
    const double i = ii;
    const double x = x0 + (i + 0.5 + (hash3(i, j, seed) - 0.5) * jitter) * spacing;
    const double z = z0 + (j + 0.5 + (hash3(i, j, seed + 101) - 0.5) * jitter) * spacing;
    if (x > x1 || z > z1) continue;
    const double keep = hash3(i, j, seed + 211);
    if (spec_.density && keep >= spec_.density(x, z)) continue;
    out_.push_back({x, z, hash3(i, j, seed + 307), hash3(i, j, seed + 401)});
  }
  j_ += 1;
  return j_ < rows_ && static_cast<double>(out_.size()) < spec_.limit;
}

double ScatterSteps::progress() const { return rows_ <= 0 ? 1 : js::min(1, j_ / rows_); }

std::vector<ScatterPoint> ScatterSteps::finish() {
  while (step()) {
  }
  return std::move(out_);
}

std::vector<ScatterPoint> scatter(const ScatterSpec& spec) { return ScatterSteps(spec).finish(); }

Bytes save_scatter(std::span<const ScatterPoint> points) {
  PlainWriter w;
  w.array(std::vector<ScatterPoint>(points.begin(), points.end()));
  return w.take();
}

std::vector<ScatterPoint> load_scatter(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  return r.array<ScatterPoint>();
}

std::optional<std::string> pick_weighted(std::span<const std::pair<std::string, double>> weights, double roll) {
  double total = 0;
  for (const auto& [key, w] : weights) total += js::max(0, w);
  if (total <= 0) return std::nullopt;
  double at = roll * total;
  for (const auto& [key, w] : weights) {
    at -= js::max(0, w);
    if (at < 0) return key;
  }
  return std::nullopt;
}

}  // namespace keel::flora
