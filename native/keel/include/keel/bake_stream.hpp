// The streaming bake: which of every sprite a game's designs can show are baked, where they sit in a live atlas, and what
// to bake next. keel/bake's stream.ts. The stream decides what and in what order: the host bakes and hands sprites back.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "keel/sprite_store.hpp"

namespace keel {

enum class BakeTier : std::uint8_t { main, foreground, background };
std::string_view bake_tier_name(BakeTier tier);

struct TierHints {
  bool player = false;
  std::optional<double> count;
  std::optional<std::string> kind, id;
  std::vector<std::string> tags;
};
using TierSetting = std::variant<std::monostate, double, std::string>;
/** Resolves a setting for a thing: "bake.tier", "bake.weight". `locked` may be empty. */
struct TierSettings {
  std::function<TierSetting(std::string_view key, std::string_view id, std::span<const std::string> tags)> get;
  std::function<bool(std::string_view key, std::string_view id, std::span<const std::string> tags)> locked;
};
struct StreamDesign {
  DesignSpec spec;
  std::optional<BakeTier> tier;
  std::optional<double> weight;
  TierHints hints;
  bool has_hints = false;
  std::optional<double> upscale, max_scale;
};
enum class TierFrom : std::uint8_t { design, settings, inferred };
struct ResolvedTier {
  BakeTier tier = BakeTier::foreground;
  double weight = 0.5;
  TierFrom from = TierFrom::inferred;
};
ResolvedTier infer_tier(const StreamDesign& d, const TierSettings* settings = nullptr);

/** Floats a slot takes in the lookup: x, y, w, h, ax, ay, page, the scale it was baked at (0: nothing), the frame it shows. */
inline constexpr int stream_lut = 9;
/** Ranks: visible now 0-2 by tier, preload and mains 3, mains at the neighbours 4, then signals. */
inline constexpr int rank_visible = 0, rank_preload = 3, rank_main_neighbour = 4, rank_signals = 5, rank_prefetch_from = 17;

struct StreamJob : SpriteJob {
  int slot = 0, rank = 0, epoch = 0;
};
struct PreloadSpec {
  std::vector<BakeTier> full{BakeTier::main};
  bool visible_designs = false, all_frames = false, neighbours = false, visible_clips = true;
  std::optional<std::vector<std::string>> clips;  // empty: all
};
struct SpriteStreamOptions {
  std::vector<StreamDesign> designs;
  std::vector<double> ladder;
  int directions = 8;
  double pitch = 0.6;
  std::function<std::string(const DesignSpec&, double)> style;
  double dwell = 90;
  const TierSettings* settings = nullptr;
  std::function<std::vector<int>(const DesignSpec&, int)> soon_clips;
  double upscale = 2, memory = 256.0 * 1048576;
  int page_size = 2048;
  std::function<void(int pages, int size)> on_pages;
  std::function<void(const ShelfRect&, std::span<const std::uint8_t> rgba, const std::vector<std::uint8_t>* heights)> on_write;
};
struct Progress {
  int done = 0, total = 0;
};
struct StreamStats {
  double view = 0, target = 0, pending = 0;
  int slots = 0;
  std::vector<std::pair<double, int>> baked;
  int in_flight = 0, queued = 0, visible_missing = 0, pages = 0;
  double bytes = 0, used = 0;
  int evictions = 0;
  bool full = false;
  Progress preload;
};

class SpriteStream {
 public:
  explicit SpriteStream(SpriteStreamOptions options);

  // What a frame writes and reads.
  std::vector<std::uint32_t> seen, near;
  std::vector<float> lut;
  std::vector<std::uint8_t> exact;
  std::vector<std::int32_t> base;

  int slots() const { return S_; }
  int designs() const { return D_; }
  const std::vector<double>& ladder() const { return ladder_; }
  std::uint32_t stamp() const { return stamp_; }
  int clip_base(int design, int clip) const;
  int directions(int design) const { return dirs_[static_cast<std::size_t>(design)]; }
  int slot_of(int design, int clip, int frame, int direction) const;
  const ResolvedTier& tier_of(int design) const { return tiers_[static_cast<std::size_t>(design)]; }
  double scale() const { return ladder_[static_cast<std::size_t>(view_)]; }
  double target() const { return ladder_[static_cast<std::size_t>(target_)]; }
  void set_scale(double pixels_per_metre, double now);
  std::uint32_t begin(double now);
  void update(double now);
  std::vector<StreamJob> take(int n, std::optional<int> max_rank = std::nullopt);
  int waiting(std::optional<int> max_rank = std::nullopt) const;
  bool put(const StreamJob& job, const BakedSprite& sprite);
  void cancel(const StreamJob& job);
  bool wanted(const StreamJob& job) const;
  bool resolve();
  int preload(const PreloadSpec& spec = {});
  Progress preloading() const { return {pre_done_, pre_total_}; }
  bool has(int slot, double pixels_per_metre) const;
  int missing_visible() const { return visible_missing_; }
  int backlog() const { return order_len_ - cursor_; }
  StreamStats stats() const;

 private:
  int index_of(double k) const;
  int bucket_of(int si, int s, bool as_target) const;
  bool evict_for(int rank);
  int nearest_frame(int si, int s) const;
  void resolve_slot(int s);
  void touch(int g);
  void touch_all();

  SpriteStreamOptions options_;
  std::vector<double> ladder_;
  int L_ = 0, D_ = 0, S_ = 0, C_ = 0, G_ = 0;
  std::vector<DesignSpec> specs_;
  std::vector<ResolvedTier> tiers_;
  std::vector<std::uint8_t> tier_, wsub_, dirs_, slot_dir_, group_dirty_;
  std::vector<float> up_;
  std::vector<std::int16_t> top_scale_;
  std::vector<std::int32_t> clip_start_, clip_off_, slot_design_, slot_clip_, slot_group_, cap_slots_, baked_count_;
  std::vector<std::uint16_t> clip_frames_, slot_frame_;
  std::vector<int> group_first_, group_frames_, group_stride_, dirty_groups_;
  std::vector<std::vector<int>> soon_;
  std::vector<std::vector<std::uint8_t>> state_, pre_;
  std::vector<std::vector<float>> rects_;
  std::vector<std::vector<std::uint16_t>> group_baked_;
  std::vector<std::vector<double>> bytes_of_;
  std::vector<std::vector<std::uint32_t>> used_at_;
  std::vector<std::vector<SpriteBox>> boxes_;
  std::vector<std::vector<std::string>> styles_;
  std::vector<std::int8_t> lut_src_;
  std::vector<std::uint32_t> group_vis_, near_group_, clip_vis_, soon_vis_;
  std::vector<std::vector<int>> pref_;
  ShelfAtlas atlas_;
  int pages_seen_ = 0, epoch_ = 0;
  std::uint32_t stamp_ = 1;
  int view_ = 0, target_ = 0, pending_ = 0;
  double changed_at_ = 0;
  bool started_ = false, dirty_ = true, dirty_all_ = true, full_ = false;
  int in_flight_ = 0, evictions_ = 0, visible_missing_ = 0, pre_total_ = 0, pre_done_ = 0;
  std::vector<std::int32_t> order_, tmp_pair_;
  std::vector<std::uint8_t> order_rank_;
  std::vector<std::uint16_t> tmp_bucket_;
  std::vector<std::int32_t> counts_;
  int order_len_ = 0, cursor_ = 0;
};

}  // namespace keel
