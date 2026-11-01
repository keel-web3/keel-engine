// A catalogue from its data, as text. The TS takes a catalogue as an object and this library takes it as structs; what reads JSON
// links keel_codec itself, so it stands here and keel_architecture's needs stay what packages/architecture's are.
#pragma once

#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>

#include "keel/architecture.hpp"
#include "keel/json.hpp"

namespace keel {
namespace detail {

template <class E, int N>
E kind_named(std::string_view v) {
  for (int i = 0; i < N; ++i) {
    if (name_of(static_cast<E>(i)) == v) return static_cast<E>(i);
  }
  throw std::runtime_error("unknown name in a catalogue: " + std::string(v));
}


using json::Value;

inline constexpr std::array<std::string_view, 13> kSignRuleNames{"storefront", "blade", "awning", "rooftop", "billboard", "pole", "ledCrown", "ledEdges", "marquee", "floodlight", "fascia", "cross", "flags"};
inline constexpr std::array<std::string_view, 5> kRoofItems{"waterTower", "hvac", "bulkhead", "antenna", "chimney"};
inline constexpr std::array<std::string_view, 4> kLampKinds{"lantern", "arm", "mast", "globe"};
inline constexpr std::array<std::string_view, 4> kBayKinds{"garage", "tuning", "fire", "bus"};
inline constexpr std::array<std::string_view, 5> kVehicleKinds{"car", "patrol", "ambulance", "truck", "bus"};
inline constexpr std::array<DistrictKind, 7> kDistricts{DistrictKind::core, DistrictKind::midtown, DistrictKind::oldtown, DistrictKind::industrial, DistrictKind::docks, DistrictKind::strip, DistrictKind::suburb};
inline 
template <class E, std::size_t N>
E named(const std::array<std::string_view, N>& names, std::string_view v) {
  for (std::size_t i = 0; i < N; ++i) {
    if (names[i] == v) return static_cast<E>(i);
  }
  throw std::runtime_error("unknown name in a catalogue: " + std::string(v));
}
inline DistrictKind district_named(std::string_view v) {
  for (DistrictKind k : kDistricts) {
    if (name_of(k) == v) return k;
  }
  throw std::runtime_error("unknown district kind: " + std::string(v));
}
inline RoadClass road_named(std::string_view v) {
  const auto c = road_class_named(v);
  if (!c) throw std::runtime_error("unknown road class: " + std::string(v));
  return *c;
}
inline AnySlot slot_of(std::string_view v) {
  const auto s = slot_named(v);
  if (!s) throw std::runtime_error("unknown slot: " + std::string(v));
  return *s;
}
Range range_of(const Value& v) { return {v[0].as_number(), v[1].as_number()}; }
inline std::optional<double> number_at(const Value& o, std::string_view key) {
  const Value* v = o.find(key);
  return v ? std::optional<double>(v->as_number()) : std::nullopt;
}
inline std::optional<Range> range_at(const Value& o, std::string_view key) {
  const Value* v = o.find(key);
  return v ? std::optional<Range>(range_of(*v)) : std::nullopt;
}
inline bool flag_at(const Value& o, std::string_view key) {
  const Value* v = o.find(key);
  return v && v->as_bool();
}
inline Weights<std::string> weights_of(const Value& v) {
  Weights<std::string> out;
  for (const auto& [k, w] : v.as_object()) out.emplace_back(k, w.as_number());
  return out;
}
inline PerDistrict per_district(const Value& v) {
  PerDistrict out{};
  for (const auto& [k, w] : v.as_object()) out[static_cast<std::size_t>(district_named(k))] = w.as_number();
  return out;
}
inline std::vector<DistrictKind> districts_of_list(const Value& v) {
  std::vector<DistrictKind> out;
  for (const Value& k : v.as_array()) out.push_back(district_named(k.as_string()));
  return out;
}
inline std::vector<RoadClass> roads_of_list(const Value& v) {
  std::vector<RoadClass> out;
  for (const Value& k : v.as_array()) out.push_back(road_named(k.as_string()));
  return out;
}
inline 
MassOp mass_op_of(const Value& v) {
  MassOp m;
  const std::string& op = v["op"].as_string();
  m.op = MassKind::unknown;
  for (int i = 0; i < static_cast<int>(MassKind::unknown); ++i) {
    if (name_of(static_cast<MassKind>(i)) == op) m.op = static_cast<MassKind>(i);
  }
  m.passage = number_at(v, "passage");
  m.clearance = number_at(v, "clearance");
  const auto range_into = [&](Range& r, std::string_view key) {
    if (const Value* x = v.find(key)) r = range_of(*x);
  };
  range_into(m.storeys, "storeys");
  range_into(m.inset, "inset");
  range_into(m.step, "step");
  range_into(m.depth, "depth");
  range_into(m.out, "out");
  range_into(m.units, "units");
  range_into(m.doors, "doors");
  range_into(m.fill, "fill");
  range_into(m.count, "count");
  range_into(m.every, "every");
  m.tiers = range_at(v, "tiers");
  m.slab = flag_at(v, "slab");
  m.urban = flag_at(v, "urban");
  m.mall = flag_at(v, "mall");
  if (const Value* x = v.find("shapes")) {
    for (const Value& s : x->as_array()) m.shapes += s.as_string();
  }
  if (const Value* x = v.find("kind")) {
    m.kind = x->as_string();
    if (m.op == MassKind::bays) m.bay = named<BayKind>(kBayKinds, m.kind);
  }
  if (const Value* x = v.find("vehicle")) m.vehicle = named<VehicleKind>(kVehicleKinds, x->as_string());
  if (const Value* x = v.find("tops")) m.tops = weights_of(*x);
  if (const Value* x = v.find("art")) m.art = weights_of(*x);
  if (const Value* x = v.find("kinds")) m.kinds = weights_of(*x);
  return m;
}
inline 
MaterialSpec material_of(const Value& v) {
  MaterialSpec m;
  m.hue = v["hue"].as_number();
  m.chroma = v["chroma"].as_number();
  m.light = v["light"].as_number();
  m.span = v["span"].as_number();
  m.finish = v["finish"].as_string();
  if (const Value* w = v.find("windows")) m.windows = MaterialWindows{(*w)["type"].as_string(), (*w)["fill"].as_number(), (*w)["share"].as_number(), (*w)["warm"].as_bool()};
  m.bloom = number_at(v, "bloom");
  m.neon = flag_at(v, "neon");
  m.mirror = number_at(v, "mirror");
  if (const Value* s = v.find("screen")) m.screen = s->as_string();
  m.dither = number_at(v, "dither");
  if (const Value* p = v.find("pattern")) m.pattern = MaterialPattern{(*p)["kind"].as_string(), (*p)["freq"].as_number(), (*p)["angle"].as_number(), (*p)["width"].as_number()};
  if (const Value* d = v.find("detail")) {
    WallDetail w;
    w.material = (*d)["material"].as_string();
    w.grime = number_at(*d, "grime");
    w.foot = number_at(*d, "foot");
    w.scale = number_at(*d, "scale");
    if (const Value* e = d->find("edge")) w.edge = e->as_bool();
    m.detail = std::move(w);
  }
  if (const Value* d = v.find("detailInk")) m.detail_ink = MaterialInk{(*d)["hue"].as_number(), (*d)["chroma"].as_number(), (*d)["light"].as_number(), (*d)["span"].as_number(), (*d)["finish"].as_string()};
  return m;
}
inline 
Archetype archetype_of(const Value& v) {
  Archetype a;
  a.id = v["id"].as_string();
  const Value& fits = v["fits"];
  a.fits = {fits["minFront"].as_number(), fits["minDepth"].as_number(), flag_at(fits, "corner")};
  a.storeys = range_of(v["storeys"]);
  a.setbacks = {v["setbacks"][0].as_number(), v["setbacks"][1].as_number(), v["setbacks"][2].as_number()};
  for (const Value& m : v["massing"].as_array()) a.massing.push_back(mass_op_of(m));
  for (const Value& f : v["facades"].as_array()) a.facades.push_back(f.as_string());
  for (const auto& [k, w] : v["materials"].as_object()) a.materials.emplace_back(slot_of(k), w.as_number());
  for (const Value& s : v["signs"].as_array()) a.signs.push_back({named<SignKind>(kSignRuleNames, s["kind"].as_string()), s["chance"].as_number()});
  for (const Value& r : v["roof"].as_array()) a.roof.push_back({named<RoofItem>(kRoofItems, r["kind"].as_string()), r["chance"].as_number(), range_at(r, "count")});
  if (const Value* af = v.find("affinity")) {
    Affinity x;
    if (const Value* roads = af->find("roads")) {
      for (const auto& [k, w] : roads->as_object()) x.roads[static_cast<std::size_t>(road_named(k))] = w.as_number();
    }
    x.corner = number_at(*af, "corner");
    a.affinity = x;
  }
  a.solo = flag_at(v, "solo");
  a.stoop = range_at(v, "stoop");
  return a;
}
inline 
template <class T, class F>
std::shared_ptr<const T> one_copy(std::string_view text, F&& parse) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const T>, std::less<>> table;
  std::lock_guard guard(lock);
  const auto it = table.find(text);
  if (it != table.end()) {
    if (auto got = it->second.lock()) return got;
  }
  auto made = std::make_shared<const T>(parse(json::parse(text)));
  table[std::string(text)] = made;
  return made;
}


}  // namespace detail

/** One copy for one text. */
inline std::shared_ptr<const Catalogue> catalogue_from_json(std::string_view text) {
  using namespace detail;
  return detail::one_copy<Catalogue>(text, [](const json::Value& v) {
    Catalogue c;
    c.version = v["version"].as_string();
    for (const Value& a : v["archetypes"].as_array()) c.archetypes.push_back(detail::archetype_of(a));
    for (const auto& [k, f] : v["facades"].as_object()) c.facades[k] = FacadeStyle{f["id"].as_string(), detail::range_of(f["bay"]), detail::range_of(f["storey"]), detail::range_of(f["groundH"])};
    for (const auto& [k, m] : v["materials"].as_object()) {
      const AnySlot s = detail::slot_of(k);
      if (s.layer != 0) throw std::runtime_error("a building material on a street slot: " + k);
      c.materials[s.index] = detail::material_of(m);
    }
    for (const auto& [k, list] : v["looks"].as_object()) {
      auto& looks = c.looks[static_cast<std::size_t>(detail::district_named(k))];
      for (const Value& l : list.as_array()) looks.push_back({l["share"].as_number(), l["warm"].as_number(), l["dirt"].as_number()});
    }
    for (const auto& [k, w] : v["weights"].as_object()) c.weights[static_cast<std::size_t>(detail::district_named(k))] = detail::weights_of(w);
    if (const Value* x = v.find("landmark")) c.landmark = x->as_string();
    if (const Value* x = v.find("murals")) {
      c.murals = detail::per_district(*x);
      c.has_murals = true;
    }
    if (const Value* x = v.find("uniques")) {
      for (const Value& u : x->as_array()) {
        UniqueRule r;
        r.archetype = u["archetype"].as_string();
        r.per_city = u["per"].as_string() == "city";
        r.districts = detail::districts_of_list(u["districts"]);
        r.largest = detail::flag_at(u, "largest");
        r.min_lots = detail::number_at(u, "minLots");
        if (const Value* roads = u.find("roads")) r.roads = detail::roads_of_list(*roads);
        c.uniques.push_back(std::move(r));
      }
    }
    if (const Value* x = v.find("corners")) c.corners = Corners{(*x)["archetype"].as_string(), detail::per_district((*x)["chance"])};
    if (const Value* x = v.find("commons")) c.commons = CommonsSpec{(*x)["archetype"].as_string(), detail::per_district((*x)["park"]), (*x)["lake"].as_number()};
    if (const Value* x = v.find("blend")) c.blend = BlendSpec{(*x)["reach"].as_number(), (*x)["max"].as_number()};
    return c;
  });
}

inline std::shared_ptr<const StreetCatalogue> street_catalogue_from_json(std::string_view text) {
  using namespace detail;
  return detail::one_copy<StreetCatalogue>(text, [](const json::Value& v) {
    StreetCatalogue c;
    c.version = v["version"].as_string();
    for (const auto& [k, l] : v["lampStyles"].as_object()) c.lamp_styles[k] = LampStyle{detail::named<LampKind>(kLampKinds, l["kind"].as_string()), l["height"].as_number(), l["arm"].as_number(), static_cast<int>(l["heads"].as_number()), detail::slot_of(l["head"].as_string()), l["reach"].as_number()};
    for (const auto& [k, l] : v["lamps"].as_object()) c.lamps[k == "highway" ? 7 : static_cast<std::size_t>(detail::district_named(k))] = l.as_string();
    for (const auto& [k, s] : v["spacing"].as_object()) c.spacing[static_cast<std::size_t>(detail::road_named(k))] = s.as_number();
    c.infill = detail::flag_at(v, "infill");
    if (const Value* x = v.find("signEvery")) {
      for (const auto& [k, s] : x->as_object()) c.sign_every[static_cast<std::size_t>(detail::road_named(k))] = s.as_number();
    }
    if (const Value* x = v.find("crowns")) {
      for (const auto& [k, s] : x->as_object()) c.crowns[static_cast<std::size_t>(detail::kind_named<PlantKind, 8>(k))] = s.as_number();
    }
    for (const auto& [k, list] : v["furniture"].as_object()) {
      auto& rules = c.furniture[static_cast<std::size_t>(detail::district_named(k))];
      for (const Value& r : list.as_array()) {
        FurnitureRule f;
        f.kind = detail::kind_named<PropKind, 19>(r["kind"].as_string());
        f.every = r["every"].as_number();
        f.chance = r["chance"].as_number();
        f.roads = detail::roads_of_list(r["roads"]);
        if (const Value* p = r.find("plant")) f.plant = detail::kind_named<PlantKind, 8>(p->as_string());
        rules.push_back(std::move(f));
      }
    }
    for (const auto& [k, m] : v["materials"].as_object()) {
      const AnySlot s = detail::slot_of(k);
      if (s.layer != 1) throw std::runtime_error("a street material on a building slot: " + k);
      c.materials[s.index] = detail::material_of(m);
    }
    if (const Value* x = v.find("lampsBy")) {
      for (const auto& [k, by] : x->as_object()) {
        for (const auto& [cls, name] : by.as_object()) c.lamps_by[static_cast<std::size_t>(detail::district_named(k))][static_cast<std::size_t>(detail::road_named(cls))] = name.as_string();
      }
    }
    if (const Value* x = v.find("infra")) {
      InfraSpec s;
      if (const Value* o = x->find("power")) s.power = InfraPower{detail::range_of((*o)["spacing"]), (*o)["offset"].as_number(), (*o)["height"].as_number(), (*o)["sag"].as_number(), (*o)["whole"].as_number(), (*o)["radial"].as_number()};
      if (const Value* o = x->find("poles")) s.poles = InfraPoles{detail::districts_of_list((*o)["districts"]), detail::roads_of_list((*o)["roads"]), (*o)["every"].as_number(), (*o)["height"].as_number(), (*o)["transformer"].as_number()};
      if (const Value* o = x->find("highway")) s.highway = InfraHighway{(*o)["railCurve"].as_number(), (*o)["gantryMin"].as_number(), detail::districts_of_list((*o)["soundWalls"]), (*o)["wallHeight"].as_number(), detail::range_of((*o)["billboards"]), (*o)["cameras"].as_number()};
      if (const Value* o = x->find("masts")) s.masts = InfraMasts{detail::range_of((*o)["count"]), detail::range_of((*o)["height"])};
      if (const Value* o = x->find("cover")) {
        InfraCover cover;
        for (const auto& [k, d] : (*o)["density"].as_object()) {
          if (k == "highway") cover.highway = d.as_number();
          else cover.density[static_cast<std::size_t>(detail::district_named(k))] = d.as_number();
        }
        cover.lush = detail::districts_of_list((*o)["lush"]);
        s.cover = std::move(cover);
      }
      c.infra = std::move(s);
    }
    return c;
  });
}

}  // namespace keel
