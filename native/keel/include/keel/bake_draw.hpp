// What a mesh pass decides before it touches a GPU: draw-mesh.ts's data preparation, mesh-instances.ts's batching rule, bloom.ts's
// has_bloom. plan_mesh_draw takes the draws and a style and returns the shadow casters, the chosen geometry, every submission with
// its per-draw values, the instance table and the bloom rectangle. The renderer in front of it only issues those calls; a frame's
// plan is plain data, made fresh every frame and never saved. The GL calls themselves stay with whichever renderer draws.
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "keel/bake_view.hpp"
#include "keel/mesh.hpp"

namespace keel {

inline constexpr int kBloomReach = 6, kMeshInstanceLimit = 256;

/** Whether a draw's per-slot bloom row burns at all, on the same quantized alpha the shader reads. */
bool has_bloom(std::span<const double> row);

struct MeshDrawLod {
  std::string mesh;
  double error = 0;
  struct Shader {
    std::string mesh;
    double error = 0, max_pixels = 0;
  };
  std::optional<Shader> shader;
};
/** One thing to draw. Matrix and bloom are shared by reference: land batches merge only on the same object. */
struct MeshDraw {
  std::string mesh;
  std::optional<MeshDrawLod> lod;
  std::shared_ptr<const std::array<double, 16>> matrix;
  double look = 0;
  std::optional<std::array<double, 3>> anchor;
  std::shared_ptr<const std::vector<float>> parts;
  std::shared_ptr<const std::vector<double>> glow, bloom;
  std::optional<double> owner, seam, chunk, light, flash, fade, snow;
  std::optional<std::array<double, 2>> wipe, range;
  std::optional<Bounds> range_bounds;
  bool region_land_batch = false, fade_invert = false, marked = false;
};
/** Adjacent draws that may share an instanced submission. */
bool compatible_mesh_instances(const MeshDraw& a, const MeshDraw& b);

/** The CPU half of a mesh held by a pass: what the plan needs from it. Geometry ids count uploads, candidates after their mesh. */
class MeshTable {
 public:
  explicit MeshTable(bool shader_lod = true) : shader_lod_(shader_lod) {}
  void set(const std::string& key, const LookMesh* mesh);
  void prepare_instances();
  struct Geometry {
    double count = 0, bytes = 0;
    Bounds bounds{};
    PartBounds parts;
    bool analytic = false;
    Bounds analytic_bounds{};
    int candidate = -1;  // this mesh's automatic candidate
    double error = 0, max_pixels = 0;
  };
  const Geometry* find(const std::string& key) const;
  int id_of(const std::string& key) const;
  const Geometry& geometry(int id) const { return all_[static_cast<std::size_t>(id)]; }
  bool analytic_ready() const { return analytic_; }
  bool batch_ready(bool analytic) const { return analytic ? analytic_batch_ : batch_; }
  double held() const { return static_cast<double>(keys_.size()); }

 private:
  int upload(const LookMesh& mesh);
  bool shader_lod_, analytic_ = false, batch_ = false, analytic_batch_ = false, prepared_ = false;
  std::vector<Geometry> all_;
  std::vector<std::pair<std::string, int>> keys_;
};

enum class ShaderLodMode : std::uint8_t { off, automatic, on };
struct MeshPlanStyle {
  bool lod = true, cull = true, mesh_instances = false, shadow_lod = false, region_land_batch = true, shadows = true, shadow_cull = true, weather = false, after = false, bloom_scissor = true;
  ShaderLodMode shader_lod = ShaderLodMode::automatic;
  std::optional<double> shadow_strength, shadow_size;
  double bloom = 3, ambient = 0.16;
  std::optional<V3d> sun;
};
struct MeshPlanStats {
  double drawn = 0, culled = 0, reduced = 0, shader_reduced = 0, submissions = 0, instanced = 0, triangles = 0, shadow_reduced = 0, shadow_drawn = 0, shadow_triangles = 0, bloom_pixels = 0;
};
struct MeshShadowDraw {
  int geometry = 0;
  double offset = 0, count = 0;
  std::shared_ptr<const std::array<double, 16>> matrix;
  std::shared_ptr<const std::vector<float>> parts;  // null: at rest
};
/** One draw call of the G-buffer pass and the per-draw values it sends. */
struct MeshSubmission {
  int geometry = 0, instances = 1;
  double offset = 0, count = 0;
  bool analytic = false;
  std::optional<Bounds> analytic_bounds;
  std::shared_ptr<const std::array<double, 16>> model;  // null: in the instance table
  std::array<double, 2> snap{}, anchor{}, wipe{};
  double look = 0, draw = 0, owner = 0, chunk = 1, marked = 0, snow = 0;
  std::array<double, 4> fx{};
  std::shared_ptr<const std::vector<double>> glow;
  std::shared_ptr<const std::vector<float>> parts;
  std::size_t batch_at = 0;  // into MeshPlan::batch, 24 floats an instance
};
struct MeshPlan {
  MeshPlanStats stats;
  bool empty = false;  // nothing visible and no after pass: only an explicit clear happens
  Projection view;
  V3d sun{};
  std::optional<std::array<float, 16>> sun_matrix;
  double shadow_k = 0;
  std::vector<MeshShadowDraw> shadows;
  std::vector<MeshSubmission> submissions;
  std::vector<float> batch;
  double chunk_max = 1;
  std::optional<std::array<double, 4>> bloom_rect;  // left, bottom, width, height; none: the whole picture
  std::vector<std::shared_ptr<const std::vector<double>>> bloom_rows;
};
MeshPlan plan_mesh_draw(const MeshTable& table, const Projection& view, std::span<const MeshDraw> draws, const MeshPlanStyle& style, double width, double height);
MeshPlan plan_mesh_draw(const MeshTable& table, const PixelView& view, std::span<const MeshDraw> draws, const MeshPlanStyle& style, double width, double height);

}  // namespace keel
