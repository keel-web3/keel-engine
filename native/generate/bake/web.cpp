// A standalone browser/worker module. Return owned typed arrays before the C++ mesh goes out of scope.
#include "keel/generate/shape_bake.hpp"
#include <emscripten/bind.h>
#include <cmath>

namespace {
using emscripten::val;

template<class T> val copy_array(const std::vector<T>& values) {
  return val(emscripten::typed_memory_view(values.size(), values.data())).template call<val>("slice");
}

template<class Work> val checked(Work work) {
  try { return work(); }
  catch (const std::exception& e) { val::global("Error").new_(std::string(e.what())).throw_(); }
}

keel::shapes::Mesh input_mesh(const val& mesh) {
  using emscripten::convertJSArrayToNumberVector;
  for (const auto key : {"positions", "normals", "indices"}) {
    const val type = val::global(std::string_view(key) == "indices" ? "Uint32Array" : "Float32Array");
    if (!mesh[key].instanceof(type)) throw std::invalid_argument(std::string("invalid typed array: ") + key);
  }
  return {convertJSArrayToNumberVector<float>(mesh["positions"]), convertJSArrayToNumberVector<float>(mesh["normals"]),
          convertJSArrayToNumberVector<std::uint32_t>(mesh["indices"])};
}

val mesh_shape(val node, double detail) {
  return checked([&] {
    const auto source = keel::json::parse(val::global("JSON").call<std::string>("stringify", node));
    const auto mesh = keel::generate::build_shape(source, detail);
    val result = val::object();
    result.set("positions", copy_array(mesh.positions));
    result.set("normals", copy_array(mesh.normals));
    result.set("indices", copy_array(mesh.indices));
    return result;
  });
}
val mesh_glb(val mesh, const std::string& name) {
  return checked([&] { return copy_array(keel::generate::mesh_glb(input_mesh(mesh), name)); });
}

val mesh_png(val mesh, const std::string& view, double size) {
  return checked([&] {
    if (!(size >= 1 && size <= 1024 && size == std::trunc(size))) throw std::invalid_argument("invalid PNG size");
    return copy_array(keel::generate::mesh_png(input_mesh(mesh), view, static_cast<int>(size)));
  });
}
}  // namespace

EMSCRIPTEN_BINDINGS(keel_shape_modeling) {
  emscripten::function("meshShape", &mesh_shape);
  emscripten::function("meshGlb", &mesh_glb);
  emscripten::function("meshPng", &mesh_png);
}
