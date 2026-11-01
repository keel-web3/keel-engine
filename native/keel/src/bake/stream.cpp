// keel/bake's stream.ts: the sprite stream. Every step keeps the TS order: which sprite is baked next is the vector.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/bake_stream.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"

namespace keel {
namespace {

constexpr int ranks = 23, subs = 16;
std::atomic<int> streams{0};
template <class T>
std::size_t z(T i) { return static_cast<std::size_t>(i); }

std::optional<BakeTier> as_tier(const TierSetting& v) {
  const auto* s = std::get_if<std::string>(&v);
  if (!s) return std::nullopt;
  if (*s == "main") return BakeTier::main;
  if (*s == "foreground") return BakeTier::foreground;
  if (*s == "background") return BakeTier::background;
  return std::nullopt;
}
std::optional<double> weight_of(const TierSetting& v) {
  const auto* x = std::get_if<double>(&v);
  if (!x || !std::isfinite(*x)) return std::nullopt;
  return js::max(0.0, js::min(1.0, *x));
}

}  // namespace

std::string_view bake_tier_name(BakeTier tier) { return tier == BakeTier::main ? "main" : tier == BakeTier::foreground ? "foreground" : "background"; }

ResolvedTier infer_tier(const StreamDesign& d, const TierSettings* settings) {
  const std::string_view id = d.has_hints && d.hints.id ? std::string_view(*d.hints.id) : std::string_view(d.spec.key);
  const std::span<const std::string> tags = d.hints.tags;
  const TierSetting set_tier = settings && settings->get ? settings->get("bake.tier", id, tags) : TierSetting{};
  const TierSetting set_weight = settings && settings->get ? settings->get("bake.weight", id, tags) : TierSetting{};
  const std::optional<BakeTier> tier = as_tier(set_tier);
  const std::optional<double> sw = weight_of(set_weight);
  const double w = sw ? *sw : d.weight ? *d.weight : 0.5;
  if (tier && settings && settings->locked && settings->locked("bake.tier", id, tags)) return {*tier, w, TierFrom::settings};
  if (d.tier) return {*d.tier, d.weight ? *d.weight : sw ? *sw : 0.5, TierFrom::design};
  if (tier) return {*tier, w, TierFrom::settings};
  const TierHints& h = d.hints;
  bool still = d.spec.symmetric;
  if (still) for (const ClipSpec& c : d.spec.clips) if (c.frames > 1) still = false;
  const bool prop = h.kind && (*h.kind == "prop" || *h.kind == "ambient");
  const BakeTier t = h.player || (h.count && *h.count == 1 && !prop) ? BakeTier::main : prop || still ? BakeTier::background : BakeTier::foreground;
  return {t, w, TierFrom::inferred};
}

SpriteStream::SpriteStream(SpriteStreamOptions o) : options_(std::move(o)), ladder_(options_.ladder), atlas_([&] {
  ShelfAtlasOptions a;
  const double page_bytes = static_cast<double>(options_.page_size) * options_.page_size * 4;
  a.size = options_.page_size;
  a.pages = static_cast<int>(js::max(1.0, std::floor(options_.memory / page_bytes)));
  return a;
}()) {
  bool good = !ladder_.empty();
  for (std::size_t i = 0; i < ladder_.size(); i += 1) if (!(ladder_[i] > 0) || (i > 0 && ladder_[i] <= ladder_[i - 1])) good = false;
  if (!good) throw std::range_error("The ladder: positive scales, ascending.");
  L_ = static_cast<int>(ladder_.size());
  D_ = static_cast<int>(options_.designs.size());
  const auto& list = options_.designs;
  for (const StreamDesign& d : list) {
    specs_.push_back(d.spec);
    tiers_.push_back(infer_tier(d, options_.settings));
    tier_.push_back(static_cast<std::uint8_t>(tiers_.back().tier));
    wsub_.push_back(static_cast<std::uint8_t>(3 - static_cast<int>(js_round(tiers_.back().weight * 3))));
    up_.push_back(static_cast<float>(d.upscale ? *d.upscale : options_.upscale));
    if (!d.max_scale) top_scale_.push_back(32767);
    else {
      int t = -1;
      for (int i = 0; i < L_; i += 1) if (ladder_[z(i)] <= *d.max_scale + 1e-9) t = i;
      top_scale_.push_back(static_cast<std::int16_t>(std::max(0, t)));
    }
    dirs_.push_back(static_cast<std::uint8_t>(d.spec.symmetric ? 1 : options_.directions));
  }

  // The layout: design -> clips -> frames -> directions.
  base.assign(z(D_) + 1, 0);
  clip_start_.assign(z(D_) + 1, 0);
  for (int i = 0; i < D_; i += 1) {
    base[z(i)] = S_;
    clip_start_[z(i)] = C_;
    int frames = 0;
    for (const ClipSpec& c : specs_[z(i)].clips) frames += c.frames;
    S_ += frames * dirs_[z(i)];
    C_ += static_cast<int>(specs_[z(i)].clips.size());
  }
  base[z(D_)] = S_;
  clip_start_[z(D_)] = C_;
  clip_off_.assign(z(C_), 0);
  clip_frames_.assign(z(C_), 0);
  slot_design_.assign(z(S_), 0);
  slot_clip_.assign(z(S_), 0);
  slot_frame_.assign(z(S_), 0);
  slot_dir_.assign(z(S_), 0);
  slot_group_.assign(z(S_), 0);
  for (int i = 0; i < D_; i += 1) {
    int at = base[z(i)];
    const int nd = dirs_[z(i)];
    const auto& clips = specs_[z(i)].clips;
    for (int ci = 0; ci < static_cast<int>(clips.size()); ci += 1) {
      const int cid = clip_start_[z(i)] + ci, frames = clips[z(ci)].frames;
      clip_off_[z(cid)] = at;
      clip_frames_[z(cid)] = static_cast<std::uint16_t>(frames);
      for (int dir = 0; dir < nd; dir += 1) {
        group_first_.push_back(at + dir);
        group_frames_.push_back(frames);
        group_stride_.push_back(nd);
      }
      for (int f = 0; f < frames; f += 1) for (int dir = 0; dir < nd; dir += 1) {
        const int s = at + f * nd + dir;
        slot_design_[z(s)] = i;
        slot_clip_[z(s)] = cid;
        slot_frame_[z(s)] = static_cast<std::uint16_t>(f);
        slot_dir_[z(s)] = static_cast<std::uint8_t>(dir);
        slot_group_[z(s)] = G_ + dir;
      }
      G_ += nd;
      at += frames * nd;
    }
  }
  for (int i = 0; i < D_; i += 1) {
    const DesignSpec& d = specs_[z(i)];
    const int clips = static_cast<int>(d.clips.size());
    for (int ci = 0; ci < clips; ci += 1) {
      const std::vector<int> next = options_.soon_clips ? options_.soon_clips(d, ci) : std::vector<int>{ci - 1, ci + 1};
      std::vector<int> ids;
      for (const int c : next) if (c >= 0 && c < clips && c != ci) ids.push_back(clip_start_[z(i)] + c);
      soon_.push_back(std::move(ids));
    }
  }

  const std::size_t L = z(L_), S = z(S_), G = z(G_), D = z(D_), C = z(C_);
  state_.assign(L, std::vector<std::uint8_t>(S));
  rects_.assign(L, std::vector<float>(S * 7));
  group_baked_.assign(L, std::vector<std::uint16_t>(G));
  bytes_of_.assign(L, std::vector<double>(D));
  used_at_.assign(L, std::vector<std::uint32_t>(D));
  pre_.assign(L, std::vector<std::uint8_t>(S));
  baked_count_.assign(L, 0);
  for (std::size_t si = 0; si < L; si += 1) {
    boxes_.emplace_back();
    styles_.emplace_back();
    for (const DesignSpec& d : specs_) {
      boxes_[si].push_back(sprite_box(d.height, d.radius, ladder_[si], options_.pitch));
      styles_[si].push_back(options_.style ? options_.style(d, ladder_[si]) : "");
    }
  }
  seen.assign(S, 0);
  near.assign(S, 0);
  lut.assign(S * stream_lut, 0);
  exact.assign(S, 0);
  lut_src_.assign(S, -1);
  group_vis_.assign(G, 0);
  near_group_.assign(G, 0);
  clip_vis_.assign(C, 0);
  soon_vis_.assign(C, 0);
  for (int v = 0; v < L_; v += 1) {
    std::vector<int> p;
    for (int i = v + 1; i < L_; i += 1) p.push_back(i);
    for (int i = v - 1; i >= 0; i -= 1) p.push_back(i);
    pref_.push_back(std::move(p));
  }
  epoch_ = streams.fetch_add(1) + 1;  // a job from a stream the game replaced is never put into this one
  changed_at_ = -std::numeric_limits<double>::infinity();
  group_dirty_.assign(G, 0);
  for (int q = 0; q < S_; q += 1) if (list[z(slot_design_[z(q)])].max_scale) cap_slots_.push_back(q);
  counts_.assign(ranks * subs + 1, 0);
}

int SpriteStream::index_of(double k) const {
  for (int i = 0; i < L_; i += 1) if (ladder_[z(i)] == k) return i;
  return -1;
}
int SpriteStream::clip_base(int d, int c) const { return clip_off_[z(clip_start_[z(d)] + c)]; }
int SpriteStream::slot_of(int d, int c, int f, int dir) const { return clip_off_[z(clip_start_[z(d)] + c)] + f * dirs_[z(d)] + dir; }
void SpriteStream::touch(int g) {
  if (!group_dirty_[z(g)]) {
    group_dirty_[z(g)] = 1;
    dirty_groups_.push_back(g);
  }
  dirty_ = true;
}
void SpriteStream::touch_all() {
  dirty_all_ = true;
  dirty_ = true;
}

int SpriteStream::bucket_of(int si, int s, bool as_target) const {
  const int d = slot_design_[z(s)], tr = tier_[z(d)];
  if (si > top_scale_[z(d)]) return -1;
  const int bg = tr == 2 ? 3 : 0, w4 = wsub_[z(d)] * 4;
  if (as_target) {
    if (seen[z(s)] == stamp_) return tr * subs + w4;
    if (pre_[z(si)][z(s)] || tr == 0) return 3 * subs + w4;
    const int g = slot_group_[z(s)], c = slot_clip_[z(s)];
    int sig;
    if (group_vis_[z(g)] == stamp_) sig = 0;
    else if (clip_vis_[z(c)] == stamp_) sig = 1;
    else if (near_group_[z(g)] == stamp_) sig = 2;
    else if (soon_vis_[z(c)] == stamp_) sig = 3;
    else {
      if (full_) return -1;
      const std::uint32_t was = seen[z(s)];
      const int aged = !was ? 3 : stamp_ - was < 120 ? 0 : stamp_ - was < 1200 ? 1 : 2;
      return (5 + 12 + bg) * subs + w4 + aged;
    }
    return (5 + 2 * sig + bg) * subs + w4;
  }
  if (pre_[z(si)][z(s)] || tr == 0) return 4 * subs + w4;
  if (seen[z(s)] == stamp_) return (5 + 8 + bg) * subs + w4;
  if (group_vis_[z(slot_group_[z(s)])] == stamp_) return (5 + 10 + bg) * subs + w4;
  if (full_) return -1;
  return (5 + 14 + bg) * subs + w4;
}

bool SpriteStream::evict_for(int rank) {
  int best = -1;
  double best_score = std::numeric_limits<double>::infinity();
  const bool only_others = rank >= rank_signals + 8;  // prefetch never evicts what the view or the target holds
  for (int si = 0; si < L_; si += 1) {
    const bool wanted_scale = si == target_ || si == view_;
    if (only_others && wanted_scale) continue;
    for (int d = 0; d < D_; d += 1) {
      if (!bytes_of_[z(si)][z(d)]) continue;
      const std::uint32_t used = used_at_[z(si)][z(d)];
      if (static_cast<double>(used) + 2 >= static_cast<double>(stamp_)) continue;  // drawn in the last frames: never
      const double score = (2 - tier_[z(d)]) * 4e9 + (wanted_scale ? 2e9 : 0) + used;
      if (score < best_score) {
        best_score = score;
        best = si * D_ + d;
      }
    }
  }
  if (best < 0) return false;
  const int si = best / D_, d = best % D_;
  auto& st = state_[z(si)];
  const auto& r = rects_[z(si)];
  for (int s = base[z(d)]; s < base[z(d) + 1]; s += 1) {
    if (st[z(s)] != 2) continue;
    const std::size_t q = z(s) * 7;
    atlas_.free({static_cast<int>(r[q + 6]), static_cast<int>(r[q]), static_cast<int>(r[q + 1]), static_cast<int>(r[q + 2]), static_cast<int>(r[q + 3])});
    st[z(s)] = 0;
    group_baked_[z(si)][z(slot_group_[z(s)])] -= 1;
    baked_count_[z(si)] -= 1;
    if (pre_[z(si)][z(s)]) pre_done_ -= 1;
    touch(slot_group_[z(s)]);
  }
  bytes_of_[z(si)][z(d)] = 0;
  evictions_ += 1;
  return true;
}

int SpriteStream::nearest_frame(int si, int s) const {
  const int g = slot_group_[z(s)];
  if (!group_baked_[z(si)][z(g)]) return -1;
  const int n = group_frames_[z(g)], first = group_first_[z(g)], stride = group_stride_[z(g)], f0 = slot_frame_[z(s)];
  const auto& st = state_[z(si)];
  for (int o = 1; o < n; o += 1) {
    const int a = first + ((f0 + o) % n) * stride;
    if (st[z(a)] == 2) return a;
    const int b = first + ((f0 - o + n * 8) % n) * stride;
    if (st[z(b)] == 2) return b;
  }
  return -1;
}

void SpriteStream::resolve_slot(int s) {
  const double k = ladder_[z(view_)];
  int si = -1, src = -1;
  if (state_[z(view_)][z(s)] == 2) {
    si = view_;
    src = s;
  } else {
    src = nearest_frame(view_, s);
    if (src >= 0) si = view_;
    else {
      const int d = slot_design_[z(s)];
      const auto& p = pref_[z(view_)];
      // Past its largest scale, its top bake stands in however far it's blown up.
      const double u = view_ > top_scale_[z(d)] ? js::max(static_cast<double>(up_[z(d)]), k / ladder_[z(top_scale_[z(d)])]) : static_cast<double>(up_[z(d)]);
      for (const int c : p) {
        if (ladder_[z(c)] < k && k / ladder_[z(c)] > u + 1e-6) continue;
        if (state_[z(c)][z(s)] == 2) {
          si = c;
          src = s;
          break;
        }
      }
      if (si < 0) for (const int c : p) {
        if (ladder_[z(c)] < k && k / ladder_[z(c)] > u + 1e-6) continue;
        const int f = nearest_frame(c, s);
        if (f >= 0) {
          si = c;
          src = f;
          break;
        }
      }
    }
  }
  const std::size_t o = z(s) * stream_lut;
  lut_src_[z(s)] = static_cast<std::int8_t>(si);
  exact[z(s)] = si == view_ && src == s ? 1 : 0;
  if (si < 0) {
    lut[o + 2] = 0;
    lut[o + 7] = 0;
    return;
  }
  const auto& r = rects_[z(si)];
  const std::size_t q = z(src) * 7;
  for (std::size_t i = 0; i < 7; i += 1) lut[o + i] = r[q + i];
  lut[o + 7] = static_cast<float>(ladder_[z(si)]);
  lut[o + 8] = static_cast<float>(slot_frame_[z(src)]);
}

void SpriteStream::set_scale(double k, double now) {
  const int v = index_of(k);
  if (v < 0) throw std::range_error("That scale isn't on the ladder.");
  if (!started_) {
    view_ = target_ = pending_ = v;
    started_ = true;
    touch_all();
    return;
  }
  if (v == view_) return;
  view_ = v;
  touch_all();
  if (v != pending_) {
    pending_ = v;
    changed_at_ = now;
  }
}

std::uint32_t SpriteStream::begin(double now) {
  stamp_ += 1;
  if (pending_ != target_ && now - changed_at_ >= options_.dwell) {
    target_ = pending_;
    full_ = false;
  }
  if (dirty_) resolve();
  return stamp_;
}

void SpriteStream::update(double now) {
  if (pending_ != target_ && now - changed_at_ >= options_.dwell) {
    target_ = pending_;
    full_ = false;
    touch_all();
  }
  visible_missing_ = 0;
  for (int s = 0; s < S_; s += 1) {
    if (seen[z(s)] == stamp_) {
      const int g = slot_group_[z(s)], c = slot_clip_[z(s)];
      group_vis_[z(g)] = stamp_;
      if (clip_vis_[z(c)] != stamp_) {
        clip_vis_[z(c)] = stamp_;
        for (const int n : soon_[z(c)]) soon_vis_[z(n)] = stamp_;
      }
      const int src = lut_src_[z(s)], d = slot_design_[z(s)];
      if (src >= 0) used_at_[z(src)][z(d)] = stamp_;
      used_at_[z(target_)][z(d)] = stamp_;
      if (state_[z(std::min<int>(target_, top_scale_[z(d)]))][z(s)] != 2) visible_missing_ += 1;
    } else if (near[z(s)] && static_cast<double>(near[z(s)]) + 8 >= static_cast<double>(stamp_)) near_group_[z(slot_group_[z(s)])] = stamp_;
  }
  // The order: every missing (scale, slot) at the target and its neighbours, by bucket (a counting sort).
  std::vector<int> scales;
  for (const int i : {target_, target_ - 1, target_ + 1}) if (i >= 0 && i < L_) scales.push_back(i);
  const std::size_t n = scales.size() * z(S_) + cap_slots_.size();
  if (tmp_bucket_.size() < n) {
    tmp_bucket_.assign(n, 0);
    tmp_pair_.assign(n, 0);
    order_.assign(n, 0);
    order_rank_.assign(n, 0);
  }
  std::fill(counts_.begin(), counts_.end(), 0);
  std::size_t m = 0;
  const auto enter = [&](int si, int s, bool as_target) {
    const int b = bucket_of(si, s, as_target);
    if (b < 0) return;
    tmp_bucket_[m] = static_cast<std::uint16_t>(b);
    tmp_pair_[m] = si * S_ + s;
    m += 1;
    counts_[z(b) + 1] += 1;
  };
  for (const int si : scales) {
    const auto& st = state_[z(si)];
    for (int s = 0; s < S_; s += 1) if (st[z(s)] == 0) enter(si, s, si == target_);
  }
  // A design capped below the scales above: its top bake, ranked as if it were the target's.
  for (const int s : cap_slots_) {
    const int ts = top_scale_[z(slot_design_[z(s)])];
    if (ts >= target_ - 1 || state_[z(ts)][z(s)] != 0) continue;
    enter(ts, s, true);
  }
  for (int b = 0; b < ranks * subs; b += 1) counts_[z(b) + 1] += counts_[z(b)];
  for (std::size_t i = 0; i < m; i += 1) {
    const int b = tmp_bucket_[i];
    const int at = counts_[z(b)];
    order_[z(at)] = tmp_pair_[i];
    order_rank_[z(at)] = static_cast<std::uint8_t>(b / subs);
    counts_[z(b)] = at + 1;
  }
  order_len_ = static_cast<int>(m);
  cursor_ = 0;
}

std::vector<StreamJob> SpriteStream::take(int n, std::optional<int> max_rank) {
  const int most = max_rank.value_or(ranks);
  std::vector<StreamJob> out;
  while (static_cast<int>(out.size()) < n && cursor_ < order_len_) {
    const int pair = order_[z(cursor_)], rank = order_rank_[z(cursor_)];
    if (rank > most) break;
    cursor_ += 1;
    const int si = pair / S_, s = pair - si * S_;
    if (state_[z(si)][z(s)] != 0) continue;
    state_[z(si)][z(s)] = 1;
    in_flight_ += 1;
    const int d = slot_design_[z(s)], dir = slot_dir_[z(s)], nd = dirs_[z(d)], frame = slot_frame_[z(s)];
    const DesignSpec& spec = specs_[z(d)];
    const double k = ladder_[z(si)];
    const std::string& clip = spec.clips[z(slot_clip_[z(s)] - clip_start_[z(d)])].name;
    const std::string& st = styles_[z(si)][z(d)];
    const SpriteBox box = boxes_[z(si)][z(d)];
    StreamJob j;
    j.key = sprite_key(spec.key, clip, frame, dir, nd, k, options_.pitch, st);
    j.design = spec.key;
    j.clip = clip;
    j.frame = frame;
    j.direction = dir;
    j.angle = (static_cast<double>(dir) / nd) * 3.141592653589793 * 2;
    j.w = box.w;
    j.h = box.h;
    j.pixels_per_metre = k;
    j.pitch = options_.pitch;
    j.style = st;
    j.slot = s;
    j.rank = rank;
    j.epoch = epoch_;
    out.push_back(std::move(j));
  }
  return out;
}

int SpriteStream::waiting(std::optional<int> max_rank) const {
  const int most = max_rank.value_or(ranks);
  int n = 0;
  for (int i = cursor_; i < order_len_ && order_rank_[z(i)] <= most; i += 1) {
    const int p = order_[z(i)], si = p / S_;
    if (state_[z(si)][z(p - si * S_)] == 0) n += 1;
  }
  return n;
}

bool SpriteStream::put(const StreamJob& job, const BakedSprite& sprite) {
  if (job.epoch != epoch_) return false;
  const int si = index_of(job.pixels_per_metre), s = job.slot;
  if (si < 0 || s < 0 || s >= S_) return false;
  auto& st = state_[z(si)];
  if (st[z(s)] == 1) in_flight_ -= 1;
  if (st[z(s)] == 2) return false;
  std::optional<ShelfRect> at = atlas_.alloc(sprite.w, sprite.h);
  // What it's for now: a sprite taken as prefetch whose unit has since come on screen may evict like a visible one.
  const int rank = seen[z(s)] == stamp_ || static_cast<double>(seen[z(s)]) == static_cast<double>(stamp_) - 1 ? 0 : job.rank;
  while (!at && evict_for(rank)) at = atlas_.alloc(sprite.w, sprite.h);
  if (!at) {
    st[z(s)] = 0;
    full_ = true;
    return false;
  }
  if (atlas_.pages() > pages_seen_) {
    pages_seen_ = atlas_.pages();
    if (options_.on_pages) options_.on_pages(pages_seen_, options_.page_size);
  }
  if (options_.on_write) options_.on_write(*at, sprite.rgba, sprite.heights ? &*sprite.heights : nullptr);
  auto& r = rects_[z(si)];
  const std::size_t q = z(s) * 7;
  r[q] = static_cast<float>(at->x);
  r[q + 1] = static_cast<float>(at->y);
  r[q + 2] = static_cast<float>(sprite.w);
  r[q + 3] = static_cast<float>(sprite.h);
  r[q + 4] = static_cast<float>(sprite.ax);
  r[q + 5] = static_cast<float>(sprite.ay);
  r[q + 6] = static_cast<float>(at->page);
  st[z(s)] = 2;
  group_baked_[z(si)][z(slot_group_[z(s)])] += 1;
  baked_count_[z(si)] += 1;
  bytes_of_[z(si)][z(slot_design_[z(s)])] += static_cast<double>(sprite.w) * sprite.h * 4;
  if (pre_[z(si)][z(s)]) pre_done_ += 1;
  touch(slot_group_[z(s)]);
  return true;
}

void SpriteStream::cancel(const StreamJob& job) {
  if (job.epoch != epoch_) return;
  const int si = index_of(job.pixels_per_metre);
  if (si >= 0 && state_[z(si)][z(job.slot)] == 1) {
    state_[z(si)][z(job.slot)] = 0;
    in_flight_ -= 1;
  }
}

bool SpriteStream::wanted(const StreamJob& job) const {
  if (job.epoch != epoch_) return false;
  const int si = index_of(job.pixels_per_metre), d = slot_design_[z(job.slot)], top = top_scale_[z(d)];
  return si >= 0 && (std::abs(si - target_) <= 1 || pre_[z(si)][z(job.slot)] == 1 || tier_[z(d)] == 0 || (si == top && target_ > top));
}

bool SpriteStream::resolve() {
  if (!dirty_) return false;
  dirty_ = false;
  if (dirty_all_) {
    dirty_all_ = false;
    for (int s = 0; s < S_; s += 1) resolve_slot(s);
  } else {
    for (const int g : dirty_groups_) {
      const int first = group_first_[z(g)], stride = group_stride_[z(g)], frames = group_frames_[z(g)];
      for (int f = 0; f < frames; f += 1) resolve_slot(first + f * stride);
    }
  }
  for (const int g : dirty_groups_) group_dirty_[z(g)] = 0;
  dirty_groups_.clear();
  return true;
}

int SpriteStream::preload(const PreloadSpec& spec) {
  std::vector<int> at;
  if (spec.neighbours) { for (const int i : {target_ - 1, target_, target_ + 1}) if (i >= 0 && i < L_) at.push_back(i); }
  else at.push_back(target_);
  std::vector<std::uint8_t> shown(z(D_), 0);
  for (int s = 0; s < S_; s += 1) if (seen[z(s)] == stamp_) shown[z(slot_design_[z(s)])] = 1;
  int added = 0;
  const auto mark = [&](int si, int s) {
    if (pre_[z(si)][z(s)] || si > top_scale_[z(slot_design_[z(s)])]) return;
    pre_[z(si)][z(s)] = 1;
    pre_total_ += 1;
    added += 1;
    if (state_[z(si)][z(s)] == 2) pre_done_ += 1;
  };
  for (const int si : at) {
    for (int s = 0; s < S_; s += 1) {
      if (seen[z(s)] != stamp_) continue;
      mark(si, s);  // the opening view, exactly
      if (spec.visible_clips) {
        const int g = slot_group_[z(s)];
        for (int f = 0; f < group_frames_[z(g)]; f += 1) mark(si, group_first_[z(g)] + f * group_stride_[z(g)]);
      }
    }
    for (int d = 0; d < D_; d += 1) {
      const bool complete = std::find(spec.full.begin(), spec.full.end(), static_cast<BakeTier>(tier_[z(d)])) != spec.full.end();
      if (!complete && spec.visible_designs && !shown[z(d)]) continue;
      const auto& clips = specs_[z(d)].clips;
      for (int ci = 0; ci < static_cast<int>(clips.size()); ci += 1) {
        const ClipSpec& c = clips[z(ci)];
        if (!complete && spec.clips && std::find(spec.clips->begin(), spec.clips->end(), c.name) == spec.clips->end()) continue;
        const int o = clip_off_[z(clip_start_[z(d)] + ci)], nf = complete || spec.all_frames ? c.frames : 1;
        for (int f = 0; f < nf; f += 1) for (int dir = 0; dir < dirs_[z(d)]; dir += 1) mark(si, o + f * dirs_[z(d)] + dir);
      }
    }
  }
  return added;
}

bool SpriteStream::has(int slot, double k) const {
  const int i = index_of(k);
  if (i < 0) throw std::range_error("That scale isn't on the ladder.");
  return state_[z(i)][z(slot)] == 2;
}

StreamStats SpriteStream::stats() const {
  StreamStats o;
  o.view = ladder_[z(view_)];
  o.target = ladder_[z(target_)];
  o.pending = ladder_[z(pending_)];
  o.slots = S_;
  for (int i = 0; i < L_; i += 1) if (baked_count_[z(i)]) o.baked.emplace_back(ladder_[z(i)], baked_count_[z(i)]);
  o.in_flight = in_flight_;
  o.queued = waiting(ranks + 1000);
  o.visible_missing = visible_missing_;
  o.pages = atlas_.pages();
  o.bytes = atlas_.bytes();
  o.used = atlas_.used();
  o.evictions = evictions_;
  o.full = full_;
  o.preload = {pre_done_, pre_total_};
  return o;
}

}  // namespace keel
