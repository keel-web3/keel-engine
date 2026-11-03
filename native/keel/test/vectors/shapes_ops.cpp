// The ops behind packages/shapes: vectors/tools/shapes-ops.ts, op for op. A node is read from the JSON the TypeScript
// takes as it is (keel/shapes_json.hpp), so a case shows the two read one model the same way.
#include <cmath>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/shapes.hpp"
#include "keel/shapes_json.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::shapes;

template <typename T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
Tokens mesh_tokens(const Mesh& m) {
  return {u(m.positions.size() / 3), u(m.indices.size() / 3), sha(m.positions), sha(m.normals), sha(m.indices)};
}
void append(Tokens& out, const Tokens& more) { out.insert(out.end(), more.begin(), more.end()); }

Node parse_node(const std::string& token) { return node_of(json::parse(s_of(token))); }

std::vector<double> solid_numbers(const std::vector<Solid>& list) {
  std::vector<double> out;
  for (const Solid& o : list) {
    if (o.kind == Solid::Kind::capsule) {
      out.insert(out.end(), {2, o.a[0], o.a[1], o.a[2], o.b[0], o.b[1], o.b[2], o.r});
    } else {
      const double kind = o.kind == Solid::Kind::box ? 0 : 1;
      out.insert(out.end(), {kind, o.c[0], o.c[1], o.c[2], o.h[0], o.h[1], o.h[2], o.kind == Solid::Kind::wedge ? o.low : 0, o.yaw});
    }
  }
  return out;
}
template <typename F>
std::vector<double> sampled(const F& field, const V3& mid, const V3& half, std::uint32_t seed, unsigned long long count) {
  Draw r = drawer(seed);
  std::vector<double> out;
  for (unsigned long long i = 0; i < count; i += 1) {
    const auto [a, b, c] = take<3>(r);
    out.push_back(field(mid[0] + (a * 2 - 1) * half[0] * 1.5, mid[1] + (b * 2 - 1) * half[1] * 1.5, mid[2] + (c * 2 - 1) * half[2] * 1.5));
  }
  return out;
}
const char* unit_name(Unit unit) { return unit == Unit::m ? "m" : unit == Unit::count ? "count" : "ratio"; }

}  // namespace

void add_shapes_ops(Table& t) {
  t["shapes.schema"] = [](const Tokens& in) {
    const ShapeDef& def = shape(s_of(in[0]));
    Tokens out = {s(def.label), s(def.family), s(def.distance), u(def.params.size())};
    for (const ParamSpec& p : def.params) append(out, {s(p.key), s(p.label), d(p.min), d(p.max), d(p.def), u(static_cast<unsigned long long>(p.step)), s(unit_name(p.unit))});
    return out;
  };
  t["shapes.params"] = [](const Tokens& in) {
    Tokens out;
    for (const double v : shape_params(s_of(in[0]), input_of(json::parse(s_of(in[1]))))) out.push_back(d(v));
    return out;
  };
  t["shapes.sdf"] = [](const Tokens& in) {
    const ShapeDef& def = shape(s_of(in[0]));
    const Params p = shape_params(def.id, input_of(json::parse(s_of(in[1]))));
    const V3 h = def.half(p);
    std::vector<double> out(h.begin(), h.end());
    const auto more = sampled([&](double x, double y, double z) { return def.sdf(p, x, y, z); }, {0, 0, 0}, h, static_cast<std::uint32_t>(u(in[2])), u(in[3]));
    out.insert(out.end(), more.begin(), more.end());
    return Tokens{sha(out)};
  };
  t["shapes.mesh"] = [](const Tokens& in) {
    const ShapeDef& def = shape(s_of(in[0]));
    const Params p = shape_params(def.id, input_of(json::parse(s_of(in[1]))));
    const double n = static_cast<double>(u(in[2]));
    return mesh_tokens(def.mesh(p, u(in[3]) ? Detail::exact(n) : Detail::level(n)));
  };
  t["shapes.node"] = [](const Tokens& in) {
    const Node node = parse_node(in[0]);
    const Bounds b = bounds_of(node);
    V3 mid, half;
    for (int i = 0; i < 3; i += 1) {
      mid[i] = (b.min[i] + b.max[i]) / 2;
      half[i] = (b.max[i] - b.min[i]) / 2;
    }
    Tokens out;
    for (const double v : b.min) out.push_back(d(v));
    for (const double v : b.max) out.push_back(d(v));
    append(out, mesh_tokens(mesh_of(node, static_cast<double>(u(in[1])))));
    out.push_back(sha(sampled(sdf_of(node), mid, half, 7, 400)));
    return out;
  };
  t["shapes.node.cell"] = [](const Tokens& in) { return mesh_tokens(mesh_of(parse_node(in[0]), static_cast<double>(u(in[1])), d(in[2]))); };
  t["shapes.facets"] = [](const Tokens& in) {
    const Node node = parse_node(in[0]);
    const std::vector<V3> points = facet_points(node, static_cast<double>(u(in[1])));
    std::vector<double> flat;
    for (const V3& p : points) flat.insert(flat.end(), p.begin(), p.end());
    return Tokens{u(points.size()), sha(flat), d(node.facets ? reach_of(*node.facets) : 0)};
  };
  t["shapes.solids"] = [](const Tokens& in) {
    const Solids r = solids_of(parse_node(in[0]), d(in[1]));
    return Tokens{u(r.exact ? 1 : 0), u(r.solids.size()), sha(solid_numbers(r.solids))};
  };
  t["shapes.fill"] = [](const Tokens& in) {
    const Voxels v = fill(parse_node(in[0]), d(in[1]));
    const std::vector<Solid> boxes = voxel_boxes(v);
    Tokens out;
    for (const int n : v.size) out.push_back(u(static_cast<unsigned long long>(n)));
    for (const double o : v.origin) out.push_back(d(o));
    append(out, {sha(v.cells), u(boxes.size()), sha(solid_numbers(boxes))});
    return out;
  };
  t["shapes.detail"] = [](const Tokens& in) { return Tokens{u(static_cast<unsigned long long>(detail_for(d(in[0]), d(in[1]))))}; };
  t["shapes.error"] = [](const Tokens& in) {
    try {
      mesh_of(parse_node(in[0]));
      return Tokens{s("ok")};
    } catch (const std::exception& e) {
      return Tokens{s(e.what())};
    }
  };
}

}  // namespace keel::vectors
