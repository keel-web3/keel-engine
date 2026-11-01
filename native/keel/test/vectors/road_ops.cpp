// The ops behind packages/road: vectors/tools/road-ops.ts, op for op. Chunks are asked for in reverse and paths and chunks go
// through save and load, so an answer that matches shows both.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/road.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::vector<double> numbers(const Value& v) {
  std::vector<double> out;
  for (const Value& x : v.as_array()) out.push_back(x.as_number());
  return out;
}
Path path_of(const Value& l) {
  PathOptions o;
  if (const Value* x = l.find("closed")) o.closed = x->as_bool();
  if (const Value* x = l.find("per")) o.per = static_cast<int>(x->as_number());
  if (const Value* x = l.find("smooth")) o.smooth = static_cast<int>(x->as_number());
  const std::vector<double> xs = numbers(l["xs"]), zs = numbers(l["zs"]);
  return load_path(save_path(path_through(xs, zs, o)));
}
std::shared_ptr<const RoadGraph> graph_of(const std::string& token) {
  const Value g = json::parse(s_of(token));
  const auto& edges = g["edges"].as_array();
  const auto cls = [](const Value& e) { return *road_class_named(e["cls"].as_string()); };
  if (edges.size() == 1) {
    const Value& e = edges[0];
    const Value* closed = e["path"].find("closed");
    if (closed && closed->as_bool()) {
      const Value* half = e.find("half");
      return std::make_shared<RoadGraph>(loop_graph(std::make_shared<Path>(path_of(e["path"])), cls(e), half ? std::optional<double>(half->as_number()) : std::nullopt));
    }
  }
  std::vector<RoadNode> nodes;
  for (const Value& n : g["nodes"].as_array()) nodes.push_back({static_cast<int>(n["id"].as_number()), n["x"].as_number(), n["z"].as_number()});
  std::vector<EdgeSpec> specs;
  for (const Value& e : edges) {
    EdgeSpec x;
    x.a = static_cast<int>(e["a"].as_number());
    x.b = static_cast<int>(e["b"].as_number());
    x.cls = cls(e);
    x.path = std::make_shared<Path>(path_of(e["path"]));
    if (const Value* v = e.find("half")) x.half = v->as_number();
    if (const Value* v = e.find("lanes")) x.lanes = static_cast<int>(v->as_number());
    if (const Value* v = e.find("oneWay")) x.one_way = v->as_bool();
    if (const Value* v = e.find("bridge")) x.bridge = v->as_bool();
    specs.push_back(std::move(x));
  }
  return std::make_shared<RoadGraph>(road_graph(std::move(nodes), specs));
}

Tokens path_op(const Tokens& in) {
  const Path p = path_of(json::parse(s_of(in.at(0))));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const auto b = bounds_of(p);
  std::vector<double> out;
  for (unsigned long long i = 0; i < u(in.at(2)); ++i) {
    const auto v = take<3>(r);
    const double x = b[0] + (b[2] - b[0]) * (v[0] * 1.4 - 0.2), z = b[1] + (b[3] - b[1]) * (v[1] * 1.4 - 0.2);
    int hint = -1;
    if (v[2] >= 0.5) hint = static_cast<int>(std::floor(r() * p.length));
    const PathAt a = locate(p, x, z, hint);
    const auto w = take<2>(r);
    const double s0 = (w[0] - 0.25) * p.length * 2, off = (w[1] - 0.5) * 8;
    const PathPoint q = point_at(p, s0, off);
    for (const double n : {a.s, a.d, static_cast<double>(a.i), q.x, q.z, q.yaw, q.curve, wrap_road_angle(s0)}) out.push_back(n);
  }
  const Path line = straight(b[0], b[1], b[2], b[3]);
  return {u(static_cast<unsigned long long>(p.length)), sha(p.x), sha(p.z), sha(p.yaw), sha(p.curve), sha(out), sha(path_polyline(p, 7)), sha(path_polyline(p, 5, !p.closed)),
          sha(std::vector<double>(b.begin(), b.end())), u(nears_itself(p, 6) ? 1 : 0), u(nears_itself(p, 40, 20, 3) ? 1 : 0), d(tightest(p)), sha(line.yaw), sha(line.curve)};
}

}  // namespace

void add_road_ops(Table& t) {
  t["road.path"] = path_op;
  t["road.graph"] = [](const Tokens& in) {
    const auto g = graph_of(in.at(0));
    std::string at, edges;
    for (std::size_t i = 0; i < g->at.size(); ++i) {
      if (i) at += ";";
      for (std::size_t k = 0; k < g->at[i].size(); ++k) at += (k ? "," : "") + std::to_string(g->at[i][k]);
    }
    for (const RoadEdge& e : g->edges) {
      edges += (e.id ? ";" : "") + std::to_string(e.id) + "|" + std::to_string(e.a) + "|" + std::to_string(e.b) + "|" + std::string(name_of(e.cls)) + "|" + d(e.half) + "|" + std::to_string(e.lanes) + "|" + (e.one_way ? "1" : "0") + "|" + (e.bridge ? "1" : "0");
    }
    return Tokens{s(at), sha(std::vector<double>(g->bounds.begin(), g->bounds.end())), s(edges)};
  };
  t["road.parts"] = [](const Tokens& in) {
    Tokens out;
    for (const RoadPart& p : road_parts(*graph_of(in.at(0)))) out.push_back(s(p.path + "|" + p.kind + "|" + std::to_string(p.id) + "|" + std::to_string(p.a) + "|" + std::to_string(p.b) + "|" + std::to_string(p.samples)));
    return out;
  };
  t["road.chunks"] = [](const Tokens& in) {
    RoadField f(graph_of(in.at(0)));
    std::vector<std::pair<int, int>> list;
    const std::string text = s_of(in.at(1));
    for (std::size_t at = 0; at < text.size();) {
      const std::size_t comma = text.find(',', at), end = std::min(text.find(';', at), text.size());
      list.push_back({std::stoi(text.substr(at, comma - at)), std::stoi(text.substr(comma + 1, end - comma - 1))});
      at = end + 1;
    }
    std::vector<FieldChunk> made(list.size());
    for (std::size_t i = list.size(); i-- > 0;) {
      const auto c = f.chunk(list[i].first, list[i].second);
      if (c != f.chunk(list[i].first, list[i].second)) throw std::runtime_error("a chunk asked for twice isn't one copy");
      made[i] = load_chunk(save_chunk(*c));
    }
    Tokens out;
    for (const FieldChunk& c : made) {
      out.push_back(sha(c.data));
      out.push_back(sha(c.edge));
    }
    return out;
  };
  t["road.at"] = [](const Tokens& in) {
    const auto g = graph_of(in.at(0));
    RoadField f(g);
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
    std::vector<double> out;
    const auto& b = g->bounds;
    for (unsigned long long i = 0; i < u(in.at(2)); ++i) {
      const auto v = take<2>(r);
      if (const auto a = f.at(b[0] + (b[2] - b[0]) * (v[0] * 1.4 - 0.2), b[1] + (b[3] - b[1]) * (v[1] * 1.4 - 0.2))) {
        for (const double n : {static_cast<double>(a->edge), a->d, a->s, a->half, a->curve, a->junction ? 1.0 : 0.0}) out.push_back(n);
      } else {
        out.push_back(-9);
      }
    }
    return Tokens{sha(out)};
  };
  t["road.window"] = [](const Tokens& in) {
    FieldWindowSteps steps(graph_of(in.at(0)), d(in.at(1)), d(in.at(2)), static_cast<int>(u(in.at(3))), static_cast<int>(u(in.at(4))), d(in.at(5)), d(in.at(6)));
    std::vector<double> seen;
    while (steps.step()) seen.push_back(steps.progress());
    const FieldWindow v = steps.finish();
    return Tokens{sha(seen), sha(v.data), sha(v.edge)};
  };
}

}  // namespace keel::vectors
