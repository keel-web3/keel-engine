// packages/lod/src: error.ts, grid.ts, queue.ts and select.ts. Math.max and min, sqrt and floor only, so nothing from core.
#include <limits>
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "keel/lod.hpp"
#include "keel/plain.hpp"

namespace keel::lod {

Vec3 nearest_point(const Vec3& p, const Vec3& lo, const Vec3& hi) {
  return {js::max(lo[0], js::min(hi[0], p[0])), js::max(lo[1], js::min(hi[1], p[1])), js::max(lo[2], js::min(hi[2], p[2]))};
}

double box_distance(const Vec3& p, const Vec3& lo, const Vec3& hi) {
  const Vec3 q = nearest_point(p, lo, hi);
  const double dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double facing_visibility(Facing facing, double down, double eye_y, std::optional<double> roof_y) {
  if (facing == Facing::Roof) {
    if (roof_y && eye_y < *roof_y - 0.5) return 0;
    return js::max(0, down);
  }
  if (facing == Facing::Wall) return js::max(0.2, std::sqrt(js::max(0, 1 - down * down)));
  return 1;
}

NodeView view_of(const LodView& view, const Vec3& lo, const Vec3& hi) {
  if (view.ortho) return {box_distance(view.origin, lo, hi), -view.forward[1]};
  const Vec3 q = nearest_point(view.origin, lo, hi);
  const double dx = q[0] - view.origin[0], dy = q[1] - view.origin[1], dz = q[2] - view.origin[2];
  const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
  return {d, d > 1e-6 ? -dy / d : 1};
}

double pixels_per_metre(const LodView& view, double distance) {
  if (view.ortho) return view.k;
  return view.height / (2 * js::max(distance, 1e-3) * js::max(view.tanHalfFov, 1e-6));
}

double term_error(const LodView& view, const LodTerm& term, double distance, double down) {
  return term.error * facing_visibility(term.facing, down, view.origin[1], term.roofY) * pixels_per_metre(view, distance);
}

double pixel_error_at(const LodView& view, const LodStep& step, double distance, double down) {
  double worst = 0;
  const double scale = pixels_per_metre(view, distance);
  for (const LodTerm& t : step.terms) worst = js::max(worst, t.error * facing_visibility(t.facing, down, view.origin[1], t.roofY) * scale);
  return worst;
}

double pixel_error(const LodView& view, const Vec3& lo, const Vec3& hi, const LodStep& step) {
  const NodeView v = view_of(view, lo, hi);
  return pixel_error_at(view, step, v.distance, v.down);
}

int coarsest_under(std::span<const double> errors, double limit) {
  int level = 0;
  while (level < static_cast<int>(errors.size()) && errors[level] < limit) level += 1;
  return level;
}

namespace {

// `levels[clamped] ?? 0`: no levels at all reads as nothing to draw.
double count_of(std::span<const double> levels, int l) {
  if (levels.empty()) return 0;
  return levels[static_cast<std::size_t>(std::max(0, std::min(static_cast<int>(levels.size()) - 1, l)))];
}

}  // namespace

std::vector<LodRange> ranges_of(int level, const std::optional<LodFading>& fading, std::span<const double> levels) {
  std::vector<LodRange> out;
  if (!fading || fading->to == level) {
    if (count_of(levels, level) > 0) out.push_back({0, count_of(levels, level), 1});
    return out;
  }
  const int coarse = std::max(level, fading->to), fine = std::min(level, fading->to);
  if (count_of(levels, coarse) > 0) out.push_back({0, count_of(levels, coarse), 1});
  const double t = js::max(0, js::min(1, fading->t));
  if (t > 0 && count_of(levels, fine) > count_of(levels, coarse)) out.push_back({count_of(levels, coarse), count_of(levels, fine) - count_of(levels, coarse), t});
  return out;
}

double pick_triangles(int level, const std::optional<LodFading>& fading, std::span<const double> levels) {
  return count_of(levels, fading ? std::min(level, fading->to) : level) / 3;
}

// ---- select

void LodSelector::step(State& s, const LodNode& node, std::span<const double> errors, double dt) const {
  const double tau = policy_.tau, band = policy_.band, dwell = policy_.dwell, fade = policy_.fade;
  const int top = static_cast<int>(node.levels.size()) - 1;
  const int fine = std::min(top, coarsest_under(errors, tau)), coarse = std::min(top, coarsest_under(errors, tau / band));
  s.held += dt;
  if (s.to >= 0) {
    if (s.to > s.level && fine <= s.level) {
      const int l = s.level;
      s.level = s.to;
      s.to = l;
      s.t = 1 - s.t;
    }
    s.t = fade > 0 ? s.t + dt / fade : 1;
    if (s.t >= 1) {
      s.level = s.to;
      s.to = -1;
      s.t = 0;
      s.held = 0;
    }
    return;
  }
  bool urgent = false;
  for (int i = fine; i < s.level; i += 1) {
    const double e = i >= 0 && i < static_cast<int>(errors.size()) ? errors[i] : 0;
    if (e >= 2 * tau) urgent = true;
  }
  const int target = fine < s.level && (urgent || s.held >= dwell) ? fine : coarse > s.level && s.held >= dwell ? coarse : s.level;
  if (target == s.level) return;
  if (fade <= 0) {
    s.level = target;
    s.held = 0;
    return;
  }
  s.to = target;
  s.t = js::min(1, dt / fade);
}

std::vector<LodPick> LodSelector::select(const LodView& view, std::span<const LodNode> nodes, double dt) {
  frame_ += 1;
  std::vector<LodPick> picks;
  std::map<std::string_view, const LodNode*> by_key;
  std::vector<double> errors;
  for (const LodNode& node : nodes) {
    by_key[node.key] = &node;
    const NodeView v = view_of(view, node.lo, node.hi);
    errors.clear();
    for (const LodStep& st : node.steps) errors.push_back(pixel_error_at(view, st, v.distance, v.down));
    auto it = states_.find(node.key);
    if (it == states_.end()) {
      State s;
      s.level = std::min(static_cast<int>(node.levels.size()) - 1, coarsest_under(errors, policy_.tau));
      s.held = policy_.dwell;
      s.seen = frame_;
      it = states_.emplace(node.key, s).first;
    } else step(it->second, node, errors, dt);
    State& s = it->second;
    s.seen = frame_;
    LodPick pick{node.key, s.level, std::nullopt, v.distance};
    if (s.to >= 0) pick.fading = LodFading{s.to, s.to < s.level ? s.t : 1 - s.t};
    picks.push_back(std::move(pick));
  }
  std::erase_if(states_, [&](const auto& entry) { return entry.second.seen != frame_; });
  triangles_ = 0;
  for (const LodPick& p : picks) triangles_ += pick_triangles(p.level, p.fading, by_key[p.key]->levels);
  if (triangles_ <= policy_.triangles) return picks;
  std::vector<int> order(picks.size());
  for (std::size_t i = 0; i < order.size(); i += 1) order[i] = static_cast<int>(i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return picks[b].distance < picks[a].distance; });
  std::size_t from = 0;
  while (triangles_ > policy_.triangles && from < order.size()) {
    const int i = order[from];
    LodPick& p = picks[i];
    const LodNode& node = *by_key[p.key];
    State& s = states_[p.key];
    const int level = std::max(p.level, p.fading ? p.fading->to : 0);
    const int next = p.fading ? level : level + 1;
    if (next > static_cast<int>(node.levels.size()) - 1) {
      from += 1;
      continue;
    }
    const double before = pick_triangles(p.level, p.fading, node.levels);
    s.level = next;
    s.to = -1;
    s.t = 0;
    s.held = 0;
    p.level = next;
    p.fading.reset();
    triangles_ += pick_triangles(p.level, p.fading, node.levels) - before;
  }
  return picks;
}

std::vector<std::uint8_t> LodSelector::save() const {
  PlainWriter w;
  w.value<std::uint64_t>(frame_);
  w.value<double>(triangles_);
  w.value<std::uint64_t>(states_.size());
  for (const auto& [key, s] : states_) {
    w.text(key);
    w.value<std::int32_t>(s.level);
    w.value<std::int32_t>(s.to);
    w.value<double>(s.t);
    w.value<double>(s.held);
    w.value<std::uint64_t>(s.seen);
  }
  return w.take();
}

LodSelector LodSelector::load(std::span<const std::uint8_t> bytes, LodPolicy policy) {
  PlainReader r(bytes);
  LodSelector out(policy);
  out.frame_ = r.value<std::uint64_t>();
  out.triangles_ = r.value<double>();
  const auto count = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < count; i += 1) {
    std::string key = r.text();
    State s;
    s.level = r.value<std::int32_t>();
    s.to = r.value<std::int32_t>();
    s.t = r.value<double>();
    s.held = r.value<double>();
    s.seen = r.value<std::uint64_t>();
    out.states_[std::move(key)] = s;
  }
  return out;
}

// ---- tiles

std::vector<Tile> grid_tiles(std::span<const LodBox> items, double n) {
  if (items.empty()) return {};
  const double inf = std::numeric_limits<double>::infinity();
  const int cells = static_cast<int>(js::max(1, std::floor(n)));
  double x0 = inf, z0 = inf, x1 = -inf, z1 = -inf;
  for (const LodBox& it : items) {
    const double cx = (it.lo[0] + it.hi[0]) / 2, cz = (it.lo[2] + it.hi[2]) / 2;
    x0 = js::min(x0, cx);
    x1 = js::max(x1, cx);
    z0 = js::min(z0, cz);
    z1 = js::max(z1, cz);
  }
  const double w = js::max(1e-6, x1 - x0), d = js::max(1e-6, z1 - z0);
  std::map<int, std::vector<int>> groups;
  for (int i = 0; i < static_cast<int>(items.size()); i += 1) {
    const double cx = (items[i].lo[0] + items[i].hi[0]) / 2, cz = (items[i].lo[2] + items[i].hi[2]) / 2;
    const int col = static_cast<int>(js::min(cells - 1, std::floor(((cx - x0) / w) * cells))), row = static_cast<int>(js::min(cells - 1, std::floor(((cz - z0) / d) * cells)));
    groups[col + row * cells].push_back(i);
  }
  std::vector<Tile> out;
  for (auto& [cell, members] : groups) {
    Tile t{cell, std::move(members), {inf, inf, inf}, {-inf, -inf, -inf}};
    for (const int i : t.members)
      for (int a = 0; a < 3; a += 1) {
        t.lo[a] = js::min(t.lo[a], items[i].lo[a]);
        t.hi[a] = js::max(t.hi[a], items[i].hi[a]);
      }
    out.push_back(std::move(t));
  }
  return out;
}

std::vector<std::uint8_t> save_tiles(std::span<const Tile> tiles) {
  PlainWriter w;
  w.value<std::uint64_t>(tiles.size());
  for (const Tile& t : tiles) {
    w.value<std::int32_t>(t.cell);
    w.array(t.members);
    w.value(t.lo);
    w.value(t.hi);
  }
  return w.take();
}

std::vector<Tile> load_tiles(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  std::vector<Tile> out(r.value<std::uint64_t>());
  for (Tile& t : out) {
    t.cell = r.value<std::int32_t>();
    t.members = r.array<int>();
    t.lo = r.value<Vec3>();
    t.hi = r.value<Vec3>();
  }
  return out;
}

// ---- the work queue

void WorkQueue::order() {
  if (sorted_) return;
  std::stable_sort(jobs_.begin(), jobs_.end(), [](const Queued& a, const Queued& b) {
    if (a.job.stage != b.job.stage) return a.job.stage < b.job.stage;
    const double pa = a.job.priority.value_or(0), pb = b.job.priority.value_or(0);
    if (pa != pb) return pb < pa;
    return a.n < b.n;
  });
  sorted_ = true;
}

void WorkQueue::add(WorkJob job) {
  if (!seen_.insert(job.key).second) return;
  if (job.stage <= options_.blocking) total_ += js::max(0, job.cost);
  jobs_.push_back({std::move(job), added_});
  added_ += 1;
  sorted_ = false;
}

double WorkQueue::run(double units) {
  order();
  double spent = 0;
  while (!jobs_.empty() && (spent == 0 || spent + js::max(0, jobs_.front().job.cost) <= units)) {
    WorkJob job = std::move(jobs_.front().job);
    jobs_.pop_front();
    job.run();
    spent += js::max(0, job.cost);
    if (job.stage <= options_.blocking) done_ += js::max(0, job.cost);
  }
  return spent;
}

double WorkQueue::progress() const { return total_ > 0 ? js::min(1, done_ / total_) : 1; }

double WorkQueue::stage() {
  order();
  return jobs_.empty() ? -1 : jobs_.front().job.stage;
}

std::string WorkQueue::label() {
  const double s = stage();
  if (s < 0 || std::floor(s) != s || s >= static_cast<double>(options_.labels.size())) return "";
  return options_.labels[static_cast<std::size_t>(s)];
}

bool WorkQueue::ready() {
  order();
  return jobs_.empty() || jobs_.front().job.stage > options_.blocking;
}

std::vector<std::uint8_t> WorkQueue::save() {
  order();
  PlainWriter w;
  w.value<std::uint64_t>(added_);
  w.value<double>(total_);
  w.value<double>(done_);
  w.value<std::uint64_t>(seen_.size());
  for (const std::string& key : seen_) w.text(key);
  w.value<std::uint64_t>(jobs_.size());
  for (const Queued& q : jobs_) {
    w.text(q.job.key);
    w.value<double>(q.job.stage);
    w.value<double>(q.job.cost);
    w.value<std::uint8_t>(q.job.priority ? 1 : 0);
    w.value<double>(q.job.priority.value_or(0));
    w.value<std::uint64_t>(q.n);
  }
  return w.take();
}

WorkQueue WorkQueue::load(std::span<const std::uint8_t> bytes, WorkQueueOptions options, const std::function<std::function<void()>(const std::string&)>& rebind) {
  PlainReader r(bytes);
  WorkQueue out(std::move(options));
  out.added_ = r.value<std::uint64_t>();
  out.total_ = r.value<double>();
  out.done_ = r.value<double>();
  const auto seen = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < seen; i += 1) out.seen_.insert(r.text());
  const auto waiting = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < waiting; i += 1) {
    Queued q;
    q.job.key = r.text();
    q.job.stage = r.value<double>();
    q.job.cost = r.value<double>();
    const bool has = r.value<std::uint8_t>() != 0;
    const double priority = r.value<double>();
    if (has) q.job.priority = priority;
    q.n = r.value<std::uint64_t>();
    q.job.run = rebind(q.job.key);
    out.jobs_.push_back(std::move(q));
  }
  return out;
}

}  // namespace keel::lod
