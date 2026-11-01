// What flora_ops.cpp reads off a patched material and a field's mesh, for the ops of modules built over flora.
#pragma once

#include "keel/flora.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

Tokens patched(const lit::ShaderPatch& patch, const lit::LitMaterial& material);
Tokens flora_mesh_tokens(const flora::FloraMesh* mesh);

}  // namespace keel::vectors
