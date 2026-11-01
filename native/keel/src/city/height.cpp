// packages/city/src/height.ts. The generator's yields become a state machine: each step does one bounded stretch. A road grades whole
// in a step (keel_elevation's grade_corridor), where the TS may yield inside a long one: the bits are the same either way.
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

#include "keel/city.hpp"
#include "keel/plain.hpp"
#include "shared.hpp"
#include "terrace.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kMaxGrade[] = {0.05, 0.06, 0.08, 0.1, 0.06, 0.045};
constexpr double kRelief[] = {0.8, 3, 0.6, 0.8, 0.3, 1.8, 4.5};
constexpr double kHillScale = 760, kOverlookLift = 7, kOverlookRelief = 5, kRoadBlend = 12, kJunctionBlend = 8, kPadBlend = 4, kPadMargin = 1;
constexpr int kRank[] = {0, 1, 2, 3, 1, 0};
constexpr double kBridgeClear = 16, kBridgeBlend = 1.5, kDeckShadow = 16;

double profile_at(const CorridorProfile& p, double s) {
  const std::vector<double>& ss = p.s;
  const std::vector<double>& y = p.y;
  if (s <= ss[0]) return y[0];
  if (s >= ss.back()) return y.back();
  int lo = 0, hi = static_cast<int>(ss.size()) - 1;
  while (hi - lo > 1) {
    const int m = (lo + hi) >> 1;
    if (ss[idx(m)] <= s) lo = m;
    else hi = m;
  }
  const double t = (s - ss[idx(lo)]) / or_one(ss[idx(hi)] - ss[idx(lo)]);
  return y[idx(lo)] + (y[idx(hi)] - y[idx(lo)]) * t;
}

/** The land's typical steepest: bridge decks left out, and of the rest the steepest 0.5%. */
double slope_without_decks(double slope, const HeightGrid& g, const std::vector<std::uint8_t>& decks) {
  std::vector<double> s;
  const auto near = [&](int i, int j) {
    for (int dj = -2; dj <= 2; ++dj) {
      for (int di = -2; di <= 2; ++di) {
        const int a = i + di, b = j + dj;
        if (a >= 0 && b >= 0 && a < g.w && b < g.h && decks[idx(b * g.w + a)]) return true;
      }
    }
    return false;
  };
  for (int j = 0; j < g.h; ++j) {
    for (int i = 0; i < g.w; ++i) {
      const std::size_t k = idx(j * g.w + i);
      const double v = g.data[k];
      double m = 0;
      if (i + 1 < g.w) m = js::max(m, std::fabs(static_cast<double>(g.data[k + 1]) - v) / g.cell);
      if (j + 1 < g.h) m = js::max(m, std::fabs(static_cast<double>(g.data[k + idx(g.w)]) - v) / g.cell);
      if (m > 0.5 && !near(i, j)) s.push_back(m);
    }
  }
  if (s.empty()) return js::min(slope, 1);
  std::sort(s.begin(), s.end());
  const double land = static_cast<double>(g.w) * g.h, drop = std::floor(land * 0.005), kept = static_cast<double>(s.size()) - 1 - drop;
  return js::min(slope, js::max(1, kept >= 0 ? s[static_cast<std::size_t>(kept)] : 1));
}

std::vector<std::uint8_t> raise_bridges(const City& city, HeightGrid& land) {
  std::vector<std::uint8_t> raised(idx(land.w * land.h));
  const RoadGraph& g = city.graph();
  const CitySite& site = city.site();
  const double top = kSeaLevel + kBridgeClear;
  const auto ground = [&](double x, double z) -> double {
    const int i = static_cast<int>(js::max(0, js::min(land.w - 1, js_round((x - land.x0) / land.cell)))), j = static_cast<int>(js::max(0, js::min(land.h - 1, js_round((z - land.z0) / land.cell))));
    return land.data[idx(j * land.w + i)];
  };
  const auto wet = [&](double x, double z) { return ground(x, z) < kSeaLevel + 0.5 || ground_at(site, x, z).biome == Biome::ocean; };
  for (const RoadEdge& e : g.edges) {
    if (!e.bridge) continue;
    const Path& p = *e.path;
    const int L = p.length;
    const double grade = max_grade(e.cls) * 0.8;
    const double h0 = wet(p.x[0], p.z[0]) ? top : ground(p.x[0], p.z[0]), h1 = wet(p.x[idx(L - 1)], p.z[idx(L - 1)]) ? top : ground(p.x[idx(L - 1)], p.z[idx(L - 1)]);
    const double reach = e.half + 2.5;
    for (int s = 0; s < L; ++s) {
      const double want = js::min(top, js::min(h0 + s * grade, h1 + (L - 1 - s) * grade));
      const double cx = p.x[idx(s)], cz = p.z[idx(s)], out = reach + kDeckShadow;
      const int i0 = static_cast<int>(js::max(0, std::floor((cx - out - land.x0) / land.cell))), i1 = static_cast<int>(js::min(land.w - 1, std::ceil((cx + out - land.x0) / land.cell)));
      const int j0 = static_cast<int>(js::max(0, std::floor((cz - out - land.z0) / land.cell))), j1 = static_cast<int>(js::min(land.h - 1, std::ceil((cz + out - land.z0) / land.cell)));
      for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
          const double x = land.x0 + i * land.cell, z = land.z0 + j * land.cell;
          const double d2 = (x - cx) * (x - cx) + (z - cz) * (z - cz);
          if (d2 > (reach + kDeckShadow) * (reach + kDeckShadow)) continue;
          const std::size_t k = idx(j * land.w + i);
          raised[k] = 1;
          if (d2 <= reach * reach && land.data[k] < want) land.data[k] = static_cast<float>(want);
        }
      }
    }
  }
  return raised;
}

}  // namespace

double max_grade(RoadClass cls) { return kMaxGrade[static_cast<int>(cls)]; }

double CityHeight::pad(const Lot& lot) const {
  const auto it = pads.find(lot.key);
  return it != pads.end() ? it->second : height_at(lot.obb.x, lot.obb.z);
}
double CityHeight::road_at(int edge, double s) const { return profile_at(profiles[idx(edge)], s); }
double CityHeight::pavement_at(double x, double z, std::optional<int> edge) const {
  if (edge && *edge >= 0 && idx(*edge) < graph->edges.size()) {
    const RoadEdge& e = graph->edges[idx(*edge)];
    return road_at(e.id, locate(*e.path, x, z).s);
  }
  const auto at = field->at(x, z);
  return at ? road_at(at->edge, at->s) : height_at(x, z);
}
std::array<double, 2> CityHeight::under(double x, double z, double hw, double hd, double yaw) const { return range_under(grid, x, z, hw, hd, dcos(yaw), dsin(yaw)); }

struct CityHeightSteps::State {
  enum Stage { kCoarse, kHills, kLandRows, kBridges, kRoads, kBlocks, kLots, kDone };
  std::shared_ptr<const City> city;
  const RoadGraph& g;
  const CitySite& site;
  double cell;
  Stage stage = kCoarse;
  double seen = 0;
  HeightGrid land, coarse, lift;
  struct Relief {
    double cx, cz, amplitude, lift;
  };
  std::vector<Relief> relief;
  std::unique_ptr<HillSteps> hills;
  int row = 0;
  std::size_t at = 0;
  std::vector<std::uint8_t> decks;
  HeightGrid natural;
  std::map<int, double> reach;
  std::map<int, int> node_index;
  std::vector<double> node_h;
  LockGrid lock;
  std::vector<const RoadEdge*> order;
  std::optional<TerraceRoads> roads;
  std::optional<TerraceIndex> ix;
  std::map<int, Terrace> terraces;
  std::set<int> claimed;
  std::shared_ptr<CityHeight> out;

  State(std::shared_ptr<const City> c, double cell_) : city(std::move(c)), g(city->graph()), site(city->site()), cell(cell_), out(std::make_shared<CityHeight>()) { start(); }

  std::array<double, 2> character(double x, double z) const {
    double sw = 0, sa = 0, sl = 0;
    for (const Relief& r : relief) {
      const double w = 1 / ((r.cx - x) * (r.cx - x) + (r.cz - z) * (r.cz - z) + 2500);
      sw += w;
      sa += w * r.amplitude;
      sl += w * r.lift;
    }
    return sw != 0 ? std::array<double, 2>{sa / sw, sl / sw} : std::array<double, 2>{6, 0};
  }
  double pad_of(int id) const {
    const auto it = reach.find(id);
    if (it != reach.end()) return it->second;
    return g.at[idx(node_index.at(id))].size() >= 2 ? junction_radius(g, id) + 1 : 0;
  }
  void start() {
    const CityPlan& plan = *city->plan;
    const Draws D(site.seed, "height");
    std::map<int, DistrictKind> kind_of;
    for (const Lot& l : city->lots) kind_of[l.block] = plan.districts[idx(l.district)].kind;
    std::vector<const District*> hilly;
    for (const District& d : plan.districts) {
      if (d.kind == DistrictKind::suburb || d.kind == DistrictKind::midtown) hilly.push_back(&d);
    }
    std::set<int> over;
    if (!hilly.empty()) {
      const District* d = hilly[static_cast<std::size_t>(std::floor(D.u("overlook") * static_cast<double>(hilly.size())))];
      over.insert(d->blocks.begin(), d->blocks.end());
    }
    for (std::size_t b = 0; b < plan.blocks.size(); ++b) {
      const auto it = kind_of.find(static_cast<int>(b));
      if (it == kind_of.end()) continue;
      const auto c = block_centre(plan.blocks[b]);
      const bool lookout = over.count(static_cast<int>(b)) > 0;
      relief.push_back({c[0], c[1], lookout ? kOverlookRelief : kRelief[static_cast<int>(it->second)], lookout ? kOverlookLift : 0});
    }
    const auto& b = g.bounds;
    const double margin = 80;
    land = grid_over(std::floor(b[0] - margin), std::floor(b[1] - margin), b[2] - b[0] + 2 * margin, b[3] - b[1] + 2 * margin, cell);
    coarse = grid_over(land.x0, land.z0, land.w * cell, land.h * cell, 24);
    lift = coarse;
  }
  bool step() {
    switch (stage) {
      case kCoarse: {
        const int end = std::min(coarse.h, row + 8);
        for (; row < end; ++row) {
          for (int i = 0; i < coarse.w; ++i) {
            const auto c = character(cell_x(coarse, i), cell_z(coarse, row));
            coarse.data[idx(row * coarse.w + i)] = static_cast<float>(c[0]);
            lift.data[idx(row * coarse.w + i)] = static_cast<float>(c[1]);
          }
        }
        seen = 0.1 * row / coarse.h;
        if (row == coarse.h) {
          HillOptions o;
          o.amplitude_at = [this](double x, double z) { return sample(coarse, x, z); };
          o.scale = kHillScale;
          o.octaves = 2;
          hills = std::make_unique<HillSteps>(land, seed_int(site.seed + "|city-hills"), std::move(o));
          stage = kHills;
          row = 0;
        }
        return true;
      }
      case kHills:
        if (hills->step()) {
          seen = 0.1 + 0.15 * hills->progress();
        } else {
          stage = kLandRows;
        }
        return true;
      case kLandRows: {
        const int end = std::min(land.h, row + 4);
        for (; row < end; ++row) {
          for (int i = 0; i < land.w; ++i) {
            const double x = cell_x(land, i), z = cell_z(land, row);
            const std::size_t k = idx(row * land.w + i);
            land.data[k] = static_cast<float>(static_cast<double>(land.data[k]) + sample(lift, x, z) + ground_at(site, x, z).height);
          }
        }
        seen = 0.25 + 0.25 * row / land.h;
        if (row == land.h) stage = kBridges;
        return true;
      }
      case kBridges: {
        decks = raise_bridges(*city, land);
        natural = land;
        for (std::size_t i = 0; i < g.nodes.size(); ++i) node_index[g.nodes[i].id] = static_cast<int>(i);
        const Streets streets(*city->plan->net);
        for (const Junction& j : streets.junctions()) reach[j.node] = j.reach;
        for (const RoadNode& n : g.nodes) node_h.push_back(sample(natural, n.x, n.z));
        for (int it = 0; it < 60; ++it) {
          bool moved = false;
          for (const RoadEdge& e : g.edges) {
            if (e.a == e.b) continue;
            const std::size_t a = idx(node_index.at(e.a)), b = idx(node_index.at(e.b));
            const double flats = pad_of(e.a) + pad_of(e.b);
            const double room = max_grade(e.cls) * 0.85 * js::max(1, e.path->length - 1 - flats);
            const double d = node_h[b] - node_h[a];
            if (std::fabs(d) <= room) continue;
            const double fix = ((std::fabs(d) - room) / 2) * sign(d);
            node_h[a] = node_h[a] + fix;
            node_h[b] = node_h[b] - fix;
            moved = true;
          }
          if (!moved) break;
        }
        lock = lock_grid(land);
        for (std::size_t i = 0; i < g.nodes.size(); ++i) {
          if (g.at[i].size() >= 2) {
            LevelOptions o;
            o.height = node_h[i];
            o.blend = kJunctionBlend;
            o.lock = &lock;
            level_disc(land, g.nodes[i].x, g.nodes[i].z, pad_of(g.nodes[i].id), o);
          }
        }
        for (const RoadEdge& e : g.edges) order.push_back(&e);
        std::stable_sort(order.begin(), order.end(), [](const RoadEdge* p, const RoadEdge* q) {
          const int d = kRank[static_cast<int>(p->cls)] - kRank[static_cast<int>(q->cls)];
          return d != 0 ? d < 0 : p->id < q->id;
        });
        out->profiles.resize(g.edges.size());
        seen = 0.6;
        stage = kRoads;
        at = 0;
        return true;
      }
      case kRoads: {
        if (at == order.size()) {
          const Network& net = *city->plan->net;
          roads = TerraceRoads{net.graph, net.field, [this](int edge, double s) { return profile_at(out->profiles[idx(edge)], s); }};
          ix.emplace(g);
          for (const Landmark& l : city->plan->landmarks) claimed.insert(l.block);
          stage = kBlocks;
          at = 0;
          return true;
        }
        const RoadEdge& e = *order[at];
        const double a = node_h[idx(node_index.at(e.a))], b = node_h[idx(node_index.at(e.b))];
        CorridorOptions o;
        o.half = sidewalk_reach(e.cls, e.half);
        o.blend = e.bridge ? kBridgeBlend : kRoadBlend;
        o.max_grade = max_grade(e.cls);
        o.smoothing = 40;
        o.end_a = a;
        o.end_b = e.path->closed ? a : b;
        o.end_flat = {pad_of(e.a), pad_of(e.b)};
        o.lock = &lock;
        out->profiles[idx(e.id)] = grade_corridor(land, e.path->x, e.path->z, o);
        at += 1;
        seen = 0.6 + 0.25 * static_cast<double>(at) / static_cast<double>(order.size());
        return true;
      }
      case kBlocks: {
        const auto& blocks = city->plan->blocks;
        const std::size_t end = std::min(blocks.size(), at + 8);
        for (; at < end; ++at) {
          const Block& block = blocks[at];
          if (claimed.count(block.id)) continue;
          auto t = terrace_of(*roads, *ix, block);
          if (t && lay_terrace(land, lock, block, *t) > 0) terraces.emplace(block.id, std::move(*t));
        }
        seen = 0.85 + 0.14 * static_cast<double>(at) / static_cast<double>(blocks.size());
        if (at == blocks.size()) {
          stage = kLots;
          at = 0;
        }
        return true;
      }
      case kLots: {
        const auto& lots = city->lots;
        const std::size_t end = std::min(lots.size(), at + 4);
        for (; at < end; ++at) {
          const Lot& lot = lots[at];
          const auto t = terraces.find(lot.block);
          const Obb& b = lot.obb;
          if (t != terraces.end()) {
            out->pads[lot.key] = t->second.at(b.x, b.z);
            continue;
          }
          const auto a = roads->field->at(b.x, b.z);
          LevelOptions o;
          o.height = a ? profile_at(out->profiles[idx(a->edge)], a->s) : sample(natural, b.x, b.z);
          o.blend = kPadBlend;
          o.lock = &lock;
          out->pads[lot.key] = level_rect(land, b.x, b.z, b.hw * 2 + 2 * kPadMargin, b.hd * 2 + 2 * kPadMargin, b.yaw, o);
        }
        seen = lots.empty() ? 0.99 : 0.85 + 0.14 * static_cast<double>(at) / static_cast<double>(lots.size());
        if (at == lots.size()) finish_up();
        return stage != kDone;
      }
      case kDone: return false;
    }
    return false;
  }
  void finish_up() {
    const Elevation e = elevation_of(land);
    out->min = e.min;
    out->max = e.max;
    out->slope = slope_without_decks(e.slope, land, decks);
    out->land = std::move(natural);
    out->grid = std::move(land);
    out->graph = city->plan->net->graph;
    out->field = city->plan->net->field;
    seen = 1;
    stage = kDone;
  }
};

CityHeightSteps::CityHeightSteps(std::shared_ptr<const City> city, double cell) : s_(std::make_unique<State>(std::move(city), cell)) {}
CityHeightSteps::~CityHeightSteps() = default;
bool CityHeightSteps::step() { return s_->step(); }
double CityHeightSteps::progress() const { return s_->seen; }
std::shared_ptr<const CityHeight> CityHeightSteps::finish() {
  while (s_->step()) {
  }
  return s_->out;
}

std::shared_ptr<const CityHeight> city_height(std::shared_ptr<const City> city, double cell) { return CityHeightSteps(std::move(city), cell).finish(); }

std::shared_ptr<const CityHeight> height_of(std::shared_ptr<const City> city, double cell) {
  static std::mutex lock;
  static std::map<std::pair<const City*, double>, std::weak_ptr<const CityHeight>> held;
  const std::pair<const City*, double> key{city.get(), cell};
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = city_height(city, cell);
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

std::vector<std::uint8_t> save_height(const CityHeight& h) {
  PlainWriter w;
  w.array(save_grid(h.grid));
  w.array(save_grid(h.land));
  w.value(h.min);
  w.value(h.max);
  w.value(h.slope);
  w.value(static_cast<std::uint64_t>(h.profiles.size()));
  for (const CorridorProfile& p : h.profiles) {
    w.array(p.s);
    w.array(p.y);
  }
  w.value(static_cast<std::uint64_t>(h.pads.size()));
  for (const auto& [key, y] : h.pads) {
    w.text(key);
    w.value(y);
  }
  return w.take();
}

CityHeight load_height(std::span<const std::uint8_t> bytes, const City& city) {
  PlainReader r(bytes);
  CityHeight h;
  h.grid = load_grid(r.array<std::uint8_t>());
  h.land = load_grid(r.array<std::uint8_t>());
  h.min = r.value<double>();
  h.max = r.value<double>();
  h.slope = r.value<double>();
  const auto count = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < count; ++i) {
    CorridorProfile p;
    p.s = r.array<double>();
    p.y = r.array<double>();
    h.profiles.push_back(std::move(p));
  }
  const auto pads = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < pads; ++i) {
    std::string key = r.text();
    h.pads[std::move(key)] = r.value<double>();
  }
  h.graph = city.plan->net->graph;
  h.field = city.plan->net->field;
  return h;
}

}  // namespace keel
