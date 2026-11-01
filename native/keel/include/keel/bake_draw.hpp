// What a mesh pass decides before it touches a GPU: draw-mesh.ts's data preparation, mesh-instances.ts's batching rule, bloom.ts's
// has_bloom. plan_mesh_draw takes the draws and a style and returns the shadow casters, the chosen geometry, every submission with
// its per-draw values, the instance table and the bloom rectangle. The renderer in front of it only issues those calls; a frame's
// plan is plain data, made fresh every frame and never saved. The GL calls themselves stay with whichever renderer draws.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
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

/** What bloom.ts works out before its passes: the table of rows, which filter runs, and where each pass is scissored. */
struct BloomPlanInput {
  std::span<const std::shared_ptr<const std::vector<double>>> rows;
  double width = 0, height = 0, reach = 0;
  std::optional<std::array<double, 4>> rect, clip;  // clip: the target's own scissor, kept
  bool cache = true, separable = false;
};
struct BloomPlan {
  bool draws = false;  // false: no pass at all
  std::vector<std::uint8_t> table;  // a row a draw, a texel a slot, 4 bytes a texel
  std::size_t rows = 0;
  bool cached = false, separable = false, scissored = false;
  double radius = 0;
  std::array<double, 4> area{};  // x, y, w, h
  std::array<double, 4> emission{}, horizontal{}, reduction{}, mask{};  // the cached passes' scissors
  std::array<double, 2> mask_size{}, reduced_size{};
};
BloomPlan plan_bloom(const BloomPlanInput& input);

/** Bounded workspace reuse, by size: size-cache.ts. `T` is whatever a renderer keeps per size. */
template <class T>
class SizeCache {
 public:
  using Create = std::function<T(double, double)>;
  using Dispose = std::function<void(T&)>;
  SizeCache(std::size_t capacity, Create create, Dispose dispose) : capacity_(capacity), create_(std::move(create)), dispose_(std::move(dispose)) {}
  T& get(double width, double height) {
    for (std::size_t i = 0; i < entries_.size(); i += 1) if (entries_[i].width == width && entries_[i].height == height) {
      Entry moved = std::move(entries_[i]);
      entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
      entries_.push_back(std::move(moved));
      return entries_.back().value;
    }
    if (entries_.size() >= capacity_ && !entries_.empty()) {
      dispose_(entries_.front().value);
      entries_.erase(entries_.begin());
    }
    entries_.push_back({width, height, create_(width, height)});
    return entries_.back().value;
  }

 private:
  struct Entry {
    double width, height;
    T value;
  };
  std::size_t capacity_;
  Create create_;
  Dispose dispose_;
  std::vector<Entry> entries_;  // oldest first
};

/** One current canvas workspace plus a bounded few for mirrors, bakes and exports: target-cache.ts. */
template <class T>
class TargetCache {
 public:
  using Create = std::function<T(double, double)>;
  using Dispose = std::function<void(T&)>;
  TargetCache(int capacity, Create create, Dispose dispose) : capacity_(capacity), create_(std::move(create)), dispose_(std::move(dispose)) {
    if (capacity < 1) throw std::range_error("At least one auxiliary workspace is required");
  }
  T& get(double width, double height, double primary_width, double primary_height) {
    if (!has_key_ || primary_width != key_w_ || primary_height != key_h_) {
      if (primary_) dispose_(primary_->value);
      primary_.reset();
      key_w_ = primary_width;
      key_h_ = primary_height;
      has_key_ = true;
    }
    if (width == key_w_ && height == key_h_) {
      if (!primary_) {
        const std::size_t at = find(width, height);
        if (at < auxiliary_.size()) {
          primary_ = std::move(auxiliary_[at]);
          auxiliary_.erase(auxiliary_.begin() + static_cast<std::ptrdiff_t>(at));
        } else primary_ = Target{width, height, create_(width, height)};
      }
      return primary_->value;
    }
    const std::size_t at = find(width, height);
    std::optional<Target> target;
    if (at < auxiliary_.size()) {
      target = std::move(auxiliary_[at]);
      auxiliary_.erase(auxiliary_.begin() + static_cast<std::ptrdiff_t>(at));
    } else {
      // Release before allocating: even transient residency respects the limit.
      if (static_cast<int>(auxiliary_.size()) >= capacity_) {
        dispose_(auxiliary_.front().value);
        auxiliary_.erase(auxiliary_.begin());
      }
      target = Target{width, height, create_(width, height)};
    }
    auxiliary_.push_back(std::move(*target));
    return auxiliary_.back().value;
  }
  struct Stats {
    double workspaces = 0, pixels = 0;
  };
  Stats stats() const {
    Stats s;
    if (primary_) s.pixels = primary_->width * primary_->height;
    for (const Target& q : auxiliary_) s.pixels += q.width * q.height;
    s.workspaces = static_cast<double>(auxiliary_.size()) + (primary_ ? 1 : 0);
    return s;
  }

 private:
  struct Target {
    double width, height;
    T value;
  };
  std::size_t find(double width, double height) const {
    for (std::size_t i = 0; i < auxiliary_.size(); i += 1) if (auxiliary_[i].width == width && auxiliary_[i].height == height) return i;
    return auxiliary_.size();
  }
  int capacity_;
  Create create_;
  Dispose dispose_;
  bool has_key_ = false;
  double key_w_ = 0, key_h_ = 0;
  std::optional<Target> primary_;
  std::vector<Target> auxiliary_;  // oldest first
};

}  // namespace keel
