// Look meshes: a design's solids -- boxes, wedges and capsules -- as one triangle mesh. KEEL's packages/bake/src/mesh.ts
// (lookMesh, meshBounds, bodySpace, mergeMeshes) and clean-triangles.ts, geometry only: the GLSL and the facade grid (a
// building's metric window cells) are the renderer's, not ported.
//
// Every vertex carries [slot, u, v, part]: its solid's material slot, its surface coordinate (round a capsule and along it,
// across a box's face, as the indexed bake lays them) and which solid it belongs to (for the outline); `bodies` is the point's
// place in the whole thing (x, y, z each 0..1 over the mesh's bounds). The arrays are float32 and the indices uint32, as the
// TypeScript's Float32Array / Uint32Array: everything is computed in double and rounded to float32 once, where the TypeScript
// does, so the bytes match (native/vectors/meshes.json holds them as sha256 digests). Trig is keel::dcos / dsin / dhypot /
// dacos, never std::.
//
// Solids are emitted in the world's order -- boxes, then wedges, then capsules -- and `part` counts them in that order.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace keel {

using Bounds = std::array<double, 6>;  // [minX, minY, minZ, maxX, maxY, maxZ]

/** A box turned about y; a wedge's foot at +z (lo of its height) rising to full height at -z. */
struct BakeBox {
  std::array<double, 3> c{}, h{};
  double yaw = 0;
  int mat = 0;
  bool wedge = false;  // a box listed in `boxes` that is a wedge (BakeBox.kind === "wedge")
  double lo = 0;
  double skin = 0;  // 0: none
  /** A wedge's span across at its full-height end, as fractions of its half width (default [-1, 1]: no taper). */
  std::optional<std::array<double, 2>> top;
};

struct BakeCapsule {
  std::array<double, 3> a{}, b{};
  double r = 0;
  int mat = 0;
};

/** A design posed at one frame: solids at the origin, facing +z. */
struct BakeWorld {
  std::vector<BakeBox> boxes, wedges;
  std::vector<BakeCapsule> capsules;
};

struct LookMesh {
  std::vector<float> positions;  // 3 a vertex
  std::vector<float> normals;    // 3 a vertex
  std::vector<float> attrs;      // [slot, u, v, part] a vertex
  std::vector<float> bodies;     // 3 a vertex, 0..1 over the bounds
  std::vector<std::uint32_t> indices;
  std::size_t vertices() const { return positions.size() / 3; }
};

struct LookMeshOptions {
  /** Segments round a capsule and rings per hemisphere. */
  int around = 12, rings = 3;
  /** Coarsen small capsules to this world-space chord error (0: off); never past around/rings. */
  double chord_error = 0;
  /** The bounds body space is measured over (default: the mesh's own). Every mesh of one thing must share them. */
  std::optional<Bounds> bounds;
};

/** A design's solids as one look mesh. */
LookMesh look_mesh(const BakeWorld& world, const LookMeshOptions& options = {});
/** A mesh's own bounds (over its float32 positions). */
Bounds mesh_bounds(std::span<const float> positions);
/** The bounds of several worlds together, without building their meshes (worldsBounds). */
Bounds worlds_bounds(std::span<const BakeWorld> worlds, const LookMeshOptions& options = {});
/** Each position's place in `b`, 0..1 per axis (bodySpace). */
std::vector<float> body_space(std::span<const float> positions, const Bounds& b);
/** Several meshes as one; parts stay apart (each mesh's part numbers are offset past the previous ones'). */
LookMesh merge_meshes(std::span<const LookMesh> meshes);
/**
 * Remove only collapsed triangles (two corners at the same float32 position on the same part), keeping every vertex and the
 * order of the rest (cleanTriangles). `attrs` is [slot, u, v, part] a vertex.
 */
std::vector<std::uint32_t> clean_triangles(std::span<const float> positions, std::span<const std::uint32_t> indices, std::span<const float> attrs);

}  // namespace keel
