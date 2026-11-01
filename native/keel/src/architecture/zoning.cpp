// zoning.ts: what a city decides before any one lot draws its building. A pure function of the catalogue and the city's lots.
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_set>

#include "build.hpp"
#include "keel/dmath.hpp"

namespace keel {
namespace {

using namespace arch;

const std::vector<District>& districts_of(const City& city) { return city.plan->districts; }
DistrictKind kind_of(const City& city, const Lot& l) {
  const auto& d = districts_of(city);
  return l.district >= 0 && static_cast<std::size_t>(l.district) < d.size() ? d[static_cast<std::size_t>(l.district)].kind : DistrictKind::suburb;
}
double area(const Lot& l) { return l.obb.hw * l.obb.hd; }
/** Bigger first, then by key: a stable order. */
bool bigger(const Lot* a, const Lot* b) {
  const double d = area(*b) - area(*a);
  if (d != 0) return d < 0;
  return a->key < b->key;
}

struct BlockFrame {
  double cx = 0, cz = 0, yaw = 0;
  Rect rect;
  std::unordered_map<std::string, Rect> lots;
};
BlockFrame block_frame(const std::vector<const Lot*>& lots) {
  const double yaw = lots[0]->obb.yaw, c = dcos(yaw), s = dsin(yaw);
  std::vector<std::array<double, 2>> local;
  for (const Lot* l : lots) local.push_back({l->obb.x * c - l->obb.z * s, l->obb.x * s + l->obb.z * c});
  double x0 = kInf, x1 = -kInf, z0 = kInf, z1 = -kInf;
  for (std::size_t i = 0; i < lots.size(); ++i) {
    const double u = local[i][0], v = local[i][1];
    const Obb& o = lots[i]->obb;
    x0 = js::min(x0, u - o.hw);
    x1 = js::max(x1, u + o.hw);
    z0 = js::min(z0, v - o.hd);
    z1 = js::max(z1, v + o.hd);
  }
  const double mu = (x0 + x1) / 2, mv = (z0 + z1) / 2;
  BlockFrame f;
  for (std::size_t i = 0; i < lots.size(); ++i) {
    const double u = local[i][0], v = local[i][1];
    const Obb& o = lots[i]->obb;
    f.lots[lots[i]->key] = {u - mu - o.hw, u - mu + o.hw, v - mv - o.hd, v - mv + o.hd};
  }
  f.cx = mu * c + mv * s;
  f.cz = -mu * s + mv * c;
  f.yaw = yaw;
  f.rect = {x0 - mu, x1 - mu, z0 - mv, z1 - mv};
  return f;
}
bool inside(const Rect& r, double u, double v) { return u >= r.x0 && u < r.x1 && v >= r.z0 && v < r.z1; }
double least_span(const Rect& r) { return js::min(r.x1 - r.x0, r.z1 - r.z0); }

CommonsBlock commons_block(int id, const std::vector<const Lot*>& lots, bool lake, const std::string& seed) {
  const Draws D(seed, "commons|" + std::to_string(id));
  BlockFrame f = block_frame(lots);
  const Rect R = f.rect;
  std::vector<const Lot*> order = lots;
  std::stable_sort(order.begin(), order.end(), bigger);
  std::optional<Rect> water;
  if (lake) {
    const double shore = 6 + 3 * D.u("shore");
    water = Rect{R.x0 + shore, R.x1 - shore, R.z0 + shore, R.z1 - shore};
    if (least_span(*water) < 14) {
      water.reset();
      lake = false;
    }
  }
  std::vector<Feature> features;
  for (std::size_t n = 0; n < order.size(); ++n) {
    const int k = static_cast<int>(n);
    const Lot* l = order[n];
    const Rect& r = f.lots.at(l->key);
    const double u = (r.x0 + r.x1) / 2, v = (r.z0 + r.z1) / 2, room = js::min(r.x1 - r.x0, r.z1 - r.z0) / 2 - 1.5;
    if (water && inside({water->x0 - 4, water->x1 + 4, water->z0 - 4, water->z1 + 4}, u, v)) continue;
    const double roll = D.u("feature", k);
    std::optional<FeatureKind> kind;
    if (k == 0 && !water) kind = roll < 0.5 ? FeatureKind::pond : FeatureKind::fountain;
    else if (roll < 0.35) kind = FeatureKind::playground;
    else if (roll < 0.6) kind = FeatureKind::bandstand;
    const double size = kind == FeatureKind::pond ? 6 : kind == FeatureKind::playground ? 5 : kind == FeatureKind::bandstand ? 3.8 : 3.4;
    if (!kind || room < size) continue;
    const auto off = [&](double c, double lo, double hi, double side) {
      if (std::fabs(c) > size + 1) return c;
      const double at = side * (size + 1.2);
      return at - size >= lo + 1 && at + size <= hi - 1 ? at : c;
    };
    const double side = k % 2 ? 1 : -1;
    features.push_back({k ? off(u, r.x0, r.x1, side) : u, k ? off(v, r.z0, r.z1, side) : v, size, *kind, l->key});
  }
  std::optional<Pier> pier;
  if (water) {
    const Rect& W = *water;
    const double side = std::floor(D.u("pierSide") * 4), t = 0.3 + 0.4 * D.u("pierAt");
    const double u = side < 2 ? W.x0 + (W.x1 - W.x0) * t : side == 2 ? W.x0 : W.x1;
    const double v = side == 0 ? W.z0 : side == 1 ? W.z1 : W.z0 + (W.z1 - W.z0) * t;
    const double du = side == 2 ? 1 : side == 3 ? -1 : 0, dv = side == 0 ? 1 : side == 1 ? -1 : 0;
    const double len = js::min(14, 0.35 * (du != 0 ? W.x1 - W.x0 : W.z1 - W.z0));
    for (const Lot* l : order) {
      if (inside(f.lots.at(l->key), u - du * 0.5, v - dv * 0.5)) {
        pier = Pier{u, v, du, dv, len, l->key};
        break;
      }
    }
  }
  return CommonsBlock{id, lake, R, water, f.cx, f.cz, f.yaw, std::move(f.lots), std::move(features), std::move(pier), D};
}

std::map<int, CommonsBlock> commons_of(const Catalogue& cat, const City& city, const std::unordered_set<std::string>& taken) {
  const CommonsSpec& spec = *cat.commons;
  const std::string& seed = city.site().seed;
  const Draws C(seed, "commons");
  std::map<int, std::vector<const Lot*>> by_block;
  for (const Lot& l : city.lots) by_block[l.block].push_back(&l);
  std::vector<int> eligible;
  for (const auto& [id, ls] : by_block) {
    bool ok = true;
    for (const Lot* l : ls) ok = ok && l->use != LotUse::yard && l->height[1] > 0 && !taken.count(l->key);
    if (ok) eligible.push_back(id);
  }
  const auto kind = [&](int id) { return kind_of(city, *by_block.at(id)[0]); };
  std::map<int, CommonsBlock> out;
  const double budget = js::max(6, std::floor(static_cast<double>(city.lots.size()) / 7));
  std::map<int, double> per_district, used;
  for (const Lot& l : city.lots) per_district[l.district] += 1;
  double spent = 0;
  const auto room = [&](int id) {
    const auto& ls = by_block.at(id);
    const int d = ls[0]->district;
    const double n = static_cast<double>(ls.size());
    return ls.size() <= 12 && spent + n <= budget && (used.count(d) ? used[d] : 0) + n <= js::max(4, (per_district.count(d) ? per_district[d] : 0) / 3);
  };
  const auto take = [&](int id, bool lake) {
    const auto& ls = by_block.at(id);
    out.insert_or_assign(id, commons_block(id, ls, lake, seed));
    spent += static_cast<double>(ls.size());
    used[ls[0]->district] += static_cast<double>(ls.size());
  };
  const auto lake_weight = [](DistrictKind k) { return k == DistrictKind::suburb ? 1.0 : k == DistrictKind::midtown ? 0.8 : k == DistrictKind::strip ? 0.6 : k == DistrictKind::oldtown ? 0.4 : 0.0; };
  if (C.u("lake") < spec.lake) {
    std::vector<int> cands;
    for (int id : eligible) {
      if (lake_weight(kind(id)) > 0 && least_span(block_frame(by_block.at(id)).rect) >= 36 && room(id)) cands.push_back(id);
    }
    std::vector<int> ranked = cands;
    std::stable_sort(ranked.begin(), ranked.end(), [&](int a, int b) {
      const double d = C.u("lakeSeed", a) / lake_weight(kind(a)) - C.u("lakeSeed", b) / lake_weight(kind(b));
      return d != 0 ? d < 0 : a < b;
    });
    if (!ranked.empty()) {
      const int first = ranked[0];
      const BlockFrame f0 = block_frame(by_block.at(first));
      const double more = std::floor(C.u("lakeBlocks") * 3);
      struct Near {
        int id = 0;
        double d = 0;
      };
      std::vector<Near> near;
      for (int id : cands) {
        if (id == first) continue;
        const BlockFrame f = block_frame(by_block.at(id));
        const double dx = f.cx - f0.cx, dz = f.cz - f0.cz, dd = std::sqrt(dx * dx + dz * dz);
        if (dd < 200) near.push_back({id, dd});
      }
      std::stable_sort(near.begin(), near.end(), [](const Near& a, const Near& b) { return a.d != b.d ? a.d < b.d : a.id < b.id; });
      if (near.size() > static_cast<std::size_t>(more)) near.resize(static_cast<std::size_t>(more));
      take(first, true);
      for (const Near& n : near) {
        if (room(n.id)) take(n.id, true);
      }
    }
  }
  for (int id : eligible) {
    const auto chance = spec.park[static_cast<std::size_t>(kind(id))];
    if (!out.count(id) && C.u("park", id) < chance.value_or(0) && room(id)) take(id, false);
  }
  bool any_park = false;
  for (const auto& kv : out) any_park = any_park || !kv.second.lake;
  if (!any_park) {
    const auto rank = [&](int id) {
      switch (kind(id)) {
        case DistrictKind::suburb: return 0;
        case DistrictKind::midtown: return 1;
        case DistrictKind::oldtown: return 2;
        case DistrictKind::strip: return 3;
        case DistrictKind::core: return 5;
        default: return 4;
      }
    };
    std::vector<int> open;
    for (int id : eligible) {
      if (!out.count(id) && room(id)) open.push_back(id);
    }
    std::stable_sort(open.begin(), open.end(), [&](int a, int b) {
      if (rank(a) != rank(b)) return rank(a) < rank(b);
      if (by_block.at(a).size() != by_block.at(b).size()) return by_block.at(a).size() < by_block.at(b).size();
      return C.u("park", a) < C.u("park", b);
    });
    if (!open.empty()) take(open[0], false);
  }
  return out;
}

std::unordered_map<std::string, Blend> blend_of(const Catalogue& cat, const City& city) {
  const double reach = cat.blend ? cat.blend->reach : 80, max = cat.blend ? cat.blend->max : 0.55;
  const auto& lots = city.lots;
  std::unordered_map<std::string, Blend> out;
  std::array<std::optional<Range>, 7> band{};
  for (const Lot& l : lots) {
    auto& b = band[static_cast<std::size_t>(kind_of(city, l))];
    if (!b && l.use != LotUse::garage && l.use != LotUse::yard && l.height[1] > 0) b = l.height;
  }
  std::vector<DistrictKind> kinds;
  std::vector<double> rad;
  for (const Lot& l : lots) {
    kinds.push_back(kind_of(city, l));
    rad.push_back(js::min(l.obb.hw, l.obb.hd));
  }
  for (std::size_t i = 0; i < lots.size(); ++i) {
    const Lot& l = lots[i];
    double near = kInf;
    int at = -1;
    for (std::size_t j = 0; j < lots.size(); ++j) {
      if (kinds[j] == kinds[i]) continue;
      const Lot& m = lots[j];
      const double dx = m.obb.x - l.obb.x, dz = m.obb.z - l.obb.z;
      const double d = js::max(0, std::sqrt(dx * dx + dz * dz) - rad[i] - rad[j]);
      if (d < near) {
        near = d;
        at = static_cast<int>(j);
      }
    }
    if (at < 0 || near >= reach) continue;
    const DistrictKind k = kinds[static_cast<std::size_t>(at)];
    const auto& b = band[static_cast<std::size_t>(k)];
    out[l.key] = {k, max * (1 - near / reach), b ? *b : lots[static_cast<std::size_t>(at)].height};
  }
  return out;
}

std::shared_ptr<const Zoning> zone(std::shared_ptr<const Catalogue> cat_, std::shared_ptr<const City> city_) {
  const Catalogue& cat = *cat_;
  const City& city = *city_;
  auto z = std::make_shared<Zoning>();
  const auto& lots = city.lots;
  for (std::size_t i = 0; i < lots.size(); ++i) z->lot_index[lots[i].key] = static_cast<int>(i);
  std::map<int, double> best;
  for (const Lot& l : lots) {
    const Frame f = frame_of(l);
    if (l.height[1] <= 0 || js::min(f.hw, f.hd) < 10) continue;
    const double u = draws_of(city, l).u("landmark");
    const auto b = best.find(l.district);
    if (u < (b != best.end() ? b->second : kInf)) {
      best[l.district] = u;
      z->landmarks[l.district] = l.key;
    }
  }
  std::unordered_set<std::string> taken;
  if (cat.landmark) {
    for (const auto& kv : z->landmarks) taken.insert(kv.second);
  }
  if (cat.commons) z->commons = commons_of(cat, city, taken);
  for (const auto& kv : z->commons) {
    for (const auto& lot : kv.second.lots) taken.insert(lot.first);
  }
  for (const UniqueRule& rule : cat.uniques) {
    const Archetype* a = cat.archetype(rule.archetype);
    if (!a) continue;
    std::vector<const Lot*> cands;
    for (const Lot& l : lots) {
      if (taken.count(l.key) || l.height[1] <= 0 || l.use == LotUse::yard) continue;
      if (std::find(rule.districts.begin(), rule.districts.end(), kind_of(city, l)) == rule.districts.end()) continue;
      if (!fits_lot(*a, frame_of(l), l)) continue;
      if (rule.roads) {
        bool on = false;
        for (const LotFront& f : l.fronts) on = on || std::find(rule.roads->begin(), rule.roads->end(), f.cls) != rule.roads->end();
        if (!on) continue;
      }
      cands.push_back(&l);
    }
    std::vector<std::pair<int, std::vector<const Lot*>>> groups;
    if (rule.per_city) groups.push_back({-1, cands});
    else {
      std::map<int, double> size;
      for (const Lot& l : lots) size[l.district] += 1;
      for (const Lot* l : cands) {
        if (size[l->district] < rule.min_lots.value_or(0)) continue;
        auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& e) { return e.first == l->district; });
        if (g == groups.end()) groups.push_back({l->district, {l}});
        else g->second.push_back(l);
      }
    }
    const std::string tag = "unique|" + a->id;
    for (const auto& [id, g] : groups) {
      if (g.empty()) continue;
      const Lot* chosen = g[0];
      if (rule.largest) {
        std::vector<const Lot*> ranked = g;
        std::stable_sort(ranked.begin(), ranked.end(), bigger);
        chosen = ranked[0];
      } else {
        for (std::size_t i = 1; i < g.size(); ++i) {
          if (draws_of(city, *g[i]).u(tag) < draws_of(city, *chosen).u(tag)) chosen = g[i];
        }
      }
      z->assigned[chosen->key] = a->id;
      taken.insert(chosen->key);
    }
  }
  z->blend = blend_of(cat, city);
  z->cat = std::move(cat_);
  z->city = std::move(city_);
  return z;
}

}  // namespace

const Lot* Zoning::lot(std::string_view key) const {
  const auto i = lot_index.find(std::string(key));
  return i == lot_index.end() ? nullptr : &city->lots[static_cast<std::size_t>(i->second)];
}

std::shared_ptr<const Zoning> zoning_of(std::shared_ptr<const Catalogue> cat, std::shared_ptr<const City> city) {
  static std::mutex lock;
  static std::map<std::pair<const City*, const Catalogue*>, std::weak_ptr<const Zoning>> held;
  const std::pair<const City*, const Catalogue*> key{city.get(), cat.get()};
  {
    const std::lock_guard<std::mutex> guard(lock);
    const auto i = held.find(key);
    if (i != held.end()) {
      if (auto z = i->second.lock()) return z;
    }
  }
  auto z = zone(std::move(cat), std::move(city));
  const std::lock_guard<std::mutex> guard(lock);
  auto& slot = held[key];
  if (auto other = slot.lock()) return other;
  slot = z;
  return z;
}

}  // namespace keel
