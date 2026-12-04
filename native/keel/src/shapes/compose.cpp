// packages/shapes/src/compose.ts: shapes placed and combined.
#include <stdexcept>

#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {
namespace {

bool is_shape(const Node& node) { return node.op == Op::none; }

struct Frame {
  Quat q;
  V3 at;
  double s;
  bool identity;
};
Frame frame_of(const Node& p) {
  const Quat q = quat_of(p);
  const V3 at = p.at.value_or(V3{0, 0, 0});
  const double s = p.scale.value_or(1);
  return {q, at, s, q[3] == 1 && at[0] == 0 && at[1] == 0 && at[2] == 0 && s == 1};
}

const char* op_name(Op op) {
  switch (op) {
    case Op::union_: return "union";
    case Op::smooth: return "smooth";
    case Op::cut: return "cut";
    case Op::intersect: return "intersect";
    case Op::none: break;
  }
  return "shape";
}

Field combine(Op op, std::vector<Field> parts, double k) {
  switch (op) {
    case Op::union_:
      return [parts](double x, double y, double z) {
        double d = js::INF;
        for (const Field& f : parts) d = js::min(d, f(x, y, z));
        return d;
      };
    case Op::smooth:
      return [parts, k](double x, double y, double z) {
        double d = parts[0](x, y, z);
        for (std::size_t i = 1; i < parts.size(); i += 1) d = sd::smooth_union(d, parts[i](x, y, z), k);
        return d;
      };
    case Op::cut:
      return [parts](double x, double y, double z) {
        double d = parts[0](x, y, z);
        for (std::size_t i = 1; i < parts.size(); i += 1) d = sd::cut(d, parts[i](x, y, z));
        return d;
      };
    case Op::intersect:
    case Op::none:
      break;
  }
  return [parts](double x, double y, double z) {
    double d = parts[0](x, y, z);
    for (std::size_t i = 1; i < parts.size(); i += 1) d = sd::intersect(d, parts[i](x, y, z));
    return d;
  };
}

Mesh place(Mesh mesh, const Frame& f) {
  if (f.identity) return mesh;
  for (std::size_t i = 0; i < mesh.positions.size(); i += 3) {
    const V3 p = rotate(f.q, {mesh.positions[i] * f.s, mesh.positions[i + 1] * f.s, mesh.positions[i + 2] * f.s});
    const V3 n = rotate(f.q, {mesh.normals[i], mesh.normals[i + 1], mesh.normals[i + 2]});
    for (int k = 0; k < 3; k += 1) {
      mesh.positions[i + k] = static_cast<float>(p[k] + f.at[k]);
      mesh.normals[i + k] = static_cast<float>(n[k]);
    }
  }
  return mesh;
}

Bounds facet_bounds(const Node& node, const V3& h) {
  Bounds b = {{-h[0], -h[1], -h[2]}, h};
  for (const V3& p : facet_points(node)) {
    for (int i = 0; i < 3; i += 1) {
      b.min[i] = js::min(b.min[i], p[i]);
      b.max[i] = js::max(b.max[i], p[i]);
    }
  }
  return b;
}

}  // namespace

Quat quat_of(const Node& p) {
  const Quat t = p.turn.value_or(Quat{0, 0, 0, 1});
  if (!p.yaw || *p.yaw == 0 || std::isnan(*p.yaw)) return t;
  const double s = js::sin(*p.yaw / 2), c = js::cos(*p.yaw / 2);
  // (yaw after turn: q = qYaw * qTurn)
  return {c * t[0] + s * t[2], c * t[1] + s * t[3], c * t[2] - s * t[0], c * t[3] - s * t[1]};
}

V3 rotate(const Quat& q, const V3& v, bool inverse) {
  const double qx = inverse ? -q[0] : q[0], qy = inverse ? -q[1] : q[1], qz = inverse ? -q[2] : q[2], qw = q[3];
  const double x = v[0], y = v[1], z = v[2];
  const double tx = 2 * (qy * z - qz * y), ty = 2 * (qz * x - qx * z), tz = 2 * (qx * y - qy * x);
  return {x + qw * tx + (qy * tz - qz * ty), y + qw * ty + (qz * tx - qx * tz), z + qw * tz + (qx * ty - qy * tx)};
}

Params params_of(const Node& node) { return shape_params(node.shape, node.params); }

Field sdf_of(const Node& node) {
  const Frame f = frame_of(node);
  Field local;
  if (is_shape(node)) {
    const ShapeDef* def = &shape(node.shape);
    Params p = params_of(node);
    if (def->prepare_sdf) local = def->prepare_sdf(p);
    else local = [def, p = std::move(p)](double x, double y, double z) { return def->sdf(p, x, y, z); };
  } else {
    std::vector<Field> parts;
    for (const Node& part : node.parts) parts.push_back(sdf_of(part));
    if (parts.empty()) throw std::range_error(std::string("A ") + op_name(node.op) + " needs parts");
    local = combine(node.op, std::move(parts), node.k.value_or(0.1));
  }
  if (f.identity) return local;
  return [f, local](double x, double y, double z) {
    const V3 l = rotate(f.q, {(x - f.at[0]) / f.s, (y - f.at[1]) / f.s, (z - f.at[2]) / f.s}, true);
    return local(l[0], l[1], l[2]) * f.s;
  };
}

Bounds bounds_of(const Node& node) {
  Bounds local;
  if (is_shape(node)) {
    const V3 h = shape(node.shape).half(params_of(node));
    local = node.facets && !node.facets->moves.empty() ? facet_bounds(node, h) : Bounds{{-h[0], -h[1], -h[2]}, h};
  } else {
    std::vector<Bounds> parts;
    for (const Node& part : node.parts) parts.push_back(bounds_of(part));
    // (The TypeScript reduces with no start: a node with no parts throws there too.)
    if (parts.empty()) throw std::range_error("Reduce of empty array with no initial value");
    if (node.op == Op::cut) {
      local = parts[0];
    } else if (node.op == Op::intersect) {
      local = parts[0];
      for (std::size_t p = 1; p < parts.size(); p += 1) {
        for (int i = 0; i < 3; i += 1) {
          local.min[i] = js::max(local.min[i], parts[p].min[i]);
          local.max[i] = js::min(local.max[i], parts[p].max[i]);
        }
      }
    } else {
      const double grow = node.op == Op::smooth ? node.k.value_or(0.1) * 0.25 : 0;
      local = parts[0];
      for (std::size_t p = 1; p < parts.size(); p += 1) {
        for (int i = 0; i < 3; i += 1) {
          local.min[i] = js::min(local.min[i], parts[p].min[i]);
          local.max[i] = js::max(local.max[i], parts[p].max[i]);
        }
      }
      for (int i = 0; i < 3; i += 1) {
        local.min[i] = local.min[i] - grow;
        local.max[i] = local.max[i] + grow;
      }
    }
  }
  const Frame f = frame_of(node);
  if (f.identity) return local;
  Bounds out = {{js::INF, js::INF, js::INF}, {-js::INF, -js::INF, -js::INF}};
  for (int c = 0; c < 8; c += 1) {
    const V3 corner = {(c & 1 ? local.max[0] : local.min[0]) * f.s, (c & 2 ? local.max[1] : local.min[1]) * f.s, (c & 4 ? local.max[2] : local.min[2]) * f.s};
    const V3 p = rotate(f.q, corner);
    for (int i = 0; i < 3; i += 1) {
      out.min[i] = js::min(out.min[i], p[i] + f.at[i]);
      out.max[i] = js::max(out.max[i], p[i] + f.at[i]);
    }
  }
  return out;
}

Mesh merge_meshes(const std::vector<Mesh>& meshes) {
  Mesh out;
  for (const Mesh& m : meshes) {
    const auto v = static_cast<std::uint32_t>(out.positions.size() / 3);
    out.positions.insert(out.positions.end(), m.positions.begin(), m.positions.end());
    out.normals.insert(out.normals.end(), m.normals.begin(), m.normals.end());
    for (const std::uint32_t i : m.indices) out.indices.push_back(i + v);
  }
  return out;
}

Mesh mesh_of(const Node& node, std::optional<double> detail_in, std::optional<double> cell) {
  const double detail = js::max(0, js::min(MAX_DETAIL, js::round(detail_in.value_or(3))));
  const Frame f = frame_of(node);
  if (is_shape(node)) {
    // (A facetted shape keeps its own sides at every distance: its look is authored, not a level of detail.)
    const ShapeDef& def = shape(node.shape);
    const Params p = params_of(node);
    return place(node.facets ? facet_mesh(def.mesh(p, Detail::exact(node.facets->sides)), *node.facets) : def.mesh(p, Detail::level(detail)), f);
  }
  if (node.op == Op::union_) {
    // (A plain union keeps each part's own triangles: exact, and far cheaper than meshing the field.)
    const std::optional<double> inner = cell ? std::optional<double>(*cell / node.scale.value_or(1)) : std::nullopt;
    std::vector<Mesh> meshes;
    for (const Node& part : node.parts) meshes.push_back(mesh_of(part, detail, inner));
    return place(merge_meshes(meshes), f);
  }
  const Bounds b = bounds_of(node);
  double size = -js::INF;
  for (int i = 0; i < 3; i += 1) size = js::max(size, b.max[i] - b.min[i]);
  return surface_nets(sdf_of(node), b.min, b.max, cell.value_or(size / (12 + detail * 10)));
}

std::vector<V3> facet_points(const Node& node, std::optional<double> sides) {
  const double n = sides ? *sides : node.facets ? node.facets->sides : 8;
  return moved_points(weld(shape(node.shape).mesh(params_of(node), Detail::exact(n))), node.facets ? node.facets->moves : std::vector<PointMove>{});
}

int detail_for(double size, double pixels_per_metre) {
  const double px = size * pixels_per_metre;
  static constexpr double STEPS[] = {8, 24, 64, 160, 400, 1000};
  for (int level = 0; level < 6; level += 1) if (px < STEPS[level]) return level;
  return MAX_DETAIL;
}

}  // namespace keel::shapes
