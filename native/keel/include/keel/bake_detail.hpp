// A generated thing's meshes at several levels of detail, prepared ahead: analytic capsule candidates (capsule-shader-mesh.ts),
// layered prefixes (lod-mesh.ts), solid errors (solid-lod.ts), the prepared set (shader-mesh-detail.ts), their cost
// (mesh-detail.ts), a pool the owner counts (mesh-pool.ts), crossed cards (cards.ts) and cloud lobes (cloud-lobe.ts).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/mesh.hpp"

namespace keel {

double capsule_surface_error(double radius, int around = 12, int rings = 3);
double capsule_reference_error(const BakeCapsule& c, int around, int rings);
/** Eligible rounded solids as analytic candidates; boxes, wedges and larger or invalid capsules stay original meshes. */
LookMesh capsule_shader_mesh(const BakeWorld& world, double max_error, const LookMeshOptions& options = {});
/** The candidate prepared once with the canonical mesh; no generation at draw time. */
LookMesh automatic_shader_detail(const BakeWorld& world, LookMesh mesh, const LookMeshOptions& options);

struct MeshLayer {
  std::size_t indices = 0, vertices = 0;
};
struct LayeredMesh : LookMesh {
  std::vector<MeshLayer> layers;
};
/** Runs of solids as one mesh, coarsest first: each level is a prefix of the index buffer. */
LayeredMesh layered_mesh(std::span<const BakeWorld> runs, const LookMeshOptions& options = {});
/** The same mesh in interruptible batches. */
class LayeredMeshSteps {
 public:
  LayeredMeshSteps(std::span<const BakeWorld> runs, const LookMeshOptions& options = {});
  bool step();  // false once finished
  LayeredMesh mesh() { return std::move(mesh_); }

 private:
  std::vector<BakeWorld> runs_;
  LookMeshOptions options_, part_;
  std::optional<LookMeshSteps> run_;
  std::size_t at_ = 0;
  std::vector<LookMesh> parts_;
  std::vector<MeshLayer> layers_;
  std::size_t indices_ = 0, vertices_ = 0;
  bool finished_ = false;
  LayeredMesh mesh_;
};
/** Just the first run, keeping the complete recipe's paint coordinates and empty detail levels. */
LayeredMesh coarse_layer_mesh(std::span<const BakeWorld> runs, const LookMeshOptions& options = {});
/** A layered mesh cut to its first `count` runs. */
LookMesh prefix_mesh(const LayeredMesh& mesh, int count);

double solid_size(const BakeBox& solid);
double solid_size(const BakeCapsule& solid);
/** The biggest solid in a world by solid_size: the error of dropping all of it. */
double world_error(const BakeWorld& world);
struct LodSolid {
  int lod = 0, layer = 0;
  std::optional<BakeBox> box;
  std::optional<BakeCapsule> capsule;
};
struct SolidLodTerm {
  double error = 0;
  bool roof = false;
  double roof_y = 0;
};
struct SolidLodStep {
  std::vector<SolidLodTerm> terms;
};
/** Error of dropping levels 0 and 1, roof details apart from street details. */
std::array<SolidLodStep, 2> solid_lod_steps(std::span<const std::vector<LodSolid>> plans, int layer = 0);

struct MeshDetailKeys {
  std::string mesh, lod;
  double error = 0;
  std::optional<std::string> shader;
  double shader_error = 0, shader_max_pixels = 0;
};
/** The owner holds a key: `make` runs only if it isn't held yet. */
using MeshHolder = std::function<std::string(const std::string& key, const std::function<LookMesh()>& make)>;
MeshDetailKeys prepare_mesh_detail(const std::string& key, const std::function<BakeWorld()>& world, const MeshHolder& hold, double chord_error, const LookMeshOptions& options = {});
MeshDetailKeys prepare_shader_mesh_detail(const std::string& key, const std::function<BakeWorld()>& world, const MeshHolder& hold, double chord_error, const LookMeshOptions& options = {});

struct MeshCost {
  double triangles = 0, vertices = 0, geometry_bytes = 0;
};
struct MeshDetailReport {
  MeshCost full;
  std::optional<MeshCost> candidate;
  double triangle_saving = 0, local_error = 0, max_pixels = 0;
  int capsules = 0;
};
MeshDetailReport mesh_detail_report(const LookMesh& mesh);

/** Owner-counted pooling: one geometry key serves many transforms; no eviction, no generation on a hit. */
class MeshPool {
 public:
  /** `upload` gets a mesh when first held and null when released. */
  explicit MeshPool(std::function<void(const std::string& key, const LookMesh* mesh)> upload) : upload_(std::move(upload)) {}
  std::string acquire(const std::string& key, const std::function<LookMesh()>& make);
  void release(const std::string& key);
  void clear();
  struct Stats {
    int meshes = 0, references = 0;
    double prepared_geometry_bytes = 0;
    int shader_candidates = 0;
  };
  Stats stats() const;

 private:
  struct Held {
    std::string key;
    int references = 0;
    double bytes = 0;
    bool shader = false;
  };
  std::function<void(const std::string&, const LookMesh*)> upload_;
  std::vector<Held> held_;  // first-held order
};

enum class CardKind : std::uint8_t { grass, bush, leafy, reed };
struct CardSpot {
  double x = 0, y = 0, z = 0, height = 0;
  std::optional<double> width, yaw;
  std::optional<int> slot;
  std::optional<CardKind> kind;
  std::optional<double> seed;
};
struct CardsOptions {
  int cards = 3;
  std::optional<int> slot;
  std::optional<CardKind> kind;
  double round = 0.7;
  std::optional<Bounds> bounds;
};
/** Spots of crossed cards as one look mesh: each spot its own part, normals leaning out from its middle. */
LookMesh cards_mesh(std::span<const CardSpot> spots, const CardsOptions& options = {});

/** A compact, smoothly shaded cloud lobe: triangles as nine position and nine normal numbers, and a slot. */
void cloud_lobe(double x, double y, double z, double radius, double height, double top, double under,
                const std::function<void(const std::array<double, 9>& positions, const std::array<double, 9>& normals, double slot)>& emit, double turn = 0, double squash = 1);

}  // namespace keel
