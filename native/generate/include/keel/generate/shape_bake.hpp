// Headless modeling from the same shape nodes and meshes that a live scene uses.
#pragma once

#include <string_view>

#include "keel/generate/store.hpp"
#include "keel/json.hpp"
#include "keel/shapes.hpp"

namespace keel::generate {

class Engine;

/** Accepts a catalog id or one shape node. Validates the input before calling the live mesher. */
shapes::Mesh build_shape(const json::Value& source, double detail = 3);

/** A standalone, Y-up glTF 2.0 mesh in metres. Preserves authored normals and triangle order. */
Bytes mesh_glb(const shapes::Mesh& mesh, std::string_view name);

/** Rasterise one existing mesh as a transparent PNG view or turntable sheet. Move a temporary mesh to avoid copying it. */
Bytes mesh_png(shapes::Mesh mesh, std::string_view view = "iso", int size = 128);

/** Register an immutable shape definition; its returned content address can be used across scenes and targets. */
std::string add_shape_source(Engine& engine, const json::Value& source);

}  // namespace keel::generate
