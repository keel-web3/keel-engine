// The kinds' names. A pack's catalogue is data handed in; this library never reads a pack.
#include "build.hpp"

namespace keel {
namespace {

constexpr std::array<std::string_view, 37> kMassNames{"extrude", "podium", "tower", "setbacks", "wings", "cantilever", "rows", "nave", "canopy", "decks", "diner", "houseGarage", "showroom", "bigbox", "drivethru", "bays", "carwash", "parking", "forecourt", "trailers",
                                                      "campus", "hall", "stadium", "cemetery", "station", "containers", "substation", "waterTower", "tanks", "stacks", "commons", "park", "plaza", "roof", "crown", "cornice", "bands"};
constexpr std::array<std::string_view, 8> kPlantNames{"street", "tree", "palm", "conifer", "bush", "hedge", "flowers", "grass"};
constexpr std::array<std::string_view, 19> kPropNames{"lamp", "bench", "bin", "hydrant", "busStop", "newsBoxes", "planter", "bollards", "tree", "signal", "signpost", "art", "pole", "pylon", "gantry", "billboard", "mast", "sign", "camera"};
constexpr std::array<std::string_view, 11> kSignKindNames{"speed", "stop", "yield", "no-entry", "one-way", "crossing", "bend", "parking", "no-parking", "merge", "chevron"};

}  // namespace

std::string_view name_of(MassKind k) { return k == MassKind::unknown ? std::string_view("unknown") : kMassNames[static_cast<std::size_t>(k)]; }
std::string_view name_of(PlantKind k) { return kPlantNames[static_cast<std::size_t>(k)]; }
std::string_view name_of(PropKind k) { return kPropNames[static_cast<std::size_t>(k)]; }
std::string_view name_of(TrafficSignKind k) { return kSignKindNames[static_cast<std::size_t>(k)]; }
std::string_view name_of(Condition c) { return c == Condition::pristine ? "pristine" : c == Condition::worn ? "worn" : "derelict"; }
std::string_view name_of(GuardMaterial m) { return m == GuardMaterial::timber ? "timber" : m == GuardMaterial::steel ? "steel" : "concrete"; }

const Archetype* Catalogue::archetype(std::string_view id) const {
  for (const Archetype& a : archetypes) {
    if (a.id == id) return &a;
  }
  return nullptr;
}

}  // namespace keel
