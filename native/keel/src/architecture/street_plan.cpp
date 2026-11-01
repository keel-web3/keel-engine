// street/plan.ts, infra.ts and district-index.ts: the streets' furniture and the roadside's infrastructure, placed in order. Each
// piece keeps its distance from those before it, so the plan is one piece of work, and a chunk or a prop is read back out of it.
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

// MSVC 14.29's optimiser loses doubles held across a co_yield here: the steps report wrong progress, or NaN.
#ifdef _MSC_VER
#pragma optimize("", off)
#endif

namespace keel {

using arch::Steps; using arch::Placer; using arch::Hook; using arch::HookedPiece; using arch::Lamp; using arch::GantryBoard; using arch::kInf; using arch::num; using arch::fixed1; using arch::placer_at; using arch::add_box; using arch::wire; using arch::pylon; using arch::steel_pole; using arch::utility_pole; using arch::gantry; using arch::rail_run; using arch::wall_panel; using arch::billboard; using arch::radio_mast; using arch::traffic_sign; using arch::traffic_camera; using arch::hook_at; using arch::lamp; using arch::tree; using arch::furniture; using arch::signal; using arch::signpost;

namespace {

constexpr double kChunk = 200, kWalk = 1.2, kDoorClear = 3, kHc = 16, kLc = 64;
constexpr double kRailOut = 0.8, kSignOut = 2.9, kWallOut = 4.2, kBillboardOut = 11;

struct Foot {
  double r = 0, gap = 0;
};
constexpr Foot kLamp{0.3, 2}, kSignal{0.3, 1}, kSignpost{0.15, 1}, kBusStop{2.2, 6}, kTree{0.8, 5}, kBench{1, 4}, kBin{0.35, 5}, kHydrant{0.25, 5}, kNewsBoxes{0.9, 5}, kPlanter{0.8, 5}, kBollards{3, 4};
Foot foot_of(PropKind k) {
  switch (k) {
    case PropKind::busStop: return kBusStop;
    case PropKind::tree: return kTree;
    case PropKind::bench: return kBench;
    case PropKind::bin: return kBin;
    case PropKind::hydrant: return kHydrant;
    case PropKind::newsBoxes: return kNewsBoxes;
    case PropKind::planter: return kPlanter;
    case PropKind::bollards: return kBollards;
    default: return kLamp;
  }
}

struct Along {
  double x = 0, z = 0, yaw = 0;
};
Along along(const RoadEdge& e, double s) {
  const Path& p = *e.path;
  const double i = js::max(0, js::min(p.length - 2, std::floor(s))), t = js::max(0, js::min(1, s - i));
  const std::size_t n = static_cast<std::size_t>(i);
  return {p.x[n] + (p.x[n + 1] - p.x[n]) * t, p.z[n] + (p.z[n + 1] - p.z[n]) * t, p.yaw[n]};
}

bool motorway(RoadClass c) { return c == RoadClass::highway || c == RoadClass::freeway || c == RoadClass::ramp; }

std::uint64_t cell(double a, double b) { return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<std::int32_t>(a))) << 32) | static_cast<std::uint32_t>(static_cast<std::int32_t>(b)); }
std::string chunk_key(double x, double z) { return std::to_string(static_cast<long long>(std::floor(x / kChunk))) + "," + std::to_string(static_cast<long long>(std::floor(z / kChunk))); }

/** district-index.ts: the nearest eligible block centre, with the first-index tie rule. */
class DistrictIndex {
 public:
  DistrictIndex(const std::vector<std::array<double, 2>>& centres, const std::unordered_map<int, int>& block_district) : centres_(centres), blocks_(block_district) {
    if (centres.size() <= 32) return;
    std::vector<Point> points;
    for (std::size_t i = 0; i < centres.size(); ++i) {
      if (block_district.count(static_cast<int>(i)) && std::isfinite(centres[i][0]) && std::isfinite(centres[i][1])) points.push_back({centres[i][0], centres[i][1], static_cast<int>(i)});
    }
    root_ = build(std::move(points), 0);
  }
  int operator()(double x, double z) const {
    if (centres_.size() <= 32) {
      int best = 0;
      double d2 = kInf;
      for (std::size_t i = 0; i < centres_.size(); ++i) {
        const double cx = centres_[i][0], cz = centres_[i][1], d = (cx - x) * (cx - x) + (cz - z) * (cz - z);
        if (d < d2 && blocks_.count(static_cast<int>(i))) {
          d2 = d;
          best = static_cast<int>(i);
        }
      }
      return best;
    }
    if (root_ < 0 || !std::isfinite(x) || !std::isfinite(z)) return 0;
    int best = 0;
    double best_d2 = kInf;
    visit(root_, x, z, best, best_d2);
    return best;
  }

 private:
  struct Point {
    double x = 0, z = 0;
    int index = 0;
  };
  struct Node : Point {
    int axis = 0, left = -1, right = -1;
  };
  int build(std::vector<Point> entries, int axis) {
    if (entries.empty()) return -1;
    std::sort(entries.begin(), entries.end(), [&](const Point& a, const Point& b) {
      const double d = axis == 0 ? a.x - b.x : a.z - b.z;
      return d != 0 ? d < 0 : a.index < b.index;
    });
    const std::size_t middle = entries.size() / 2;
    const int at = static_cast<int>(nodes_.size());
    nodes_.emplace_back();
    static_cast<Point&>(nodes_[static_cast<std::size_t>(at)]) = entries[middle];
    nodes_[static_cast<std::size_t>(at)].axis = axis;
    const int left = build(std::vector<Point>(entries.begin(), entries.begin() + static_cast<std::ptrdiff_t>(middle)), axis == 0 ? 1 : 0);
    const int right = build(std::vector<Point>(entries.begin() + static_cast<std::ptrdiff_t>(middle) + 1, entries.end()), axis == 0 ? 1 : 0);
    nodes_[static_cast<std::size_t>(at)].left = left;
    nodes_[static_cast<std::size_t>(at)].right = right;
    return at;
  }
  void visit(int at, double x, double z, int& best, double& best_d2) const {
    if (at < 0) return;
    const Node& node = nodes_[static_cast<std::size_t>(at)];
    const double dx = node.x - x, dz = node.z - z, d = dx * dx + dz * dz;
    if (d < best_d2 || (d == best_d2 && node.index < best)) {
      best_d2 = d;
      best = node.index;
    }
    const double delta = node.axis == 0 ? x - node.x : z - node.z;
    const int near = delta < 0 ? node.left : node.right, far = delta < 0 ? node.right : node.left;
    visit(near, x, z, best, best_d2);
    if (delta * delta <= best_d2 + js::max(1, best_d2) * 1e-12) visit(far, x, z, best, best_d2);
  }
  const std::vector<std::array<double, 2>>& centres_;
  const std::unordered_map<int, int>& blocks_;
  std::vector<Node> nodes_;
  int root_ = -1;
};

struct Run {
  const RoadEdge* e = nullptr;
  bool highway = false;
  DistrictKind kind = DistrictKind::core;
  double s0 = 0, s1 = 0, lamp_s0 = 0, lamp_s1 = 0;
  Draws D;
};
struct Disc {
  double x = 0, z = 0, r = 0, gap = 0;
};
struct Spot {
  double x = 0, z = 0;
  std::vector<Hook> hooks;
};
struct ChunkBuild {
  int district = 0;
  std::vector<BuildingSolid> solids;
};
struct Part {
  std::string key;
  int from = 0, to = 0;
};
struct DoorWay {
  double x = 0, z = 0, fx = 0, fz = 0;
  std::optional<double> length, half_width;
};

std::string_view exit_name(DistrictKind k) {
  switch (k) {
    case DistrictKind::core: return "DOWNTOWN";
    case DistrictKind::midtown: return "MIDTOWN";
    case DistrictKind::oldtown: return "OLD TOWN";
    case DistrictKind::industrial: return "INDUSTRIAL DIST";
    case DistrictKind::docks: return "THE DOCKS";
    case DistrictKind::strip: return "THE STRIP";
    case DistrictKind::suburb: return "SUBURBS";
  }
  return "";
}

template <class T>
bool has(const std::vector<T>& a, const T& v) {
  return std::find(a.begin(), a.end(), v) != a.end();
}
double sq(double v) { return v * v; }

}  // namespace

/** All planStreetsSteps' state, its closures as members. */
class StreetPlanner {
 public:
  explicit StreetPlanner(StreetPlanning planning)
      : p_(std::move(planning)), sc_(*p_.sc), city_(*p_.city), height_(p_.height.get()), g_(city_.graph()), streets_(*city_.plan->net), seed_(city_.site().seed), centres_(make_centres()), nearest_(centres_, block_district_) {}

  Steps run();
  StreetPlan take();

 private:
  std::vector<std::array<double, 2>> make_centres() {
    std::vector<std::array<double, 2>> out;
    for (const Block& b : city_.plan->blocks) out.push_back(block_centre(b));
    for (const Lot& l : city_.lots) block_district_[l.block] = l.district;
    return out;
  }
  double y_at(double x, double z) const { return height_ ? height_->height_at(x, z) : 0; }
  const District& district_at(double x, double z) const {
    const int best = nearest_(x, z);
    const auto it = block_district_.find(best);
    return city_.plan->districts[static_cast<std::size_t>(it == block_district_.end() ? 0 : it->second)];
  }
  std::vector<BuildingSolid>& chunk_at(double x, double z) {
    const std::string key = chunk_key(x, z);
    auto it = chunks_.find(key);
    if (it == chunks_.end()) {
      const int district = district_at((std::floor(x / kChunk) + 0.5) * kChunk, (std::floor(z / kChunk) + 0.5) * kChunk).id;
      it = chunks_.emplace(key, ChunkBuild{district, {}}).first;
    }
    starts_[key] = static_cast<int>(it->second.solids.size());
    return it->second.solids;
  }
  void note() {
    const PropSpot& q = out_.props.back();
    const std::string key = chunk_key(q.x, q.z);
    const auto c = chunks_.find(key);
    const auto from = starts_.find(key);
    parts_.resize(out_.props.size());
    if (c != chunks_.end() && from != starts_.end()) parts_.back() = Part{key, from->second, static_cast<int>(c->second.solids.size())};
  }
  void push_prop(const PropSpot& q) {
    out_.props.push_back(q);
    note();
  }
  void prop(PropKind kind, double x, double z, double r, bool breaks) { push_prop({std::nullopt, kind, x, z, r, breaks}); }

  bool room_at(double x, double z, double r, double gap) const {
    const double cx = std::floor(x / kHc), cz = std::floor(z / kHc);
    for (double a = -1; a <= 1; a += 1) {
      for (double b = -1; b <= 1; b += 1) {
        const auto it = placed_.find(cell(cx + a, cz + b));
        if (it == placed_.end()) continue;
        for (const Disc& o : it->second) {
          const double dx = o.x - x, dz = o.z - z, need = o.r + r + js::max(o.gap, gap);
          if (dx * dx + dz * dz < need * need) return false;
        }
      }
    }
    return true;
  }
  bool clear(double x, double z, double r) const {
    const double cx = std::floor(x / kHc), cz = std::floor(z / kHc);
    for (double a = -1; a <= 1; a += 1) {
      for (double b = -1; b <= 1; b += 1) {
        const auto it = placed_.find(cell(cx + a, cz + b));
        if (it == placed_.end()) continue;
        for (const Disc& o : it->second) {
          const double dx = o.x - x, dz = o.z - z, need = o.r + r + 0.1;
          if (dx * dx + dz * dz < need * need) return false;
        }
      }
    }
    return true;
  }
  void claim(double x, double z, double r, double gap) { placed_[cell(std::floor(x / kHc), std::floor(z / kHc))].push_back({x, z, r, gap}); }
  bool by_door(double x, double z, double r) const {
    const double cx = std::floor(x / 32), cz = std::floor(z / 32);
    for (double a = -1; a <= 1; a += 1) {
      for (double b = -1; b <= 1; b += 1) {
        const auto it = door_hash_.find(cell(cx + a, cz + b));
        if (it == door_hash_.end()) continue;
        for (int i : it->second) {
          const DoorWay& d = doors_[static_cast<std::size_t>(i)];
          const double t = js::max(0, js::min(d.length.value_or(12), (x - d.x) * d.fx + (z - d.z) * d.fz)), qx = x - d.x - d.fx * t, qz = z - d.z - d.fz * t;
          if (qx * qx + qz * qz < sq(d.half_width.value_or(kDoorClear) + r)) return true;
        }
      }
    }
    return false;
  }
  Along spot(const RoadEdge& e, double side, double s, double out) const {
    const Along q = along(e, s);
    const double off = side * (e.half + out);
    return {q.x + dcos(q.yaw) * off, q.z - dsin(q.yaw) * off, q.yaw};
  }
  bool fits(const RoadEdge& e, double x, double z, double r, bool post, double kerb_clear) const {
    const auto at = streets_.at(x, z);
    if (!at) return motorway(e.cls);
    if (at->kerb - r < kerb_clear) return false;
    if (!motorway(e.cls) && (at->road.edge != e.id || at->kerb > at->kerb_w + at->slab_w - 0.2)) return false;
    if (at->near_crossing || at->box) return false;
    if (!post && at->sight) return false;
    return true;
  }
  bool blocks_walk(const RoadEdge& e, double side, double t, double x, double z, double radius) const {
    const Sidewalk sw = sidewalk_of(e.cls);
    const double last = e.path->length - 16, off = sw.kerb + sw.slab * .45;
    if (last - 15 < 8) return false;
    const double first = js::max(15, 15 + std::floor((t - 27) / 4) * 4), end = js::min(last, t + 12);
    for (double k = first; k < end; k += 4) {
      const Along a = spot(e, side, k, off), b = spot(e, side, js::min(last, k + 4), off);
      const double dx = b.x - a.x, dz = b.z - a.z, l = dx * dx + dz * dz, u = js::max(0, js::min(1, ((x - a.x) * dx + (z - a.z) * dz) / (l != 0 ? l : 1)));
      if (sq(x - a.x - u * dx) + sq(z - a.z - u * dz) < sq(radius + .4)) return true;
    }
    return false;
  }
  template <class F>
  bool put(const Run& run, double side, double s, double out, double r, double gap, bool post, double kerb_clear, double from, double to, F&& make) {
    for (double nudge : {0.0, 1.5, -1.5, 3.0, -3.0}) {
      const double t = s + nudge;
      if (t < from || t > to) continue;
      const Along q = spot(*run.e, side, t, out);
      if (!fits(*run.e, q.x, q.z, r, post, kerb_clear) || !room_at(q.x, q.z, r, gap) || (!post && by_door(q.x, q.z, r))) continue;
      if (protect_walk_ && blocks_walk(*run.e, side, t, q.x, q.z, r)) continue;
      make(q.x, q.z, q.yaw);
      claim(q.x, q.z, r, gap);
      return true;
    }
    return false;
  }
  Placer place(const Draws& D, double x, double z, double yaw) { return placer_at(D, x, z, yaw, chunk_at(x, z), out_.plants, out_.ads, y_at(x, z)); }
  const LampStyle* lamp_style(std::string_view name) const {
    const auto it = sc_.lamp_styles.find(std::string(name));
    return it == sc_.lamp_styles.end() ? nullptr : &it->second;
  }
  const JunctionArm* arm_at(int edge, int end) const {
    const auto it = arm_at_.find(edge * 2 + end);
    return it == arm_at_.end() ? nullptr : it->second;
  }

  // infra.ts
  bool on_lot(double x, double z, double r) const {
    const double fx = std::floor(x / kLc), fz = std::floor(z / kLc);
    for (double a = -1; a <= 1; a += 1) {
      for (double b = -1; b <= 1; b += 1) {
        const auto it = lot_hash_.find(cell(fx + a, fz + b));
        if (it == lot_hash_.end()) continue;
        for (const int i : it->second) {
          const Obb& o = obbs_[static_cast<std::size_t>(i)];
          const double dx = x - o.x, dz = z - o.z, cy = dcos(o.yaw), sy = dsin(o.yaw);
          const double u = std::fabs(dx * cy - dz * sy) - o.hw, v = std::fabs(dx * sy + dz * cy) - o.hd;
          if (dhypot(js::max(0, u), js::max(0, v)) < r) return true;
        }
      }
    }
    return false;
  }
  bool open(double x, double z, double r, double clear_by) const {
    const auto at = streets_.at(x, z);
    if (at && at->kerb - r < at->kerb_w + at->slab_w + clear_by) return false;
    return !on_lot(x, z, r + 1);
  }
  double outside(const RoadEdge& e, double s) const {
    const Along q = along(e, s);
    return dcos(q.yaw) * q.x - dsin(q.yaw) * q.z >= 0 ? 1 : -1;
  }
  std::string exit_named(int node) const {
    const auto i = node_index_.find(node);
    if (i != node_index_.end()) {
      for (int id : g_.at[static_cast<std::size_t>(i->second)]) {
        const RoadEdge& e = g_.edges[static_cast<std::size_t>(id)];
        if (ring_ids_.count(e.id)) continue;
        if (e.cls == RoadClass::highway) return "CITY LIMITS";
        const RoadNode& far = g_.nodes[static_cast<std::size_t>(node_index_.at(e.a == node ? e.b : e.a))];
        return std::string(exit_name(district_at(far.x, far.z).kind));
      }
    }
    return "CITY LIMITS";
  }
  double block_dist(double x, double z) const {
    double best = kInf;
    const double fx = std::floor(x / 128), fz = std::floor(z / 128);
    for (double ring = 0; ring < 6 && best > ring * 128 - 128; ring += 1) {
      for (double a = -ring; a <= ring; a += 1) {
        for (double b = -ring; b <= ring; b += 1) {
          if (js::max(std::fabs(a), std::fabs(b)) != ring) continue;
          const auto it = block_cells_.find(cell(fx + a, fz + b));
          if (it == block_cells_.end()) continue;
          for (int i : it->second) {
            const double cx = centres_[static_cast<std::size_t>(i)][0], cz = centres_[static_cast<std::size_t>(i)][1];
            best = js::min(best, std::sqrt((cx - x) * (cx - x) + (cz - z) * (cz - z)));
          }
        }
      }
    }
    return best;
  }
  bool sag_clears(const Hook& a, const Hook& b, double sag, double over_road, double over_ground) const {
    const double n = js::max(4, std::ceil(dhypot(b[0] - a[0], b[2] - a[2]) / 2));
    for (double k = 0; k <= n; k += 1) {
      const double t = k / n, x = a[0] + (b[0] - a[0]) * t, z = a[2] + (b[2] - a[2]) * t, y = a[1] + (b[1] - a[1]) * t - 4 * sag * t * (1 - t);
      const auto at = streets_.at(x, z);
      const double need = at && at->kerb < 0.5 ? over_road : over_ground;
      if (y - y_at(x, z) < need) return false;
    }
    return true;
  }
  bool tower_at(double x, double z, double yaw, double r, const InfraPower& P) const {
    if (!open(x, z, r, 4) || !room_at(x, z, r, 4)) return false;
    for (double f : {-1.0, 1.0}) {
      if (!open(x + dcos(yaw) * f * P.height * 0.23, z - dsin(yaw) * f * P.height * 0.23, 0.5, 0.5)) return false;
    }
    return true;
  }
  Spot raise(const Draws& D, double x, double z, double yaw, const InfraPower& P) {
    Placer pl = place(D, x, z, yaw);
    const HookedPiece t = pylon(pl, P.height);
    prop(PropKind::pylon, x, z, t.r, false);
    claim(x, z, t.r, 4);
    return in_world(pl, x, z, t.hooks);
  }
  static Spot in_world(const Placer& pl, double x, double z, const std::vector<Hook>& hooks) {
    Spot s{x, z, {}};
    for (const Hook& h : hooks) s.hooks.push_back(hook_at(pl, h));
    return s;
  }
  static std::vector<std::array<Hook, 2>> pairs(const Spot& a, const Spot& b) {
    std::vector<char> used(b.hooks.size(), 0);
    std::vector<std::array<Hook, 2>> out;
    for (const Hook& ha : a.hooks) {
      int best = -1;
      double bd = kInf;
      for (std::size_t i = 0; i < b.hooks.size(); ++i) {
        const Hook& q = b.hooks[i];
        const double d = sq(q[0] - ha[0]) + sq(q[1] - ha[1]) + sq(q[2] - ha[2]);
        if (!used[i] && d < bd) {
          bd = d;
          best = static_cast<int>(i);
        }
      }
      if (best < 0) continue;
      used[static_cast<std::size_t>(best)] = 1;
      out.push_back({ha, b.hooks[static_cast<std::size_t>(best)]});
    }
    return out;
  }
  bool span_clears(const Spot& a, const Spot& b, const InfraPower& P) const {
    const double sag = dhypot(b.x - a.x, b.z - a.z) * P.sag;
    for (const auto& pr : pairs(a, b)) {
      if (!sag_clears(pr[0], pr[1], sag, 7, 5)) return false;
    }
    return true;
  }
  void string_span(const Draws& D, const Spot& a, const Spot& b, int lod, const InfraPower& P) {
    if (!span_clears(a, b, P)) return;
    const double span = dhypot(b.x - a.x, b.z - a.z);
    std::vector<PlantSpot> no_plants;
    std::vector<AdSlotSpec> no_ads;
    Placer wp = placer_at(D, 0, 0, 0, chunk_at((a.x + b.x) / 2, (a.z + b.z) / 2), no_plants, no_ads);
    for (const auto& pr : pairs(a, b)) wire(wp, lod, pr[0], pr[1], span * P.sag, 3, 0.045);
  }
  Spot trial(const Draws& D, double x, double z, double yaw, const InfraPower& P) const {
    std::vector<BuildingSolid> solids;
    std::vector<PlantSpot> plants;
    std::vector<AdSlotSpec> ads;
    Placer pl = placer_at(D, x, z, yaw, solids, plants, ads, y_at(x, z));
    return in_world(pl, x, z, pylon(pl, P.height).hooks);
  }
  void feed(const Draws& D, const std::vector<Spot>& towers, const InfraPower& P, double height);

  Steps infra();
  Steps ground_cover();
  bool plant(const Draws& D, PlantKind kind, double x, double z, double scale);
  void clump(const Draws& D, double x, double z, double reach, double k, bool rich, double tag);
  double density(const InfraCover& spec, double x, double z, bool highway = false) const {
    return highway ? spec.highway.value_or(0) : spec.density[static_cast<std::size_t>(district_at(x, z).kind)].value_or(0);
  }

  StreetPlanning p_;
  const StreetCatalogue& sc_;
  const City& city_;
  const CityHeight* height_;
  const RoadGraph& g_;
  Streets streets_;
  std::string seed_;
  std::unordered_map<int, int> block_district_;
  std::vector<std::array<double, 2>> centres_;
  DistrictIndex nearest_;
  std::map<std::string, ChunkBuild> chunks_;
  std::unordered_map<std::string, int> starts_;
  std::vector<std::optional<Part>> parts_;
  StreetPlan out_;
  std::unordered_map<std::uint64_t, std::vector<Disc>> placed_;
  std::vector<DoorWay> doors_;
  std::unordered_map<std::uint64_t, std::vector<int>> door_hash_;
  std::vector<Run> runs_;
  std::unordered_map<int, const JunctionArm*> arm_at_;
  bool protect_walk_ = false;
  std::vector<Obb> obbs_;
  std::unordered_map<std::uint64_t, std::vector<int>> lot_hash_;
  std::unordered_map<std::uint64_t, std::vector<int>> block_cells_;
  std::unordered_map<int, int> node_index_;
  std::unordered_set<int> ring_ids_;
  std::unordered_map<int, double> exit_number_;
  std::unordered_set<std::uint64_t> taken_;
  double plant_n_ = 0;
};

Steps StreetPlanner::run() {
  for (const Lot& lot : city_.lots) {
    if (lot.height[1] <= 0) continue;
    const Frame f = frame_of(lot);
    const double fx = dsin(f.yaw), fz = dcos(f.yaw);
    doors_.push_back({f.x + fx * f.hd, f.z + fz * f.hd, fx, fz});
  }
  for (const Driveway& d : p_.grid.driveways) doors_.push_back({d.x, d.z, d.fx, d.fz, d.length, d.half_width});
  for (std::size_t i = 0; i < doors_.size(); ++i) {
    const DoorWay& d = doors_[i];
    const double ex = d.x + d.fx * d.length.value_or(12), ez = d.z + d.fz * d.length.value_or(12);
    for (double x = std::floor(js::min(d.x, ex) / 32); x <= std::floor(js::max(d.x, ex) / 32); x++) {
      for (double z = std::floor(js::min(d.z, ez) / 32); z <= std::floor(js::max(d.z, ez) / 32); z++) door_hash_[cell(x, z)].push_back(static_cast<int>(i));
    }
  }
  co_yield 0.08;

  const std::vector<Junction>& junctions = streets_.junctions();
  const double junction_count = js::max(1, static_cast<double>(junctions.size()));
  double junction_index = 0;
  for (const Junction& j : junctions) {
    const bool yield_now = std::fmod(junction_index, 8) == 0;
    junction_index += 1;
    if (yield_now) co_yield 0.08 + 0.12 * junction_index / junction_count;
    const Draws D(seed_, "junction|" + std::to_string(j.node));
    int driving = 0, arterials = 0;
    bool any_motorway = false, all_motorway = true;
    for (const JunctionArm& a : j.arms) {
      if (!motorway(a.cls)) all_motorway = false;
      if (a.cls == RoadClass::alley) continue;
      driving += 1;
      if (a.cls == RoadClass::arterial) arterials += 1;
      if (motorway(a.cls)) any_motorway = true;
    }
    const bool signals = driving > 2 && arterials >= 2 && !any_motorway;
    if (all_motorway) continue;
    for (std::size_t k = 0; k < j.arms.size(); ++k) {
      const JunctionArm& a = j.arms[k];
      if (!a.stop) continue;
      const RoadEdge& e = g_.edges[static_cast<std::size_t>(a.edge)];
      const double L = e.path->length - 1;
      const double s = a.at_start ? *a.stop + 1 : L - *a.stop - 1;
      if (s < 1 || s > L - 1) continue;
      const double side = a.at_start ? -1 : 1, kerb_w = sidewalk_of(e.cls).kerb;
      const double toward = a.at_start ? along(e, s).yaw + kPi : along(e, s).yaw;
      if (signals && k % 2 == 0) {
        const Along q = spot(e, side, s, kerb_w + 0.55);
        if (fits(e, q.x, q.z, kSignal.r, true, kerb_w + 0.2) && room_at(q.x, q.z, kSignal.r, kSignal.gap)) {
          Placer pl = place(D, q.x, q.z, toward + kPi);
          const double r = signal(pl, e.half * 0.6, e.cls == RoadClass::arterial ? S::signalGreen : S::signalRed);
          prop(PropKind::signal, q.x, q.z, r, true);
          claim(q.x, q.z, kSignal.r, kSignal.gap);
        }
      }
      if (!signals && k == 0) {
        const Along q = spot(e, side, s + (a.at_start ? 1.5 : -1.5), kerb_w + 1.6);
        if (fits(e, q.x, q.z, kSignpost.r, true, kerb_w + 0.2) && room_at(q.x, q.z, kSignpost.r, kSignpost.gap)) {
          Placer pl = place(D, q.x, q.z, toward);
          prop(PropKind::signpost, q.x, q.z, signpost(pl), true);
          claim(q.x, q.z, kSignpost.r, kSignpost.gap);
        }
      }
    }
  }

  for (const Junction& j : junctions) {
    for (const JunctionArm& a : j.arms) arm_at_[a.edge * 2 + (a.at_start ? 0 : 1)] = &a;
  }
  const double edge_count = js::max(1, static_cast<double>(g_.edges.size()));
  double edge_index = 0;
  for (const RoadEdge& e : g_.edges) {
    const bool yield_now = std::fmod(edge_index, 16) == 0;
    edge_index += 1;
    if (yield_now) co_yield 0.2 + 0.08 * edge_index / edge_count;
    const Draws D(seed_, "street|" + std::to_string(e.id));
    const double L = e.path->length - 1;
    const Along mid = along(e, L / 2);
    const bool hw = motorway(e.cls);
    const DistrictKind kind = hw ? DistrictKind::core : district_at(mid.x, mid.z).kind;
    const JunctionArm* a0 = arm_at(e.id, 0);
    const JunctionArm* a1 = arm_at(e.id, 1);
    const double s0 = a0 ? a0->sight : 4, s1 = L - (a1 ? a1->sight : 4);
    const double lamp_s0 = a0 ? (a0->crossing ? (*a0->crossing)[1] : a0->box) + 2.5 : 3, lamp_s1 = L - (a1 ? (a1->crossing ? (*a1->crossing)[1] : a1->box) + 2.5 : 3);
    runs_.push_back({&e, hw, kind, s0, s1, lamp_s0, lamp_s1, D});
  }
  const double run_count = js::max(1, static_cast<double>(runs_.size()));

  double lamp_run = 0;
  for (const Run& run : runs_) {
    const bool yield_now = std::fmod(lamp_run, 2) == 0;
    lamp_run += 1;
    if (yield_now) co_yield 0.28 + 0.12 * lamp_run / run_count;
    const RoadEdge& e = *run.e;
    const Draws& D = run.D;
    const std::size_t cls = static_cast<std::size_t>(e.cls);
    const double spacing = sc_.spacing[cls];
    std::optional<std::string> by;
    if (!run.highway) by = sc_.lamps_by[static_cast<std::size_t>(run.kind)][cls];
    const LampStyle* style = lamp_style(by ? *by : sc_.lamps[run.highway ? 7 : static_cast<std::size_t>(run.kind)]);
    if (!(spacing > 0) || !style || run.lamp_s1 - run.lamp_s0 < 4) continue;
    const double kerb_w = sidewalk_of(e.cls).kerb, out = motorway(e.cls) ? kerb_w + 2 : kerb_w + 0.5;
    const double span = run.lamp_s1 - run.lamp_s0, n = js_round(span / spacing), step = span / js::max(1, n);
    const double first = D.u("lampSide") < 0.5 ? 1 : -1;
    for (double k = 0; k < n; k += 1) {
      const double side = std::fmod(k, 2) != 0 ? -first : first, s = run.lamp_s0 + step * (k + 0.5);
      put(run, side, s, out, kLamp.r, kLamp.gap, true, kerb_w + 0.15, run.lamp_s0, run.lamp_s1, [&](double x, double z, double yaw) {
        Placer pl = place(D, x, z, yaw - (side * kPi) / 2);
        const Lamp l = lamp(pl, *style);
        out_.lights.insert(out_.lights.end(), l.lights.begin(), l.lights.end());
        prop(PropKind::lamp, x, z, js::max(0.25, l.r), true);
      });
    }
  }

  double sign_run = 0;
  for (const Run& run : runs_) {
    const bool yield_now = std::fmod(sign_run, 2) == 0;
    sign_run += 1;
    if (yield_now) co_yield 0.4 + 0.12 * sign_run / run_count;
    const RoadEdge& e = *run.e;
    const bool highway = motorway(e.cls);
    const double kerb_w = sidewalk_of(e.cls).kerb;
    const double every = sc_.sign_every[static_cast<std::size_t>(e.cls)].value_or(highway ? 180 : e.cls == RoadClass::arterial ? 95 : 75);
    if (!(every > 0) || e.bridge) continue;
    const double from = js::max(run.s0 + 2, highway ? 24 : 4), to = js::min(run.s1 - 2, e.path->length - (highway ? 24 : 5)), span = to - from;
    if (span < 4) continue;
    const double n = span < 24 ? 1 : js::max(2, std::ceil(span / every) + 1);
    const Draws road_draw(seed_, "sign-limit|" + std::to_string(e.id));
    const std::vector<double> speeds = e.cls == RoadClass::freeway ? std::vector<double>{100, 110, 120} : e.cls == RoadClass::highway ? std::vector<double>{70, 80, 90} : e.cls == RoadClass::ramp ? std::vector<double>{40, 50, 60} : e.cls == RoadClass::arterial ? std::vector<double>{40, 50, 60} : e.cls == RoadClass::alley ? std::vector<double>{20} : std::vector<double>{20, 30, 40};
    const double limit = speeds[static_cast<std::size_t>(std::floor(road_draw.u("limit") * static_cast<double>(speeds.size())))];
    for (const double side : {1.0, -1.0}) {
      for (double k = 0; k < n; k++) {
        const Draws D(seed_, "sign|" + std::to_string(e.id) + "|" + num(side) + "|" + num(k));
        const double at = from + (n == 1 ? span / 2 : span * k / (n - 1));
        const bool entering = side > 0 ? k == 0 : k == n - 1, leaving = side > 0 ? k == n - 1 : k == 0;
        const JunctionArm* endpoint = arm_at(e.id, side > 0 ? 1 : 0);
        const Along ahead = along(e, js::max(0, js::min(e.path->length - 2, at + side * 24))), here = along(e, at);
        const double delta = ahead.yaw - here.yaw, turn = delta - js_round(delta / (2 * kPi)) * 2 * kPi;
        const int direction = turn < 0 ? -1 : 1;
        const bool odd = std::fmod(k, 2) != 0;
        TrafficSignKind kind = TrafficSignKind::speed;
        if (e.one_way) kind = side < 0 ? (entering ? TrafficSignKind::no_entry : TrafficSignKind::one_way) : entering ? TrafficSignKind::speed : TrafficSignKind::one_way;
        else if (entering) kind = TrafficSignKind::speed;
        else if (std::fabs(turn) > .12) kind = odd ? TrafficSignKind::bend : TrafficSignKind::chevron;
        else if (leaving && (e.cls == RoadClass::street || e.cls == RoadClass::alley) && endpoint && endpoint->stop) kind = TrafficSignKind::stop;
        else if (leaving && !highway && endpoint && endpoint->crossing) kind = TrafficSignKind::crossing;
        else if (leaving && !highway && endpoint && endpoint->stop) kind = e.cls == RoadClass::arterial ? TrafficSignKind::yield : TrafficSignKind::stop;
        else if (highway) kind = e.cls == RoadClass::ramp || odd ? TrafficSignKind::merge : TrafficSignKind::speed;
        else kind = D.u("parking") < .55 ? TrafficSignKind::parking : TrafficSignKind::no_parking;
        const double variant = std::floor(D.u("variant") * 24), radius = traffic_sign_radius(kind, variant);
        put(run, side, at, kerb_w + (highway ? 2.5 : 1), radius, 2, false, kerb_w + .2, from, to, [&](double x, double z, double yaw) {
          Placer pl = place(D, x, z, yaw + (side > 0 ? kPi : 0));
          const double r = traffic_sign(pl, kind, limit, {variant, direction});
          push_prop({TrafficSignSpec{kind, limit, variant, direction, e.id}, PropKind::sign, x, z, r, true});
        });
      }
    }
  }

  const std::array<PropKind, 8> order{PropKind::busStop, PropKind::tree, PropKind::bench, PropKind::planter, PropKind::newsBoxes, PropKind::bin, PropKind::hydrant, PropKind::bollards};
  double furniture_run = 0;
  for (const PropKind want : order) {
    for (const Run& run : runs_) {
      const bool yield_now = std::fmod(furniture_run, 4) == 0;
      furniture_run += 1;
      if (yield_now) co_yield 0.52 + 0.36 * furniture_run / js::max(1, 8 * static_cast<double>(runs_.size()));
      if (run.highway) continue;
      const RoadEdge& e = *run.e;
      const Draws& D = run.D;
      const Sidewalk sw = sidewalk_of(e.cls);
      const double kerb_w = sw.kerb, slab_w = sw.slab;
      if (run.s1 - run.s0 < 8) continue;
      const auto& rules = sc_.furniture[static_cast<std::size_t>(run.kind)];
      for (std::size_t ri = 0; ri < rules.size(); ++ri) {
        const FurnitureRule& rule = rules[ri];
        if (rule.kind != want || !has(rule.roads, e.cls)) continue;
        const Foot foot = foot_of(rule.kind);
        double out = kerb_w + 0.6, scale = 1, kerb_clear = kerb_w + 0.15;
        if (rule.kind == PropKind::bench || rule.kind == PropKind::newsBoxes) {
          if (slab_w < 2.8) continue;
          out = kerb_w + slab_w - 0.8;
        }
        if (rule.kind == PropKind::busStop) {
          if (slab_w < 3.5) continue;
          out = kerb_w + slab_w - 1;
          kerb_clear = 0.5;
        }
        if (rule.kind == PropKind::tree) {
          const PlantKind plant_kind = rule.plant.value_or(PlantKind::street);
          const double crown = sc_.crowns[static_cast<std::size_t>(plant_kind)].value_or(2);
          const double most = kerb_w + slab_w - kWalk;
          out = js::max(kerb_w + 1, crown + 0.3);
          if (out > most) {
            scale = (most - 0.3) / crown;
            out = most;
          }
          if (scale < 0.65) continue;
          kerb_clear = crown * scale + 0.2 - kTree.r;
        }
        const bool both = rule.kind == PropKind::tree && e.cls != RoadClass::street && rule.plant == PlantKind::palm;
        const std::vector<double> lanes = both ? std::vector<double>{1, -1} : std::vector<double>{0};
        for (const double lane : lanes) {
          const double tag = static_cast<double>(ri) * 3 + (lane > 0 ? 0 : lane < 0 ? 1 : 2);
          double s = run.s0 + D.u("phase", tag) * rule.every, n = 0;
          for (; s <= run.s1; s += rule.every * (0.8 + 0.4 * D.u("gap", tag, n)), n += 1) {
            if (D.u("chance", tag, n) >= rule.chance) continue;
            const double side = lane != 0 ? lane : rule.kind == PropKind::tree ? (std::fmod(n, 2) != 0 ? 1 : -1) : D.u("side", tag, n) < 0.5 ? 1 : -1;
            put(run, side, s, out, foot.r, foot.gap, false, kerb_clear, run.s0, run.s1, [&](double x, double z, double yaw) {
              Placer pl = place(D, x, z, yaw - (side * kPi) / 2);
              if (rule.kind == PropKind::tree) {
                tree(pl, 0, 0, scale, rule.plant.value_or(PlantKind::street));
                prop(PropKind::tree, x, z, 0.35 * scale, false);
                return;
              }
              const double r = furniture(pl, rule.kind, rule.plant);
              prop(rule.kind, x, z, r, rule.kind != PropKind::busStop);
            });
          }
        }
      }
    }
  }

  if (sc_.infra) {
    co_yield 0.9;
    for (std::size_t i = 0; i < centres_.size(); ++i) {
      if (block_district_.count(static_cast<int>(i))) block_cells_[cell(std::floor(centres_[i][0] / 128), std::floor(centres_[i][1] / 128))].push_back(static_cast<int>(i));
    }
    Steps infrastructure = infra();
    while (infrastructure.next()) co_yield 0.9 + 0.09 * infrastructure.value();
  }

  protect_walk_ = true;
  if (sc_.infill) {
    for (const Run& run : runs_) {
      const RoadEdge& e = *run.e;
      if (run.highway || e.bridge || e.cls == RoadClass::alley) continue;
      const DistrictKind kind = run.kind;
      const Draws D(seed_, "infill|" + std::to_string(e.id));
      const Sidewalk sw = sidewalk_of(e.cls);
      const double kerb_w = sw.kerb, slab_w = sw.slab;
      const auto by = sc_.lamps_by[static_cast<std::size_t>(kind)][static_cast<std::size_t>(e.cls)];
      const LampStyle* style = lamp_style(by ? *by : sc_.lamps[static_cast<std::size_t>(kind)]);
      {
        double n = 0;
        for (double s = run.lamp_s0 + 12; s < run.lamp_s1; s += 32, n += 1) {
          const double side = std::fmod(n, 2) != 0 ? 1 : -1;
          if (style) {
            put(run, side, s, kerb_w + .5, kLamp.r, kLamp.gap, false, kerb_w + .15, run.lamp_s0, run.lamp_s1, [&](double x, double z, double yaw) {
              Placer pl = place(D, x, z, yaw - side * kPi / 2);
              const Lamp l = lamp(pl, *style);
              out_.lights.insert(out_.lights.end(), l.lights.begin(), l.lights.end());
              prop(PropKind::lamp, x, z, js::max(.25, l.r), true);
            });
          }
        }
      }
      const PlantKind plant_kind = kind == DistrictKind::docks || kind == DistrictKind::strip ? PlantKind::palm : PlantKind::street;
      const double crown = sc_.crowns[static_cast<std::size_t>(plant_kind)].value_or(2);
      const double out = kerb_w + slab_w - .9, scale = js::min(1, (out - .3) / crown);
      if (scale >= .65 && out - (kerb_w + slab_w * .45) >= 1.3) {
        for (const double side : {-1.0, 1.0}) {
          double s = run.s0 + 8 + 4 * D.u("treePhase", side + 1), n = 0;
          for (; s < run.s1; s += 18, n += 1) {
            if (kind == DistrictKind::industrial && D.u("treeSparse", n, side + 1) > .35) continue;
            put(run, side, s, out, .9, kTree.gap, false, crown * scale + .2 - .9, run.s0, run.s1, [&](double x, double z, double yaw) {
              const Draws T(seed_, "infill-tree|" + std::to_string(e.id) + "|" + num(side) + "|" + num(n));
              Placer pl = place(T, x, z, yaw - side * kPi / 2);
              tree(pl, 0, 0, scale, plant_kind);
              prop(PropKind::tree, x, z, .35 * scale, false);
            });
          }
        }
      }
      {
        double n = 0;
        for (double s = run.s0 + 24; s < run.s1; s += 72, n += 1) {
          const double third = std::fmod(n, 3);
          const PropKind piece = third == 0 ? PropKind::bench : third == 1 ? PropKind::bin : PropKind::planter;
          const Foot foot = foot_of(piece);
          const double side = std::fmod(n, 2) != 0 ? 1 : -1;
          if (piece == PropKind::bench && slab_w < 2.8) continue;
          const double at_out = kerb_w + slab_w - foot.r - .04;
          if (at_out - (kerb_w + slab_w * .45) < foot.r + .4) continue;
          put(run, side, s, at_out, foot.r, foot.gap, false, kerb_w + .15, run.s0, run.s1, [&](double x, double z, double yaw) {
            Placer pl = place(D, x, z, yaw - side * kPi / 2);
            const double r = furniture(pl, piece);
            prop(piece, x, z, r, true);
          });
        }
      }
      co_yield .995;
    }
  }
}

StreetPlan StreetPlanner::take() {
  const std::string head = sc_.version + "|" + seed_ + "|street";
  for (auto& [key, c] : chunks_) out_.chunks.push_back({head + key, c.district, std::move(c.solids)});
  parts_.resize(out_.props.size());
  for (const auto& p : parts_) {
    if (p) out_.parts.push_back(PropPart{head + p->key, p->from, p->to});
    else out_.parts.push_back(std::nullopt);
  }
  return std::move(out_);
}

Steps StreetPlanner::infra() {
  const InfraSpec& spec = *sc_.infra;
  // ---- the ground nothing goes on.
  for (const Lot& l : city_.lots) obbs_.push_back(l.obb);
  for (const Landmark& l : city_.plan->landmarks) {
    Obb o = l.obb;
    o.hw += 8;
    o.hd += 8;
    obbs_.push_back(o);
  }
  double hashed = 0;
  for (std::size_t i = 0; i < obbs_.size(); ++i) {
    const Obb& o = obbs_[i];
    const double r = dhypot(o.hw, o.hd);
    for (double cx = std::floor((o.x - r) / kLc); cx <= std::floor((o.x + r) / kLc); cx += 1) {
      for (double cz = std::floor((o.z - r) / kLc); cz <= std::floor((o.z + r) / kLc); cz += 1) lot_hash_[cell(cx, cz)].push_back(static_cast<int>(i));
    }
    hashed += 1;
    if (std::fmod(hashed, 64) == 0) co_yield 0.04 * hashed / js::max(1, static_cast<double>(obbs_.size()));
  }
  co_yield 0.04;

  // ---- the ring.
  std::vector<const RoadEdge*> hw;
  std::unordered_map<int, int> degree;
  for (const RoadEdge& e : g_.edges) {
    if (e.cls != RoadClass::highway) continue;
    hw.push_back(&e);
    degree[e.a] += 1;
    degree[e.b] += 1;
  }
  std::vector<const RoadEdge*> ring;
  for (const RoadEdge* e : hw) {
    if (e->a != e->b && degree[e->a] >= 2 && degree[e->b] >= 2) ring.push_back(e);
  }
  for (const RoadEdge* e : ring) ring_ids_.insert(e->id);
  std::vector<const Run*> highway_runs;
  for (const Run& r : runs_) {
    if (r.e->cls == RoadClass::highway) highway_runs.push_back(&r);
  }
  const double highway_count = js::max(1, static_cast<double>(highway_runs.size()));
  const double kerb_hw = sidewalk_of(RoadClass::highway).kerb;
  co_yield 0.05;

  for (std::size_t i = 0; i < g_.nodes.size(); ++i) node_index_.emplace(g_.nodes[i].id, static_cast<int>(i));
  std::unordered_map<int, const RoadEdge*> ring_from;
  for (const RoadEdge* e : ring) ring_from[e->a] = e;
  {
    const RoadEdge* e = ring.empty() ? nullptr : ring[0];
    double n = 1;
    while (e && !exit_number_.count(e->a)) {
      exit_number_[e->a] = n;
      n += 1;
      const auto it = ring_from.find(e->b);
      e = it == ring_from.end() ? nullptr : it->second;
    }
  }

  const std::optional<InfraHighway>& H = spec.highway;
  if (H) {
    double gantry_run = 0;
    for (const Run* run : highway_runs) {
      co_yield 0.05 + 0.04 * gantry_run / highway_count;
      gantry_run += 1;
      const RoadEdge& e = *run->e;
      const Draws& D = run->D;
      const double L = e.path->length - 1;
      if (!ring_ids_.count(e.id) || L < H->gantry_min) continue;
      const double reach = e.half + kerb_hw + 1.4;
      for (double nudge : {0.0, 12.0, -12.0, 24.0, -24.0, 36.0, -36.0}) {
        const double s = L / 2 + nudge;
        const Along q = along(e, s);
        const std::array<Along, 2> legs{spot(e, 1, s, kerb_hw + 1.4), spot(e, -1, s, kerb_hw + 1.4)};
        bool ok = true;
        for (const Along& l : legs) ok = ok && fits(e, l.x, l.z, 0.4, false, kerb_hw + 0.4) && room_at(l.x, l.z, 0.4, 3);
        if (!ok) continue;
        Placer pl = place(D, q.x, q.z, q.yaw);
        const std::vector<GantryBoard> boards = gantry(pl, reach, e.half);
        for (const GantryBoard& b : boards) {
          const int node = b.facing < 0 ? e.b : e.a;
          const Hook h = hook_at(pl, {b.x, b.y, b.z});
          const double yaw = q.yaw + (b.facing < 0 ? kPi : 0);
          const auto number = exit_number_.find(node);
          out_.signs.push_back({fixed1(h[0]) + "," + fixed1(h[2]) + ":exit", "EXIT " + num(number == exit_number_.end() ? 0 : number->second) + "  " + exit_named(node), {b.w, b.h}, {h[0], h[1], h[2]}, {dsin(yaw), dcos(yaw)}});
        }
        for (const Along& l : legs) {
          prop(PropKind::gantry, l.x, l.z, 0.35, false);
          claim(l.x, l.z, 0.4, 3);
        }
        break;
      }
    }
    double camera_run = 0;
    for (const Run* run : highway_runs) {
      co_yield 0.09 + 0.04 * camera_run / highway_count;
      camera_run += 1;
      const RoadEdge& e = *run->e;
      const Draws& D = run->D;
      const double L = e.path->length - 1;
      if (L < 120) continue;
      if (D.u("camera") < H->cameras) {
        const double side = D.u("cameraSide") < 0.5 ? 1 : -1;
        for (double nudge : {0.0, 10.0, -10.0, 20.0, -20.0}) {
          const double s = L * 0.35 + nudge;
          const Along q = spot(e, side, s, kerb_hw + kSignOut);
          if (!fits(e, q.x, q.z, 0.3, false, kerb_hw + 1) || !room_at(q.x, q.z, 0.3, 2) || on_lot(q.x, q.z, 0.5)) continue;
          Placer pl = place(D, q.x, q.z, q.yaw + (side > 0 ? kPi : 0));
          prop(PropKind::camera, q.x, q.z, traffic_camera(pl), false);
          claim(q.x, q.z, 0.3, 2);
          break;
        }
      }
    }
    double wall_run = 0;
    for (const Run* run : highway_runs) {
      co_yield 0.13 + 0.08 * wall_run / highway_count;
      wall_run += 1;
      const RoadEdge& e = *run->e;
      const Draws& D = run->D;
      const double L = e.path->length - 1, STEP = 8;
      for (double side : {1.0, -1.0}) {
        std::vector<std::vector<std::array<Along, 2>>> segs(1);
        for (double s = 4; s + STEP <= L - 4; s += STEP) {
          const Along mid = spot(e, side, s + STEP / 2, 60);
          const bool wants = has(H->sound_walls, district_at(mid.x, mid.z).kind) && block_dist(mid.x, mid.z) < 320 && (!ring_ids_.count(e.id) || side != outside(e, s));
          const Along a = spot(e, side, s, kerb_hw + kWallOut), b = spot(e, side, s + STEP, kerb_hw + kWallOut), m = spot(e, side, s + STEP / 2, kerb_hw + kWallOut);
          bool ok = wants;
          for (const Along* q : {&a, &m, &b}) ok = ok && fits(e, q->x, q->z, 0.3, false, kerb_hw + 3) && room_at(q->x, q->z, 0.3, 0.2) && !on_lot(q->x, q->z, 0.6);
          if (ok) segs.back().push_back({a, b});
          else if (!segs.back().empty()) segs.emplace_back();
        }
        for (const auto& stretch : segs) {
          if (stretch.size() < 5) continue;
          for (const auto& seg : stretch) {
            const Along& a = seg[0];
            const Along& b = seg[1];
            const double x = (a.x + b.x) / 2, z = (a.z + b.z) / 2, len = dhypot(b.x - a.x, b.z - a.z), yaw = datan2(b.x - a.x, b.z - a.z);
            Placer pl = place(D, x, z, side > 0 ? yaw + kPi : yaw);
            wall_panel(pl, len + 0.1, H->wall_height);
            out_.barriers.push_back({x, z, 0.16, len / 2, yaw});
            claim(x, z, len / 2, 0);
          }
        }
      }
    }
    double billboard_run = 0;
    for (const Run* run : highway_runs) {
      co_yield 0.21 + 0.06 * billboard_run / highway_count;
      billboard_run += 1;
      const RoadEdge& e = *run->e;
      const Draws& D = run->D;
      const double L = e.path->length - 1, lo = H->billboards[0], hi = H->billboards[1];
      double s = 60 + D.u("bbPhase") * lo * 0.5, n = 0;
      for (; s < L - 60; s += lo + (hi - lo) * D.u("bbGap", n), n += 1) {
        const double side = D.u("bbSide", n) < 0.62 ? outside(e, s) : -outside(e, s);
        for (double nudge : {0.0, 15.0, -15.0, 30.0}) {
          const Along q = spot(e, side, s + nudge, kerb_hw + kBillboardOut);
          if (!fits(e, q.x, q.z, 5, false, kerb_hw + 4) || !open(q.x, q.z, 7, 1) || !room_at(q.x, q.z, 7, 3)) continue;
          const std::string id = fixed1(q.x) + "," + fixed1(q.z) + ":billboard";
          Placer pl = place(D, q.x, q.z, q.yaw - (side * kPi) / 2);
          prop(PropKind::billboard, q.x, q.z, billboard(pl, id, 9 + 3 * D.u("bbPole", n), 12, 4), false);
          claim(q.x, q.z, 7, 3);
          break;
        }
      }
    }
  }

  // ---- the high-voltage line.
  if (spec.power && !ring.empty()) {
    const InfraPower& P = *spec.power;
    co_yield 0.28;
    const Draws D(seed_, "infra|power");
    struct Pt {
      Along at;
      const RoadEdge* e = nullptr;
      double s = 0;
    };
    std::vector<Pt> pts;
    {
      const RoadEdge* e = ring[0];
      std::unordered_set<int> seen;
      while (e && !seen.count(e->id)) {
        seen.insert(e->id);
        for (double s = 0; s < e->path->length - 1; s += 1) pts.push_back({along(*e, s), e, s});
        const auto it = ring_from.find(e->b);
        e = it == ring_from.end() ? nullptr : it->second;
        co_yield 0.28 + 0.04 * static_cast<double>(seen.size()) / js::max(1, static_cast<double>(ring.size()));
      }
    }
    const double Lr = static_cast<double>(pts.size()), out = kerb_hw + P.offset;
    const bool whole = D.u("whole") < P.whole;
    const double start = std::floor(D.u("start") * Lr), length = whole ? Lr : Lr * (0.4 + 0.35 * D.u("sector"));
    std::vector<std::optional<Spot>> line;
    double last = -kInf;
    {
      double t = 0, k = 0;
      for (; t < length - (whole ? P.spacing[0] * 0.6 : 0); t += P.spacing[0] + (P.spacing[1] - P.spacing[0]) * D.u("span", k), k += 1) {
        co_yield 0.32 + 0.1 * js::min(1, t / js::max(1, length));
        struct Cand {
          double x = 0, z = 0, yaw = 0, at = 0;
        };
        std::optional<Cand> chosen;
        const std::optional<Spot>* before = line.empty() ? nullptr : &line.back();
        for (double nudge : {0.0, 6.0, -6.0, 12.0, -12.0, 18.0, -18.0}) {
          const double at = js_round(t + nudge);
          if (at <= last + P.spacing[0] * 0.6) continue;
          const Pt& q = pts[static_cast<std::size_t>(std::fmod(std::fmod(start + at, Lr) + Lr, Lr))];
          const double side = outside(*q.e, q.s);
          const Along pl = spot(*q.e, side, q.s, out);
          if (!tower_at(pl.x, pl.z, q.at.yaw, P.height * 0.1 + 0.3, P)) continue;
          const Cand cand{pl.x, pl.z, q.at.yaw, at};
          if (!before || !*before || span_clears(**before, trial(D, pl.x, pl.z, q.at.yaw, P), P)) {
            chosen = cand;
            break;
          }
          if (!chosen) chosen = cand;
        }
        if (chosen) {
          last = chosen->at;
          line.push_back(raise(D, chosen->x, chosen->z, chosen->yaw, P));
        } else line.push_back(std::nullopt);
      }
    }
    const double span_max = P.spacing[1] * 1.8;
    const auto linked = [&](const std::optional<Spot>& a, const std::optional<Spot>& b) { return a && b && dhypot(a->x - b->x, a->z - b->z) < span_max; };
    for (std::size_t i = 0; i + 1 < line.size(); i += 1) {
      if (linked(line[i], line[i + 1])) string_span(D, *line[i], *line[i + 1], 1, P);
      if (i % 8 == 0) co_yield 0.42 + 0.04 * static_cast<double>(i) / js::max(1, static_cast<double>(line.size()));
    }
    if (whole && !line.empty() && linked(line.back(), line[0])) string_span(D, *line.back(), *line[0], 1, P);

    std::vector<Spot> standing;
    for (const auto& t : line) {
      if (t) standing.push_back(*t);
    }
    if (standing.size() > 3 && (!p_.grid.feeds.empty() || D.u("radial") < P.radial)) {
      std::optional<XZ> feed_at;
      if (!p_.grid.feeds.empty()) {
        std::vector<XZ> sorted = p_.grid.feeds;
        std::stable_sort(sorted.begin(), sorted.end(), [](const XZ& a, const XZ& b) {
          const double d = dhypot(a.x, a.z) - dhypot(b.x, b.z);
          return d != 0 ? d < 0 : a.x < b.x;
        });
        feed_at = sorted[0];
      }
      Spot from;
      if (feed_at) {
        from = standing[0];
        for (std::size_t i = 1; i < standing.size(); ++i) {
          if (dhypot(standing[i].x - feed_at->x, standing[i].z - feed_at->z) < dhypot(from.x - feed_at->x, from.z - feed_at->z)) from = standing[i];
        }
      } else from = standing[static_cast<std::size_t>(1 + std::floor(D.u("radialAt") * (static_cast<double>(standing.size()) - 2)))];
      const double tx = feed_at ? feed_at->x - from.x : from.x, tz = feed_at ? feed_at->z - from.z : from.z, dh = dhypot(tx, tz), d = dh != 0 ? dh : 1;
      const double ux = tx / d, uz = tz / d, yaw = datan2(ux, uz);
      const auto& bounds = g_.bounds;
      const double edge = js::max(js::max(-bounds[0], bounds[2]), js::max(-bounds[1], bounds[3])) + 70;
      Spot prev = from;
      for (double k = 1; k < 20; k += 1) {
        co_yield 0.47 + 0.03 * k / 20;
        const double r = k * (P.spacing[0] + 4), x = from.x + ux * r, z = from.z + uz * r;
        if (js::max(std::fabs(x), std::fabs(z)) > edge || (feed_at && r > d)) break;
        if (!tower_at(x, z, yaw, P.height * 0.1 + 0.3, P)) continue;
        Spot t = raise(D, x, z, yaw, P);
        if (dhypot(t.x - prev.x, t.z - prev.z) < span_max) string_span(D, prev, t, 1, P);
        prev = std::move(t);
      }
    }
    co_yield 0.5;
    if (!p_.grid.substations.empty() && !standing.empty()) feed(D, standing, P, P.height * 0.75);
  }

  // ---- utility poles.
  if (spec.poles) {
    const InfraPoles& U = *spec.poles;
    double pole_run = 0;
    const double run_count = js::max(1, static_cast<double>(runs_.size()));
    for (const Run& run : runs_) {
      co_yield 0.56 + 0.08 * pole_run / run_count;
      pole_run += 1;
      const RoadEdge& e = *run.e;
      const Draws& D = run.D;
      if (run.highway || !has(U.districts, run.kind) || !has(U.roads, e.cls) || run.s1 - run.s0 < U.every) continue;
      const Sidewalk sw = sidewalk_of(e.cls);
      const double out = sw.kerb + sw.slab - 0.45, side = D.u("poleSide") < 0.5 ? 1 : -1;
      std::optional<Spot> prev;
      double s = run.s0 + D.u("polePhase") * U.every * 0.5, n = 0;
      for (; s <= run.s1; s += U.every * (0.9 + 0.2 * D.u("poleGap", n)), n += 1) {
        std::optional<Spot> placed;
        for (double nudge : {0.0, 1.5, -1.5, 3.0, -3.0}) {
          const double t = s + nudge;
          if (t < run.s0 || t > run.s1) continue;
          const Along q = spot(e, side, t, out);
          if (!fits(e, q.x, q.z, 0.2, false, sw.kerb + 0.3) || !room_at(q.x, q.z, 0.2, 1.5) || by_door(q.x, q.z, 0.2)) continue;
          Placer pl = place(D, q.x, q.z, q.yaw - (side * kPi) / 2);
          const HookedPiece u = utility_pole(pl, U.height, D.u("can", n) < U.transformer);
          prop(PropKind::pole, q.x, q.z, u.r, false);
          claim(q.x, q.z, 0.2, 1.5);
          placed = in_world(pl, q.x, q.z, u.hooks);
          break;
        }
        if (placed && prev && dhypot(placed->x - prev->x, placed->z - prev->z) < U.every * 1.7) {
          const double mx = (placed->x + prev->x) / 2, mz = (placed->z + prev->z) / 2;
          const auto at = streets_.at(mx, mz);
          const double span = dhypot(placed->x - prev->x, placed->z - prev->z);
          bool ok = at && at->kerb > sw.kerb && at->kerb < sw.kerb + sw.slab && !on_lot(mx, mz, 0.2);
          for (std::size_t i = 0; ok && i < prev->hooks.size(); ++i) ok = sag_clears(prev->hooks[i], placed->hooks[i], span * 0.025, 5.5, 4);
          if (ok) {
            std::vector<PlantSpot> no_plants;
            std::vector<AdSlotSpec> no_ads;
            Placer wp = placer_at(D, 0, 0, 0, chunk_at(mx, mz), no_plants, no_ads);
            for (std::size_t i = 0; i < prev->hooks.size(); ++i) wire(wp, 0, prev->hooks[i], placed->hooks[i], span * 0.025, 2, 0.03);
          }
        }
        prev = std::move(placed);
      }
    }
  }

  // ---- guard rails round the highway's tighter bends.
  if (H) {
    double rail_index = 0;
    for (const Run* run : highway_runs) {
      co_yield 0.65 + 0.07 * rail_index / highway_count;
      rail_index += 1;
      const RoadEdge& e = *run->e;
      const Draws& D = run->D;
      const int L = e.path->length - 1, SEG = 4;
      std::vector<int> bent;
      for (int s = 0; s <= L; s += 1) {
        const int i0 = std::max(0, s - 6), i1 = std::min(L, s + 6);
        double dy = e.path->yaw[static_cast<std::size_t>(i1)] - e.path->yaw[static_cast<std::size_t>(i0)];
        dy = datan2(dsin(dy), dcos(dy));
        const double k = i1 > i0 ? dy / (i1 - i0) : 0;
        bent.push_back(std::fabs(k) > H->rail_curve ? (k > 0 ? -1 : 1) : 0);
      }
      for (int s = 6; s + SEG <= L - 6; s += SEG) {
        const int side = bent[static_cast<std::size_t>(s)];
        if (!side || bent[static_cast<std::size_t>(s + SEG)] != side) continue;
        const Along a = spot(e, side, s, kerb_hw + kRailOut), b = spot(e, side, s + SEG, kerb_hw + kRailOut);
        const double x = (a.x + b.x) / 2, z = (a.z + b.z) / 2;
        const auto clear_of = [&](double px, double pz) {
          const auto at = streets_.at(px, pz);
          return (!at || (at->cls == RoadClass::highway && at->kerb >= kerb_hw + 0.4) || at->kerb >= 3) && clear(px, pz, 0.15);
        };
        if (!clear_of(a.x, a.z) || !clear_of(b.x, b.z) || !clear_of(x, z)) continue;
        const double len = dhypot(b.x - a.x, b.z - a.z), yaw = datan2(b.x - a.x, b.z - a.z);
        Placer pl = place(D, x, z, side > 0 ? yaw + kPi : yaw);
        rail_run(pl, len);
        out_.barriers.push_back({x, z, 0.12, len / 2, yaw});
      }
    }
  }

  if (height_) {
    for (const Run& run : runs_) {
      const RoadEdge& e = *run.e;
      const Draws& D = run.D;
      if (e.bridge) continue;
      std::vector<double> xs, zs, ys;
      for (double s = run.s0 + 6; s <= run.s1 - 6; s += 4) {
        const Along q = along(e, s);
        xs.push_back(q.x);
        zs.push_back(q.z);
        ys.push_back(y_at(q.x, q.z));
      }
      const Sidewalk sw = sidewalk_of(e.cls);
      const double out = sw.kerb + sw.slab;
      const std::array<double, 1> half{out};
      const auto guards = road_guards(xs, zs, ys, half, [&](double x, double z) { return y_at(x, z); }, e.cls == RoadClass::highway, [&](double x, double z, double) {
        const auto at = streets_.at(x, z);
        if (!(!at || (at->road.edge == e.id && at->kerb > out - .2))) return false;
        if (!clear(x, z, .15) || by_door(x, z, .4)) return false;
        for (const StreetBarrier& b : out_.barriers) {
          if (sq(b.x - x) + sq(b.z - z) < 16) return false;
        }
        return true;
      });
      for (const RoadGuard& g : guards) {
        Placer pl = place(D, g.x, g.z, g.yaw);
        if (g.material == GuardMaterial::concrete) add_box(pl, 1, 0, g.height / 2, 0, g.hw, g.height / 2, g.hd, S::plinth);
        else rail_run(pl, g.hd * 2);
        out_.barriers.push_back({g.x, g.z, g.hw, g.hd, g.yaw, g, g.y - .2, g.y + g.height});
      }
      co_yield .72;
    }
  }

  // ---- radio masts on the high ground.
  if (spec.masts) {
    const InfraMasts& M = *spec.masts;
    co_yield 0.73;
    const Draws D(seed_, "infra|masts");
    const double want = M.count[0] + std::floor((M.count[1] - M.count[0] + 1) * D.u("count"));
    const double x0 = g_.bounds[0], z0 = g_.bounds[1], x1 = g_.bounds[2], z1 = g_.bounds[3];
    struct Cand {
      double x = 0, z = 0, y = 0;
    };
    std::vector<Cand> cands;
    for (double z = z0 + 30; z < z1 - 30; z += 24) {
      co_yield 0.73 + 0.06 * (z - z0) / js::max(1, z1 - z0);
      for (double x = x0 + 30; x < x1 - 30; x += 24) {
        const double jx = x + (D.u("mx", js_round(x), js_round(z)) - 0.5) * 12, jz = z + (D.u("mz", js_round(x), js_round(z)) - 0.5) * 12;
        if (dhypot(jx, jz) > city_.site().size / 2 - 20 || !open(jx, jz, 4, 6) || !room_at(jx, jz, 4, 4)) continue;
        const double tie = D.u("tie", js_round(jx), js_round(jz));
        cands.push_back({jx, jz, height_ ? y_at(jx, jz) + tie * 0.01 : tie});
      }
    }
    std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
      if (a.y != b.y) return a.y > b.y;
      if (a.x != b.x) return a.x < b.x;
      return a.z < b.z;
    });
    std::vector<Cand> chosen;
    for (const Cand& q : cands) {
      if (static_cast<double>(chosen.size()) >= want) break;
      bool near = false;
      for (const Cand& o : chosen) near = near || dhypot(o.x - q.x, o.z - q.z) < 350;
      if (near) continue;
      const double at = static_cast<double>(chosen.size()), Hm = M.height[0] + (M.height[1] - M.height[0]) * D.u("h", at);
      Placer pl = place(D, q.x, q.z, D.u("yaw", at) * kPi * 2);
      prop(PropKind::mast, q.x, q.z, radio_mast(pl, Hm), false);
      claim(q.x, q.z, 3, 4);
      chosen.push_back(q);
    }
  }

  if (spec.cover) {
    Steps cover = ground_cover();
    while (cover.next()) co_yield 0.8 + 0.19 * cover.value();
  }
}

bool StreetPlanner::plant(const Draws& D, PlantKind kind, double x, double z, double scale) {
  const double r = sc_.crowns[static_cast<std::size_t>(kind)].value_or(1) * scale;
  const auto at = streets_.at(x, z);
  const bool low = kind == PlantKind::grass || kind == PlantKind::flowers;
  const std::uint64_t key = cell(std::floor(x / 1.5), std::floor(z / 1.5));
  if (taken_.count(key)) return false;
  if (at) {
    if (at->kerb - r < at->kerb_w + at->slab_w - (low ? 0.5 : 0) || at->crossing || at->near_crossing) return false;
    if (!low && at->kerb - r < at->kerb_w + at->slab_w + 1.5 && (at->sight || at->box)) return false;
  }
  if (on_lot(x, z, low ? r * 0.3 : r * 0.7) || !clear(x, z, low ? 0 : r * 0.5)) return false;
  taken_.insert(key);
  out_.plants.push_back({kind, x, y_at(x, z), z, scale, std::floor(D.u("seed", plant_n_) * 1e6)});
  plant_n_ += 1;
  return true;
}

void StreetPlanner::clump(const Draws& D, double x, double z, double reach, double k, bool rich, double tag) {
  for (double i = 0; i < k; i += 1) {
    const double a = D.u("ca", tag, i) * kPi * 2, d = reach * (0.35 + 0.65 * D.u("cd", tag, i)), roll = D.u("ck", tag, i);
    const PlantKind kind = rich ? (roll < 0.35 ? PlantKind::bush : roll < 0.6 ? PlantKind::flowers : PlantKind::grass) : roll < 0.15 ? PlantKind::bush : PlantKind::grass;
    plant(D, kind, x + dsin(a) * d, z + dcos(a) * d, kind == PlantKind::bush ? 0.55 + 0.35 * D.u("cs", tag, i) : 0.7 + 0.6 * D.u("cs", tag, i));
  }
}

Steps StreetPlanner::ground_cover() {
  const InfraCover& spec = *sc_.infra->cover;
  const Draws D(seed_, "infra|cover");
  const auto lush = [&](double x, double z) { return has(spec.lush, district_at(x, z).kind); };
  double tag = 0;
  double foot = 0;
  const std::size_t prop_total = out_.props.size();
  for (std::size_t i = 0; i < prop_total; ++i) {
    const PropSpot p = out_.props[i];
    const bool yield_now = std::fmod(foot, 16) == 0;
    foot += 1;
    if (yield_now) co_yield 0.2 * foot / js::max(1, static_cast<double>(prop_total));
    double reach = -1;
    switch (p.kind) {
      case PropKind::pole: reach = 1.2; break;
      case PropKind::pylon: reach = 4.5; break;
      case PropKind::mast: reach = 3.5; break;
      case PropKind::billboard: reach = 1.6; break;
      case PropKind::sign: reach = 0.9; break;
      case PropKind::camera: reach = 1; break;
      case PropKind::gantry: reach = 1.2; break;
      case PropKind::lamp: reach = 1; break;
      default: break;
    }
    if (reach < 0) continue;
    const auto at = streets_.at(p.x, p.z);
    const bool hw = !at || at->cls == RoadClass::highway;
    if (p.kind == PropKind::lamp && !hw) continue;
    const double dn = density(spec, p.x, p.z, hw && p.kind != PropKind::pole), k = js_round((p.kind == PropKind::pylon && p.r > 1 ? 7 : 3) * js::min(1, dn + 0.35));
    if (dn > 0) clump(D, p.x, p.z, p.kind == PropKind::pylon && p.r < 1 ? 1.2 : reach + p.r * 0.5, k, !hw && lush(p.x, p.z), tag);
    tag += 1;
  }
  double barrier = 0;
  const double barrier_total = js::max(1, static_cast<double>(out_.barriers.size()));
  for (const StreetBarrier& b : out_.barriers) {
    const bool yield_now = std::fmod(barrier, 16) == 0;
    barrier += 1;
    if (yield_now) co_yield 0.2 + 0.15 * barrier / barrier_total;
    const double fx = dsin(b.yaw), fz = dcos(b.yaw);
    const auto side_of = [&](double s) {
      const auto at = streets_.at(b.x + fz * s * 1.5, b.z - fx * s * 1.5);
      return at ? at->kerb : kInf;
    };
    const double s0 = side_of(1), s1 = side_of(-1);
    const double s = s0 >= s1 ? 1 : -1, dn = density(spec, b.x, b.z, true);
    for (double t = -b.hd; t <= b.hd; t += 2.5) {
      const double at = js_round(t * 4);
      if (D.u("bar", tag, at) >= dn * 0.8) continue;
      const double off = b.hw + 0.5 + D.u("barOff", tag, at) * 1.2;
      plant(D, D.u("barK", tag, at) < 0.3 ? PlantKind::bush : PlantKind::grass, b.x + fx * t + fz * s * off, b.z + fz * t - fx * s * off, 0.6 + 0.4 * D.u("barS", tag, at));
    }
    tag += 1;
  }
  double roadside = 0;
  const double run_total = js::max(1, static_cast<double>(runs_.size()));
  for (const Run& run : runs_) {
    co_yield 0.35 + 0.3 * roadside / run_total;
    roadside += 1;
    const RoadEdge& e = *run.e;
    const double L = e.path->length - 1, id = e.id;
    const bool hw = e.cls == RoadClass::highway;
    const Sidewalk sw = sidewalk_of(e.cls);
    const double step = hw ? 9 : 14;
    double s = run.s0 + 2, i = 0;
    for (; s < run.s1 - 2; s += step, i += 1) {
      for (double side : {1.0, -1.0}) {
        const Along q = spot(e, side, s, 0);
        const double dn = density(spec, q.x, q.z, hw);
        if (D.u("edge", id * 2 + (side > 0 ? 0 : 1), i) >= dn * (hw ? 0.9 : 0.55)) continue;
        const double out = hw ? sw.kerb + 3 + D.u("edgeOut", id, i) * 9 : sw.kerb + sw.slab + 0.1 + D.u("edgeOut", id, i) * 0.3;
        const Along p = spot(e, side, s + D.u("edgeS", id, i) * step * 0.6, out);
        const double roll = D.u("edgeK", id * 2 + (side > 0 ? 0 : 1), i);
        const bool rich = !hw && lush(p.x, p.z);
        const PlantKind kind = hw ? (roll < 0.3 ? PlantKind::bush : PlantKind::grass) : rich ? (roll < 0.25 ? PlantKind::hedge : roll < 0.55 ? PlantKind::flowers : PlantKind::grass) : roll < 0.12 ? PlantKind::flowers : PlantKind::grass;
        plant(D, kind, p.x, p.z, kind == PlantKind::hedge ? 0.5 : kind == PlantKind::bush ? 0.6 + 0.4 * D.u("edgeSc", id, i) : 0.7 + 0.5 * D.u("edgeSc", id, i));
        if (hw && L > 0 && roll < 0.3) clump(D, p.x, p.z, 2, 2, false, 100000 + id * 1000 + i);
      }
    }
  }
  double max_gap = spec.highway ? js::max(0, *spec.highway) : 0;
  for (const auto& v : spec.density) {
    if (v) max_gap = js::max(max_gap, *v);
  }
  double block = 0;
  const auto& blocks = city_.plan->blocks;
  const double block_total = js::max(1, static_cast<double>(blocks.size()));
  for (const Block& b : blocks) {
    co_yield 0.65 + 0.35 * block / block_total;
    block += 1;
    const auto& q = b.corners;
    double x_lo = kInf, x_hi = -kInf, z_lo = kInf, z_hi = -kInf;
    for (const auto& c : q) {
      x_lo = js::min(x_lo, c[0]);
      x_hi = js::max(x_hi, c[0]);
      z_lo = js::min(z_lo, c[1]);
      z_hi = js::max(z_hi, c[1]);
    }
    const auto inside = [&](double x, double z) {
      int pos = 0, neg = 0;
      for (std::size_t i = 0; i < 4; i += 1) {
        const double ax = q[i][0], az = q[i][1], bx = q[(i + 1) % 4][0], bz = q[(i + 1) % 4][1], k = (bx - ax) * (z - az) - (bz - az) * (x - ax);
        if (k >= 0) pos += 1;
        if (k <= 0) neg += 1;
      }
      return pos == 4 || neg == 4;
    };
    const double id = b.id;
    double z = z_lo + 3, j = 0;
    for (; z < z_hi; z += 7, j += 1) {
      double x = x_lo + 3, i = 0;
      for (; x < x_hi; x += 7, i += 1) {
        const double jx = x + (D.u("gx", id * 97 + i, j) - 0.5) * 5, jz = z + (D.u("gz", id * 97 + i, j) - 0.5) * 5;
        if (!inside(jx, jz)) continue;
        const double roll = D.u("gk", id * 97 + i, j), gap = D.u("gap", id * 97 + i, j);
        if (gap >= max_gap * 0.5) continue;
        const DistrictKind district = district_at(jx, jz).kind;
        if (gap >= spec.density[static_cast<std::size_t>(district)].value_or(0) * 0.5) continue;
        const bool rich = has(spec.lush, district);
        const PlantKind kind = rich ? (roll < 0.3 ? PlantKind::bush : roll < 0.45 ? PlantKind::hedge : roll < 0.65 ? PlantKind::flowers : PlantKind::grass) : roll < 0.2 ? PlantKind::bush : PlantKind::grass;
        plant(D, kind, jx, jz, kind == PlantKind::hedge ? 0.6 : kind == PlantKind::bush ? 0.7 + 0.4 * D.u("gs", id, i * 131 + j) : 0.8 + 0.5 * D.u("gs", id, i * 131 + j));
      }
    }
  }
}

void StreetPlanner::feed(const Draws& D, const std::vector<Spot>& towers, const InfraPower& P, double height) {
  std::vector<XZ> subs = p_.grid.substations;
  std::stable_sort(subs.begin(), subs.end(), [](const XZ& a, const XZ& b) {
    const double d = dhypot(a.x, a.z) - dhypot(b.x, b.z);
    return d != 0 ? d < 0 : a.x < b.x;
  });
  const XZ sub = subs[0];
  std::vector<std::pair<int, double>> dist;
  std::unordered_map<int, std::size_t> dist_at;
  std::unordered_map<int, int> via;
  const auto dist_of = [&](int n) {
    const auto it = dist_at.find(n);
    return it == dist_at.end() ? kInf : dist[it->second].second;
  };
  const auto set_dist = [&](int n, double d) {
    const auto it = dist_at.find(n);
    if (it == dist_at.end()) {
      dist_at[n] = dist.size();
      dist.emplace_back(n, d);
    } else dist[it->second].second = d;
  };
  const RoadNode* target = &g_.nodes[0];
  for (std::size_t i = 1; i < g_.nodes.size(); ++i) {
    const RoadNode& n = g_.nodes[i];
    if (dhypot(n.x - sub.x, n.z - sub.z) < dhypot(target->x - sub.x, target->z - sub.z)) target = &n;
  }
  set_dist(target->id, 0);
  std::set<int> frontier{target->id};
  while (!frontier.empty()) {
    int u = -1;
    double du = kInf;
    for (int n : frontier) {
      const double d = dist_of(n);
      if (d < du || (d == du && n < u)) {
        du = d;
        u = n;
      }
    }
    frontier.erase(u);
    for (int id : g_.at[static_cast<std::size_t>(node_index_.at(u))]) {
      const RoadEdge& e = g_.edges[static_cast<std::size_t>(id)];
      if (e.cls != RoadClass::arterial) continue;
      const int v = e.a == u ? e.b : e.a;
      const double nd = du + e.path->length;
      if (nd < dist_of(v)) {
        set_dist(v, nd);
        via[v] = id;
        frontier.insert(v);
      }
    }
  }
  int start = -1;
  double best = kInf;
  for (const auto& [n, d] : dist) {
    bool on_highway = false;
    for (int id : g_.at[static_cast<std::size_t>(node_index_.at(n))]) on_highway = on_highway || g_.edges[static_cast<std::size_t>(id)].cls == RoadClass::highway;
    if (on_highway && d < best) {
      best = d;
      start = n;
    }
  }
  if (start < 0) return;
  const RoadNode& s_node = g_.nodes[static_cast<std::size_t>(node_index_.at(start))];
  const Spot* nearest = &towers[0];
  for (std::size_t i = 1; i < towers.size(); ++i) {
    if (dhypot(towers[i].x - s_node.x, towers[i].z - s_node.z) < dhypot(nearest->x - s_node.x, nearest->z - s_node.z)) nearest = &towers[i];
  }
  Spot prev = *nearest;
  if (dhypot(prev.x - s_node.x, prev.z - s_node.z) > 160) return;
  const double side = D.u("feedSide") < 0.5 ? 1 : -1;
  for (int n = start; via.count(n);) {
    const RoadEdge& e = g_.edges[static_cast<std::size_t>(via[n])];
    const bool fwd = e.a == n;
    const double L = e.path->length - 1;
    const Sidewalk sw = sidewalk_of(e.cls);
    const auto run = std::find_if(runs_.begin(), runs_.end(), [&](const Run& r) { return r.e->id == e.id; });
    for (double k = 1; k * 50 < L; k += 1) {
      const double t = fwd ? k * 50 : L - k * 50;
      if (t < run->s0 || t > run->s1) continue;
      const double sd = fwd ? side : -side;
      const Along q = spot(e, sd, t, sw.kerb + sw.slab - 0.55);
      if (!fits(e, q.x, q.z, 0.45, false, sw.kerb + 0.3) || !room_at(q.x, q.z, 0.45, 2) || by_door(q.x, q.z, 0.45)) continue;
      Placer pl = place(D, q.x, q.z, sd > 0 ? q.yaw + kPi : q.yaw);
      const HookedPiece s = steel_pole(pl, height);
      out_.props.push_back({std::nullopt, PropKind::pylon, q.x, q.z, s.r, false});
      claim(q.x, q.z, 0.45, 2);
      Spot t2 = in_world(pl, q.x, q.z, s.hooks);
      if (dhypot(t2.x - prev.x, t2.z - prev.z) < 160) string_span(D, prev, t2, 1, P);
      prev = std::move(t2);
    }
    n = fwd ? e.b : e.a;
  }
}

struct PlanStreetsSteps::State {
  explicit State(StreetPlanning p) : planner(std::move(p)) {}
  StreetPlanner planner;
  std::optional<Steps> steps;
};

PlanStreetsSteps::PlanStreetsSteps(StreetPlanning p) : s_(std::make_unique<State>(std::move(p))) { s_->steps.emplace(s_->planner.run()); }
PlanStreetsSteps::~PlanStreetsSteps() = default;
bool PlanStreetsSteps::step() { return s_->steps->next(); }
double PlanStreetsSteps::progress() const { return s_->steps->value(); }
StreetPlan PlanStreetsSteps::finish() {
  while (step()) {
  }
  return s_->planner.take();
}

StreetPlan plan_streets(const StreetPlanning& p) {
  PlanStreetsSteps steps(p);
  return steps.finish();
}

std::shared_ptr<const StreetPlan> streets_of(const StreetPlanning& p) {
  if (!p.grid.driveways.empty() || !p.grid.substations.empty() || !p.grid.feeds.empty()) return std::make_shared<const StreetPlan>(plan_streets(p));
  struct Held {
    StreetPlanning p;
    StreetPlan plan;
  };
  using Key = std::tuple<const StreetCatalogue*, const City*, const CityHeight*>;
  static std::mutex lock;
  static std::map<Key, std::weak_ptr<const StreetPlan>> table;
  const Key key{p.sc.get(), p.city.get(), p.height.get()};
  std::lock_guard guard(lock);
  if (auto got = table[key].lock()) return got;
  auto held = std::make_shared<Held>(Held{p, plan_streets(p)});
  std::shared_ptr<const StreetPlan> out(held, &held->plan);
  table[key] = out;
  return out;
}

const StreetChunk* street_chunk(const StreetPlan& plan, std::string_view key) {
  const std::string tail = "|street" + std::string(key);
  for (const StreetChunk& c : plan.chunks) {
    if (c.key == key || (c.key.size() >= tail.size() && c.key.compare(c.key.size() - tail.size(), tail.size(), tail) == 0)) return &c;
  }
  return nullptr;
}

}  // namespace keel
