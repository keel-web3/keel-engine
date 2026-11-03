// A shape node meshed by keel_shapes, as an asset like any recipe's: one part, the hull's colour. [private]
#include <algorithm>
#include <cmath>
#include "keel/shapes.hpp"
#include "keel/shapes_json.hpp"
#include "viewport.hpp"

namespace {

/** How a pick names the part: sphere(radius: 0.5), or the op round its parts. */
std::string nameOf(const keel::shapes::Node& n) {
  using keel::shapes::Op;
  if (n.op == Op::none) {
    const auto& def = keel::shapes::shape(n.shape);
    const auto p = keel::shapes::params_of(n);
    std::string out = n.shape + "(";
    for (size_t i = 0; i < def.params.size(); i++) {
      char b[48];
      snprintf(b, sizeof b, "%s%s: %g", i ? ", " : "", def.params[i].key.c_str(), p[i]);
      out += b;
    }
    if (n.facets) out += (def.params.empty() ? "" : ", ") + std::string("sides: ") + std::to_string((int)std::lround(n.facets->sides));
    return out + ")";
  }
  std::string out = n.op == Op::union_ ? "union(" : n.op == Op::smooth ? "smooth(" : n.op == Op::cut ? "cut(" : "intersect(";
  for (size_t i = 0; i < n.parts.size(); i++) out += (i ? ", " : "") + nameOf(n.parts[i]);
  return out + ")";
}

}  // namespace

// The request is the whole JSON line: {"cmd":"asset.shape","key":...,"node":{...},"detail":4}.
std::shared_ptr<Asset> shapeAsset(const std::string& line, std::string& error) {
  try {
    const keel::json::Value req = keel::json::parse(line);
    const keel::shapes::Node node = keel::shapes::node_of(req["node"]);
    const keel::json::Value* d = req.find("detail");
    const keel::shapes::Mesh m = keel::shapes::mesh_of(node, d && d->is_number() ? d->as_number() : 4.0);
    auto a = std::make_shared<Asset>();
    a->key = req["key"].as_string();
    a->prefix = nameOf(node);
    a->parts.push_back({0, "surface"});
    a->colours = {0.78f, 0.75f, 0.70f, 0.6f, 0.58f, 0.55f, 0.5f, 0.8f, 1.f}; // clay, so its form reads under the sun
    a->matte = true;
    a->art.reserve(m.indices.size() * 8);
    for (uint32_t i : m.indices) {
      const float* p = &m.positions[i * 3];
      const float* nn = &m.normals[i * 3];
      a->art.insert(a->art.end(), {p[0], p[1], p[2], nn[0], nn[1], nn[2], 0.f, 0.f});
    }
    if (a->art.empty()) { error = a->prefix + " has no surface"; return nullptr; }
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t v = 0; v < a->art.size(); v += 8) for (int k = 0; k < 3; k++) {
      lo[k] = std::min(lo[k], a->art[v + k]);
      hi[k] = std::max(hi[k], a->art[v + k]);
    }
    a->bounds = {lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]};
    return a;
  } catch (const std::exception& e) {
    error = e.what();
    return nullptr;
  }
}
