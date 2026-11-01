// packages/road/src/graph.ts.
#include <limits>
#include <map>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "keel/road.hpp"

namespace keel {
namespace {

constexpr std::string_view kNames[] = {"highway", "arterial", "street", "alley", "ramp", "freeway"};
constexpr RoadRule kRules[] = {{7.4, 2}, {7.3, 2}, {4.5, 1}, {2.5, 1}, {3.6, 1}, {11.1, 3}};

}  // namespace

std::string_view name_of(RoadClass cls) { return kNames[static_cast<int>(cls)]; }
std::optional<RoadClass> road_class_named(std::string_view name) {
  for (int i = 0; i < 6; ++i) {
    if (kNames[i] == name) return static_cast<RoadClass>(i);
  }
  return std::nullopt;
}
RoadRule rule_of(RoadClass cls) { return kRules[static_cast<int>(cls)]; }

RoadGraph road_graph(std::vector<RoadNode> nodes, std::span<const EdgeSpec> specs) {
  std::map<int, std::size_t> by_id;
  for (std::size_t i = 0; i < nodes.size(); ++i) by_id[nodes[i].id] = i;
  RoadGraph g;
  g.at.resize(nodes.size());
  for (std::size_t n = 0; n < specs.size(); ++n) {
    const EdgeSpec& e = specs[n];
    const int id = static_cast<int>(n);
    const RoadRule rule = rule_of(e.cls);
    const double half = e.half.value_or(rule.min_half);
    if (half < rule.min_half) throw std::runtime_error("A " + std::string(name_of(e.cls)) + " is narrower than its class; edge " + std::to_string(id) + ".");
    const auto ia = by_id.find(e.a), ib = by_id.find(e.b);
    if (ia == by_id.end() || ib == by_id.end()) throw std::runtime_error("Edge " + std::to_string(id) + " joins a node that isn't there.");
    g.at[ia->second].push_back(id);
    if (ib->second != ia->second) g.at[ib->second].push_back(id);
    g.edges.push_back({id, e.a, e.b, e.cls, e.path, half, e.lanes.value_or(rule.lanes), e.one_way, e.bridge});
  }
  const double inf = std::numeric_limits<double>::infinity();
  g.bounds = {inf, inf, -inf, -inf};
  for (const RoadEdge& e : g.edges) {
    const auto b = bounds_of(*e.path);
    g.bounds[0] = js::min(g.bounds[0], b[0] - e.half);
    g.bounds[1] = js::min(g.bounds[1], b[1] - e.half);
    g.bounds[2] = js::max(g.bounds[2], b[2] + e.half);
    g.bounds[3] = js::max(g.bounds[3], b[3] + e.half);
  }
  g.nodes = std::move(nodes);
  return g;
}

RoadGraph loop_graph(std::shared_ptr<const Path> path, RoadClass cls, std::optional<double> half) {
  std::vector<RoadNode> nodes{{0, path->x[0], path->z[0]}};
  EdgeSpec e;
  e.cls = cls;
  e.path = std::move(path);
  e.half = half;
  return road_graph(std::move(nodes), std::span<const EdgeSpec>(&e, 1));
}

std::vector<RoadPart> road_parts(const RoadGraph& g) {
  std::vector<RoadPart> out;
  std::map<RoadClass, int> seen;
  for (const RoadEdge& e : g.edges) {
    out.push_back({std::string(name_of(e.cls)) + "[" + std::to_string(seen[e.cls]++) + "]", e.bridge ? "bridge" : "road", e.id, e.a, e.b, e.path->length});
  }
  return out;
}

}  // namespace keel
