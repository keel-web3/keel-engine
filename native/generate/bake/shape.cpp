#include "keel/generate/shape_bake.hpp"
#include "keel/shapes_json.hpp"
#include "keel/generate/levels.hpp"
#include "keel/sha256.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace keel::generate {
namespace {

void validate_vector(const json::Value& field, std::string_view key, std::size_t size) {
  const auto& a = field.as_array();
  if (a.size() != size) throw std::invalid_argument("wrong number of components in " + std::string(key));
  double length2 = 0;
  for (const auto& v : a) {
    const double component = v.as_number();
    if (!std::isfinite(component)) throw std::invalid_argument("non-finite " + std::string(key));
    length2 += component * component;
  }
  if (key == "turn" && std::abs(std::sqrt(length2) - 1) > 0.001) throw std::invalid_argument("turn must be a unit quaternion");
}

void validate_parameter(const shapes::ShapeDef& def, const std::string& name, double n) {
  const auto it = std::find_if(def.params.begin(), def.params.end(), [&](const auto& spec) { return spec.key == name; });
  if (it == def.params.end()) throw std::invalid_argument(def.id + " has no parameter " + name);
  if (!(n >= it->min && n <= it->max) || (it->step && n != std::trunc(n))) throw std::invalid_argument("parameter out of range: " + name);
}

void validate_facets(const json::Value& field) {
  const double sides = field["sides"].as_number();
  if (!(sides >= 3 && sides <= 256 && std::trunc(sides) == sides)) throw std::invalid_argument("facets.sides must be an integer from 3 to 256");
  for (const auto& [name, v] : field.as_object()) {
    if (name == "flat") v.as_bool();
    else if (name == "moves") {
      for (const auto& move : v.as_array()) {
        validate_vector(move["by"], "by", 3);
        const auto point = move["point"].as_number();
        if (!(point >= 0 && point == std::trunc(point))) throw std::invalid_argument("a facet point must be a nonnegative integer");
      }
    } else if (name != "sides") throw std::invalid_argument("unknown facets field: " + name);
  }
}

void validate(const json::Value& value) {
  const bool primitive = value.find("shape") != nullptr;
  if (primitive) shapes::shape(value["shape"].as_string());
  const bool operation = value.find("op") != nullptr;
  if (primitive == operation) throw std::invalid_argument("a node needs either shape or op");
  for (const auto& [key, field] : value.as_object()) {
    if (key == "at" || key == "turn") validate_vector(field, key, key == "at" ? 3 : 4);
    else if (key == "yaw" || key == "scale" || (operation && key == "k")) {
      const double x = field.as_number();
      if (!std::isfinite(x) || (key == "scale" && x <= 0) || (key == "k" && x < 0)) throw std::invalid_argument("invalid " + key);
    } else if (primitive && key == "params") {
      const auto& def = shapes::shape(value["shape"].as_string());
      for (const auto& [name, v] : field.as_object()) validate_parameter(def, name, v.as_number());
    } else if (operation && key == "parts") {
      if (field.as_array().empty()) throw std::invalid_argument("a boolean needs parts");
      for (const auto& child : field.as_array()) validate(child);
    } else if (primitive && key == "facets") validate_facets(field);
    else if (key != "shape" && key != "op") throw std::invalid_argument("unknown shape node field: " + key);
  }
}

shapes::Node parse_shape(const json::Value& source) {
  if (source.is_string()) {
    shapes::Node node;
    node.shape = shapes::shape(source.as_string()).id;
    return node;
  }
  validate(source);
  return shapes::node_of(source);
}

}  // namespace

static shapes::Mesh generate_mesh(const shapes::Node& node, double detail) {
  if (!(detail >= 0 && detail <= shapes::MAX_DETAIL && detail == std::trunc(detail)))
    throw std::invalid_argument("detail must be a whole number from 0 to 6");
  auto mesh = shapes::mesh_of(node, detail);
  for (const auto* values : {&mesh.positions, &mesh.normals}) {
    if (!std::all_of(values->begin(), values->end(), [](float v) { return std::isfinite(v); }))
      throw std::invalid_argument("shape exceeds the mesh coordinate range");
  }
  return mesh;
}

shapes::Mesh build_shape(const json::Value& source, double detail) {
  return generate_mesh(parse_shape(source), detail);
}

BakedShape bake_shape(const json::Value& source, ShapeOutputs outputs, double detail, std::string_view view, int size) {
  if (outputs != ShapeOutputs::glb) {
    if (size < 1 || size > 1024) throw std::invalid_argument("invalid PNG size");
    view_count(view);
  }
  const auto node = parse_shape(source);
  auto mesh = generate_mesh(node, detail);
  if (mesh.indices.empty()) throw std::invalid_argument("the shape has no triangles at this detail");
  BakedShape result{{}, {}, mesh.indices.size() / 3};
  if (outputs != ShapeOutputs::png)
    result.glb = mesh_glb(mesh, node.op == shapes::Op::none ? node.shape : source["op"].as_string());
  if (outputs != ShapeOutputs::glb) result.png = mesh_png(std::move(mesh), view, size);
  return result;
}

std::string add_shape_source(Engine& engine, const json::Value& source) {
  const auto definition = source.is_string() ? json::Value(json::Object{{"shape", source}}) : source;
  const auto node = std::make_shared<const shapes::Node>(parse_shape(definition));
  const auto name = node->op == shapes::Op::none ? node->shape : definition["op"].as_string();
  const std::string id = "shape-" + sha256_hex(json::canonical(definition));
  Source entry;
  entry.defaults = {{"detail", "3"}, {"format", "mesh"}};
  entry.start = [node, name](const Request& r) {
    return once([node, name, r] {
      const auto format = r.arg("format");
      if (!r.path.segments.empty() || (format != "mesh" && format != "glb" && format != "png"))
        throw std::invalid_argument("a shape takes format mesh, glb or png");
      for (const auto& [arg, _] : r.args) {
        if (arg != "detail" && arg != "format" && arg != "$source" && !(format == "png" && (arg == "view" || arg == "size")))
          throw std::invalid_argument("unsupported shape argument: " + arg);
      }
      auto mesh = generate_mesh(*node, r.number("detail"));
      if (format == "glb") return mesh_glb(mesh, name);
      if (format == "png") {
        const double size = r.arg("size").empty() ? 128 : r.number("size");
        if (!(size >= 1 && size <= 1024 && size == std::trunc(size))) throw std::invalid_argument("invalid PNG size");
        return mesh_png(std::move(mesh), r.arg("view").empty() ? "iso" : r.arg("view"), static_cast<int>(size));
      }
      MeshPart part;
      part.positions = std::move(mesh.positions);
      part.normals = std::move(mesh.normals);
      part.indices = std::move(mesh.indices);
      return save_mesh(part);
    });
  };
  engine.add(id, std::move(entry));
  return id;
}

}  // namespace keel::generate
