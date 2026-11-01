// Level of detail for generated worlds: packages/lod. Pure: a node's levels are nested prefixes of one index buffer, so a level is
// an index count and a transition dithers only the delta. Selection is screen-space error from the true distance, weighted by view
// angle, with hysteresis, dwell and fades; tiles gather the coarsest level for a far pass; the work queue feeds a loader in units
// and never reads a clock. It picks among levels others made and owns no parts.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel::lod {

using Vec3 = std::array<double, 3>;

/** What a view must offer. */
struct LodView {
  bool ortho = false;
  /** The eye (perspective) or the view's centre (orthographic). */
  Vec3 origin{}, forward{};
  /** Orthographic: picture pixels a metre. */
  double k = 0;
  /** Perspective: tan(fov / 2). */
  double tanHalfFov = 0;
  /** The viewport's own height in pixels. */
  double height = 0;
};

enum class Facing { Free, Roof, Wall };

struct LodTerm {
  double error = 0;
  Facing facing = Facing::Free;
  std::optional<double> roofY;
};
struct LodStep {
  std::vector<LodTerm> terms;
};
struct LodBox {
  Vec3 lo{}, hi{};
};
struct LodNode {
  /** A recipe key: the same key always names the same bytes. */
  std::string key;
  Vec3 lo{}, hi{};
  /** Index count a level draws, finest first. */
  std::vector<double> levels;
  /** steps[i]: what level i + 1 drops from level i. */
  std::vector<LodStep> steps;
};
struct LodPolicy {
  double tau = 1, band = 1.4, dwell = 0.3, fade = 0.25;
  double triangles = std::numeric_limits<double>::infinity();
};
struct LodFading {
  int to = 0;
  double t = 0;
};
struct LodPick {
  std::string key;
  int level = 0;
  std::optional<LodFading> fading;
  double distance = 0;
};
struct LodRange {
  double offset = 0, count = 0, fade = 0;
};
struct NodeView {
  double distance = 0, down = 0;
};

Vec3 nearest_point(const Vec3& p, const Vec3& lo, const Vec3& hi);
double box_distance(const Vec3& p, const Vec3& lo, const Vec3& hi);
double facing_visibility(Facing facing, double down, double eye_y, std::optional<double> roof_y = std::nullopt);
NodeView view_of(const LodView& view, const Vec3& lo, const Vec3& hi);
double pixels_per_metre(const LodView& view, double distance);
double term_error(const LodView& view, const LodTerm& term, double distance, double down);
double pixel_error(const LodView& view, const Vec3& lo, const Vec3& hi, const LodStep& step);
double pixel_error_at(const LodView& view, const LodStep& step, double distance, double down);
int coarsest_under(std::span<const double> errors, double limit);
std::vector<LodRange> ranges_of(int level, const std::optional<LodFading>& fading, std::span<const double> levels);
double pick_triangles(int level, const std::optional<LodFading>& fading, std::span<const double> levels);

class LodSelector {
 public:
  explicit LodSelector(LodPolicy policy = {}) : policy_(policy) {}
  std::vector<LodPick> select(const LodView& view, std::span<const LodNode> nodes, double dt);
  /** Triangles the last selection draws, counting a fading delta whole. */
  double triangles() const { return triangles_; }
  void reset() { states_.clear(); }
  /** The frame count and every node's state, as plain bytes; the policy is passed again. */
  std::vector<std::uint8_t> save() const;
  static LodSelector load(std::span<const std::uint8_t> bytes, LodPolicy policy = {});

 private:
  struct State {
    int level = 0, to = -1;
    double t = 0, held = 0;
    std::uint64_t seen = 0;
  };
  void step(State& s, const LodNode& node, std::span<const double> errors, double dt) const;
  LodPolicy policy_;
  std::map<std::string, State> states_;
  std::uint64_t frame_ = 0;
  double triangles_ = 0;
};

struct Tile {
  int cell = 0;
  std::vector<int> members;
  Vec3 lo{}, hi{};
};
std::vector<Tile> grid_tiles(std::span<const LodBox> items, double n);
std::vector<std::uint8_t> save_tiles(std::span<const Tile> tiles);
std::vector<Tile> load_tiles(std::span<const std::uint8_t> bytes);

struct WorkJob {
  std::string key;
  double stage = 0, cost = 0;
  std::optional<double> priority;
  std::function<void()> run;
};
struct WorkQueueOptions {
  double blocking = std::numeric_limits<double>::infinity();
  std::vector<std::string> labels;
};
class WorkQueue {
 public:
  explicit WorkQueue(WorkQueueOptions options = {}) : options_(std::move(options)) {}
  /** A key already queued or done is ignored: work is keyed by recipe. */
  void add(WorkJob job);
  /** Runs jobs in order until `units` are spent, always at least one if any wait. */
  double run(double units);
  double progress() const;
  /** The lowest stage still waiting, or -1. */
  double stage();
  std::string label();
  bool ready();
  std::size_t pending() const { return jobs_.size(); }
  /** Keys, stages, costs, order and progress as plain bytes: everything but the closures. */
  std::vector<std::uint8_t> save();
  /** A saved queue, `rebind` giving each waiting key its work back. */
  static WorkQueue load(std::span<const std::uint8_t> bytes, WorkQueueOptions options, const std::function<std::function<void()>(const std::string&)>& rebind);

 private:
  struct Queued {
    WorkJob job;
    std::uint64_t n = 0;
  };
  void order();
  WorkQueueOptions options_;
  std::deque<Queued> jobs_;
  std::set<std::string> seen_;
  std::uint64_t added_ = 0;
  double total_ = 0, done_ = 0;
  bool sorted_ = true;
};

}  // namespace keel::lod
