// Bake plans and where baked sprites go: packages/bake/src/plan.ts, atlas.ts, shelf.ts, queue.ts, budget.ts, cache.ts and the CPU
// half of bake.ts (the stand-in camera, thinning, the key colour, trimming, atlases). keel/terrain's ground baker sits on the
// queue and the cache. Drawing a sprite is the host's: render_sprites' GL half isn't here.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "keel/json.hpp"
#include "keel/mesh.hpp"

namespace keel {

/** JavaScript's `${x}` for a number: json::number_text, and NaN and the infinities too. */
std::string js_string(double x);
/** JavaScript's x.toFixed(digits) for digits up to 20: exact, ties away from zero. */
std::string js_to_fixed(double x, int digits);

// ---------------------------------------------------------------- plan.ts

struct ClipSpec {
  std::string name;
  int frames = 1;
  bool loop = false;
};

struct DesignSpec {
  std::string key;
  std::vector<ClipSpec> clips;
  double height = 0, radius = 0;
  bool symmetric = false;
};

struct SpriteJob {
  std::string key, design, clip;
  int frame = 0, direction = 0;
  double angle = 0;
  int w = 0, h = 0;
  double pixels_per_metre = 0, pitch = 0;
  std::string style;
};

struct BakeOptions {
  int directions = 8;
  double pixels_per_metre = 0;
  double pitch = 0.6;
  std::string style;
};

struct BakePlan {
  std::vector<SpriteJob> sprites;
  std::vector<std::pair<std::string, int>> per_design;  // in the order first planned
};

struct SpriteBox {
  int w = 0, h = 0;
};

SpriteBox sprite_box(double height, double radius, double pixels_per_metre, double pitch);
std::string sprite_key(std::string_view design, std::string_view clip, int frame, int dir, int dirs, double pixels_per_metre, double pitch, std::string_view style);
BakePlan plan_bake(std::span<const DesignSpec> designs, const BakeOptions& options);
int direction_for(double yaw, double camera_yaw, int directions);

// ---------------------------------------------------------------- atlas.ts

struct AtlasRect {
  int w = 0, h = 0;
};
struct AtlasPlace {
  int page = 0, x = 0, y = 0;
};
struct AtlasSize {
  int w = 0, h = 0;
};
struct Atlas {
  std::vector<AtlasPlace> places;
  std::vector<AtlasSize> pages;
  double fill = 0;
};
struct PackOptions {
  int size = 2048, pad = 1;
  bool pow2 = false;
};

Atlas pack_atlas(std::span<const AtlasRect> rects, const PackOptions& options = {});

// ---------------------------------------------------------------- shelf.ts

struct ShelfRect {
  int page = 0, x = 0, y = 0, w = 0, h = 0;
};
struct ShelfAtlasOptions {
  int size = 2048, pages = 16, pad = 1;
};

class ShelfAtlas {
 public:
  explicit ShelfAtlas(const ShelfAtlasOptions& options = {});
  int size() const { return size_; }
  int max_pages() const { return max_pages_; }
  int pages() const { return static_cast<int>(pages_.size()); }
  double bytes() const { return static_cast<double>(pages_.size()) * size_ * size_ * 4; }
  double used() const { return used_; }
  std::optional<ShelfRect> alloc(int w, int h);
  void free(const ShelfRect& rect);
  bool fits(int w, int h);
  void clear();

 private:
  struct Shelf {
    int y = 0, h = 0;
    std::vector<int> spans;  // free spans as [x0, x1, x0, x1, ...], sorted
  };
  struct Page {
    std::vector<Shelf> shelves;
    int top = 0;
  };
  int class_of(int h) const;
  std::optional<ShelfRect> find(int w, int ch, bool commit);
  int size_, max_pages_, pad_;
  std::vector<Page> pages_;
  double used_ = 0;
};

// ---------------------------------------------------------------- queue.ts

/** Priorities per design, jobs in queue order: a design's frames come out together. J has `key` and `design`. */
template <class J>
class BakeQueue {
 public:
  void enqueue(std::span<const J> jobs, double priority = 0) {
    for (const J& j : jobs) {
      Bucket& b = bucket(j.design);
      if (priority > b.priority) b.priority = priority;
      if (!keys_.insert(j.key).second) continue;
      b.jobs.push_back(j);
    }
  }
  void prioritise(std::string_view design, double priority) {
    if (Bucket* b = found(design)) b->priority = priority;
  }
  std::vector<J> take(int n) {
    std::vector<J> out;
    while (static_cast<int>(out.size()) < n && !buckets_.empty()) {
      std::size_t best = 0;
      for (std::size_t i = 1; i < buckets_.size(); i += 1) {
        const Bucket& e = buckets_[i];
        if (e.priority > buckets_[best].priority || (e.priority == buckets_[best].priority && e.order < buckets_[best].order)) best = i;
      }
      Bucket& b = buckets_[best];
      const std::size_t count = std::min(static_cast<std::size_t>(n) - out.size(), b.jobs.size());
      for (std::size_t i = 0; i < count; i += 1) {
        keys_.erase(b.jobs[i].key);
        out.push_back(std::move(b.jobs[i]));
      }
      b.jobs.erase(b.jobs.begin(), b.jobs.begin() + static_cast<std::ptrdiff_t>(count));
      if (b.jobs.empty()) buckets_.erase(buckets_.begin() + static_cast<std::ptrdiff_t>(best));
    }
    return out;
  }
  bool has(const std::string& key) const { return keys_.count(key) != 0; }
  std::size_t size() const { return keys_.size(); }
  std::size_t size(std::string_view design) const {
    for (const Bucket& b : buckets_) if (b.design == design) return b.jobs.size();
    return 0;
  }
  /** Drop the jobs that pass: how many went. */
  template <class Which>
  int clear(Which which) {
    int n = 0;
    for (std::size_t i = buckets_.size(); i-- > 0;) {
      Bucket& b = buckets_[i];
      std::vector<J> keep;
      for (J& j : b.jobs) {
        if (which(static_cast<const J&>(j))) { keys_.erase(j.key); n += 1; } else keep.push_back(std::move(j));
      }
      b.jobs = std::move(keep);
      if (b.jobs.empty()) buckets_.erase(buckets_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return n;
  }
  int clear() { return clear([](const J&) { return true; }); }

 private:
  struct Bucket {
    std::string design;
    double priority = -std::numeric_limits<double>::infinity();
    int order = 0;
    std::vector<J> jobs;
  };
  Bucket* found(std::string_view design) {
    for (Bucket& b : buckets_) if (b.design == design) return &b;
    return nullptr;
  }
  Bucket& bucket(const std::string& design) {
    if (Bucket* b = found(design)) return *b;
    Bucket b;
    b.design = design;
    b.order = order_++;
    buckets_.push_back(std::move(b));
    return buckets_.back();
  }
  std::vector<Bucket> buckets_;
  std::unordered_set<std::string> keys_;
  int order_ = 0;
};

// ---------------------------------------------------------------- budget.ts

struct FrameBudgetOptions {
  double frame = 1000.0 / 120, margin = 1.2, floor = 0.75, ceiling = 6, loading = 40;
};

class FrameBudget {
 public:
  explicit FrameBudget(const FrameBudgetOptions& options = {}) : o_(options) {}
  void work(double ms);
  void spent(double ms);
  double slice(bool hidden = false, bool loading = false);
  double cost() const { return cost_; }
  double baking() const { return baking_; }
  double used() const { return used_; }
  double frame() const { return o_.frame; }

 private:
  FrameBudgetOptions o_;
  double cost_ = 0, baking_ = 0, given_ = 0, used_ = 0;
  bool primed_ = false;
};

// ---------------------------------------------------------------- bake.ts

/** A baked sprite: trimmed pixels (RGBA, top row first) and its anchor; depth sprites carry two height bytes a texel. */
struct BakedSprite {
  std::string key;
  int w = 0, h = 0;
  double ax = 0, ay = 0;
  std::vector<std::uint8_t> rgba;
  std::optional<std::vector<std::uint8_t>> heights;
};

struct AtlasPage {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;
  std::optional<std::vector<std::uint8_t>> heights;
};

struct SpriteRect {
  int page = 0, x = 0, y = 0, w = 0, h = 0;
  double ax = 0, ay = 0;
};

struct BakeAtlas {
  std::vector<AtlasPage> pages;
  std::vector<std::pair<std::string, SpriteRect>> sprites;  // sorted by key, as JavaScript sorts strings
  double fill = 0;
};

using V3d = std::array<double, 3>;

struct BakeCamera {
  int width = 0, height = 0;
  V3d eye{}, target{};
  double fov = 0;
  V3d sun{};
  double ox = 0, oy = 0, eps = 0, yaw = 0;
};

struct BakeSize {
  int width = 0, height = 0;
};

struct BakeCameraOptions {
  int margin = 3;
  std::optional<double> distance;
  V3d sun{-0.5, 0.75, 0.45};
};

/** The pixel-changing options of a bake (bakeStyleKey). `style` and `fx` stay JSON, in their key order. */
struct BakeStyle {
  json::Value style;  // null: the default { screen: 4, dither: 0.9, outline: 1 }
  json::Value fx;     // null: []
  V3d sun{-0.5, 0.75, 0.45};
  bool compensate = true;
  std::optional<double> distance;
  std::optional<int> margin;
};

double bake_distance(double pixels_per_metre);
BakeSize bake_size(int w, int h, int margin = 3);
BakeCamera bake_camera(const SpriteJob& job, const BakeCameraOptions& options = {});
BakeWorld thinned(const BakeWorld& world, double eps);
std::uint32_t key_colour_for(std::span<const std::array<int, 3>> colours);
/** `src` holds the picture at (sx, sy) in a src_width-wide RGBA buffer, rows bottom first unless top_down. */
BakedSprite trim_sprite(std::string key, std::span<const std::uint8_t> src, int src_width, int sx, int sy, int w, int h, std::uint32_t key_colour, double ox, double oy, bool top_down = false,
                        std::span<const std::uint8_t> heights = {});
BakeAtlas atlas_of(std::vector<std::shared_ptr<const BakedSprite>> sprites, const PackOptions& pack = {});
std::string bake_style_key(const BakeStyle& style = {});

// ---------------------------------------------------------------- cache.ts

inline constexpr std::string_view kBakeFormat = "keel-bake@1";

struct SavedRow {
  std::string key;
  SpriteRect rect;
};
struct SavedBake {
  std::string format{kBakeFormat};
  std::vector<AtlasPage> pages;
  std::vector<SavedRow> table;
};

/** Sprites held once each by key; a sprite handed back is the pointer that went in. */
class SpriteCache {
 public:
  using Sprite = std::shared_ptr<const BakedSprite>;
  bool has(const std::string& key) const { return map_.count(key) != 0; }
  Sprite get(const std::string& key) const;
  void add(std::span<const Sprite> sprites);
  void add(BakedSprite sprite);
  template <class J>
  std::vector<J> missing(std::span<const J> jobs) const {
    std::vector<J> out;
    std::unordered_set<std::string> seen;
    for (const J& j : jobs) if (!has(j.key) && seen.insert(j.key).second) out.push_back(j);
    return out;
  }
  int drop(const std::function<bool(const std::string&)>& which = {});
  std::size_t size() const { return map_.size(); }
  double bytes() const { return bytes_; }
  BakeAtlas atlas(const PackOptions& pack = {}) const;
  BakeAtlas atlas(std::span<const std::string> keys, const PackOptions& pack = {}) const;
  SavedBake save(const PackOptions& pack = {}) const;
  SavedBake save(std::span<const std::string> keys, const PackOptions& pack = {}) const;
  int load(const SavedBake& saved);

 private:
  std::vector<Sprite> pick(std::span<const std::string> keys) const;
  std::vector<Sprite> all() const;
  std::unordered_map<std::string, Sprite> map_;
  double bytes_ = 0;
};

std::vector<BakedSprite> sprites_of(const SavedBake& saved);
std::vector<std::pair<std::string, SpriteRect>> rects_of(const SavedBake& saved);
std::vector<std::uint8_t> encode_bake(const SavedBake& saved);
SavedBake decode_bake(std::span<const std::uint8_t> bytes);

}  // namespace keel
