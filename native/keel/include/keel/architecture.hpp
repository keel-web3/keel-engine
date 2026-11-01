// The built city: packages/architecture. A catalogue goes in with a city's lot and a plan comes out: the solids that stand there, by
// the slot each is painted with and the coarsest level of detail it still shows at, and the footprint a car hits. Pure functions of
// the catalogue, the seed and the lot's key. Catalogues are data handed in; this library never reads a pack.
//
// One hierarchy: city -> zoning -> block -> lot -> building -> its named pieces (each massing op, roof, kit, signs, foundation). The
// zoning is the identity: what every lot reads before it draws, so it always runs, once a city and a catalogue. Past it one lot or
// one block is planned alone with the same bits as in the whole. A street's pieces are ordered: each keeps its distance from those
// before it, so the street plan is one piece of work, and a chunk or a prop is read back out of it by name.
//
// Numeric ids, on top of keel_city's:
//
//   id    2000000+n  the building on lot n (keel_city's lot id), carried on every solid of a world
//         6000000+n  street chunk n
//         7000000+n  street prop n
//
// A building's pieces are runs of its solids: BuildingPart names one by the TS's op or function, `from` and `to` index plan.solids.
// A prop's are runs of its chunk's: StreetPlan.parts. No vectored bit depends on either.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "keel/city.hpp"
#include "keel/road.hpp"

namespace keel {

// ---- slots.ts

/** A slot a solid wears: its layer (0 the building look, 1 the street look) and its place in that look's 32. */
struct AnySlot {
  std::uint8_t layer = 0, index = 0;
  constexpr bool operator==(const AnySlot&) const = default;
};
inline constexpr std::array<std::string_view, 32> kSlotNames = {
    "redBrick", "brownBrick", "limestone", "buffBrick", "concreteLight", "concreteDark", "glassBlue", "glassGreen", "glassBronze", "stucco", "siding", "trim", "roof", "metal", "shopWarm", "shopCool",
    "neonA", "neonB", "neonC", "neonD", "led", "backlit", "billboard", "beacon", "boarded", "derelict", "sodium", "corrugated", "officeGrid", "stoneArched", "timber", "darkGlass"};
inline constexpr std::array<std::string_view, 32> kStreetSlotNames = {
    "pole", "lampWarm", "lampCool", "lampSodium", "wood", "binGreen", "hydrant", "shelterGlass", "frame", "adPanel", "newsBox", "planter", "foliage", "foliageAlt", "trunk", "grass",
    "paving", "water", "jet", "plinth", "bronze", "sculpture", "housing", "signalRed", "signalAmber", "signalGreen", "signBlue", "bollard", "muralA", "muralB", "gravel", "artNeon"};
struct S {
  static constexpr AnySlot redBrick{0, 0}, brownBrick{0, 1}, limestone{0, 2}, buffBrick{0, 3}, concreteLight{0, 4}, concreteDark{0, 5}, glassBlue{0, 6}, glassGreen{0, 7}, glassBronze{0, 8}, stucco{0, 9}, siding{0, 10},
      trim{0, 11}, roof{0, 12}, metal{0, 13}, shopWarm{0, 14}, shopCool{0, 15}, neonA{0, 16}, neonB{0, 17}, neonC{0, 18}, neonD{0, 19}, led{0, 20}, backlit{0, 21}, billboard{0, 22}, beacon{0, 23}, boarded{0, 24},
      derelict{0, 25}, sodium{0, 26}, corrugated{0, 27}, officeGrid{0, 28}, stoneArched{0, 29}, timber{0, 30}, darkGlass{0, 31};
  static constexpr AnySlot pole{1, 0}, lampWarm{1, 1}, lampCool{1, 2}, lampSodium{1, 3}, wood{1, 4}, binGreen{1, 5}, hydrant{1, 6}, shelterGlass{1, 7}, frame{1, 8}, adPanel{1, 9}, newsBox{1, 10}, planter{1, 11},
      foliage{1, 12}, foliageAlt{1, 13}, trunk{1, 14}, grass{1, 15}, paving{1, 16}, water{1, 17}, jet{1, 18}, plinth{1, 19}, bronze{1, 20}, sculpture{1, 21}, housing{1, 22}, signalRed{1, 23}, signalAmber{1, 24},
      signalGreen{1, 25}, signBlue{1, 26}, bollard{1, 27}, muralA{1, 28}, muralB{1, 29}, gravel{1, 30}, artNeon{1, 31};
};
std::string_view name_of(AnySlot s);
std::optional<AnySlot> slot_named(std::string_view name);

// ---- types.ts: what a catalogue holds

using Range = std::array<double, 2>;
template <class K>
using Weights = std::vector<std::pair<K, double>>;

enum class MassKind : std::uint8_t { extrude, podium, tower, setbacks, wings, cantilever, rows, nave, canopy, decks, diner, houseGarage, showroom, bigbox, drivethru, bays, carwash, parking, forecourt, trailers,
                                     campus, hall, stadium, cemetery, station, containers, substation, waterTower, tanks, stacks, commons, park, plaza, roof, crown, cornice, bands, unknown };
std::string_view name_of(MassKind k);
enum class BayKind : std::uint8_t { garage, tuning, fire, bus };
enum class VehicleKind : std::uint8_t { car, patrol, ambulance, truck, bus };

/** A massing operation. What each kind reads is its row in types.ts; a kind reads only its own fields. */
struct MassOp {
  MassKind op = MassKind::unknown;
  std::optional<double> passage, clearance;
  Range storeys{}, inset{}, step{}, depth{}, out{}, units{}, doors{}, fill{}, count{}, every{};
  std::optional<Range> tiers;
  bool slab = false, urban = false, mall = false;
  std::string shapes;  // 'L', 'U'
  BayKind bay = BayKind::garage;
  VehicleKind vehicle = VehicleKind::car;
  std::string kind;  // a campus's school or college, a tank farm's farm or gasometer
  Weights<std::string> tops, art, kinds;
};
enum class SignKind : std::uint8_t { storefront, blade, awning, rooftop, billboard, pole, ledCrown, ledEdges, marquee, floodlight, fascia, cross, flags };
struct SignRule {
  SignKind kind = SignKind::storefront;
  double chance = 0;
};
enum class RoofItem : std::uint8_t { waterTower, hvac, bulkhead, antenna, chimney };
struct RoofRule {
  RoofItem kind = RoofItem::hvac;
  double chance = 0;
  std::optional<Range> count;
};
struct FacadeStyle {
  std::string id;
  Range bay{}, storey{}, ground_h{};
};
struct ArchetypeFits {
  double min_front = 0, min_depth = 0;
  bool corner = false;
};
struct Affinity {
  std::array<std::optional<double>, 6> roads{};
  std::optional<double> corner;
};
struct Archetype {
  std::string id;
  ArchetypeFits fits;
  Range storeys{};
  std::array<double, 3> setbacks{};
  std::vector<MassOp> massing;
  std::vector<std::string> facades;
  Weights<AnySlot> materials;
  std::vector<SignRule> signs;
  std::vector<RoofRule> roof;
  std::optional<Affinity> affinity;
  bool solo = false;
  std::optional<Range> stoop;
};
struct UniqueRule {
  std::string archetype;
  bool per_city = true;
  std::vector<DistrictKind> districts;
  bool largest = false;
  std::optional<double> min_lots;
  std::optional<std::vector<RoadClass>> roads;
};
struct MaterialWindows {
  std::string type;
  double fill = 0, share = 0;
  bool warm = false;
};
struct MaterialPattern {
  std::string kind;
  double freq = 0, angle = 0, width = 0;
};
struct FacadeDetail {
  std::string material;
  std::optional<double> grime, foot, scale;
  std::optional<bool> edge;
};
struct MaterialInk {
  double hue = 0, chroma = 0, light = 0, span = 0;
  std::string finish;
};
struct MaterialSpec {
  double hue = 0, chroma = 0, light = 0, span = 0;
  std::string finish;
  std::optional<MaterialWindows> windows;
  std::optional<double> bloom;
  bool neon = false;
  std::optional<double> mirror;
  std::optional<std::string> screen;
  std::optional<double> dither;
  std::optional<MaterialPattern> pattern;
  std::optional<FacadeDetail> detail;
  std::optional<MaterialInk> detail_ink;
};
struct LookSpec {
  double share = 0, warm = 0, dirt = 0;
};
using PerDistrict = std::array<std::optional<double>, 7>;
struct Corners {
  std::string archetype;
  PerDistrict chance{};
};
struct CommonsSpec {
  std::string archetype;
  PerDistrict park{};
  double lake = 0;
};
struct BlendSpec {
  double reach = 80, max = 0.55;
};
struct Catalogue {
  std::string version;
  std::vector<Archetype> archetypes;
  std::map<std::string, FacadeStyle> facades;
  std::array<std::optional<MaterialSpec>, 32> materials{};
  std::array<std::vector<LookSpec>, 7> looks{};
  std::array<Weights<std::string>, 7> weights{};
  std::optional<std::string> landmark;
  PerDistrict murals{};
  bool has_murals = false;
  std::vector<UniqueRule> uniques;
  std::optional<Corners> corners;
  std::optional<CommonsSpec> commons;
  std::optional<BlendSpec> blend;
  const Archetype* archetype(std::string_view id) const;
};

enum class PlantKind : std::uint8_t { street, tree, palm, conifer, bush, hedge, flowers, grass };
std::string_view name_of(PlantKind k);
enum class PropKind : std::uint8_t { lamp, bench, bin, hydrant, busStop, newsBoxes, planter, bollards, tree, signal, signpost, art, pole, pylon, gantry, billboard, mast, sign, camera };
std::string_view name_of(PropKind k);
enum class ArtKind : std::uint8_t { none, fountain, pond, statue, sculpture, obelisk, neonRing, giantStatue };
enum class LampKind : std::uint8_t { lantern, arm, mast, globe };
struct LampStyle {
  LampKind kind = LampKind::lantern;
  double height = 0, arm = 0;
  int heads = 1;
  AnySlot head;
  double reach = 0;
};
struct FurnitureRule {
  PropKind kind = PropKind::bench;
  double every = 0, chance = 0;
  std::vector<RoadClass> roads;
  std::optional<PlantKind> plant;
};
struct InfraPower {
  Range spacing{};
  double offset = 0, height = 0, sag = 0, whole = 0, radial = 0;
};
struct InfraPoles {
  std::vector<DistrictKind> districts;
  std::vector<RoadClass> roads;
  double every = 0, height = 0, transformer = 0;
};
struct InfraHighway {
  double rail_curve = 0, gantry_min = 0;
  std::vector<DistrictKind> sound_walls;
  double wall_height = 0;
  Range billboards{};
  double cameras = 0;
};
struct InfraMasts {
  Range count{}, height{};
};
struct InfraCover {
  PerDistrict density{};
  std::optional<double> highway;
  std::vector<DistrictKind> lush;
};
struct InfraSpec {
  std::optional<InfraPower> power;
  std::optional<InfraPoles> poles;
  std::optional<InfraHighway> highway;
  std::optional<InfraMasts> masts;
  std::optional<InfraCover> cover;
};
struct StreetCatalogue {
  std::string version;
  std::map<std::string, LampStyle> lamp_styles;
  /** Per district kind, then at [7] the highway's. */
  std::array<std::string, 8> lamps{};
  std::array<double, 6> spacing{};
  bool infill = false;
  std::array<std::optional<double>, 6> sign_every{};
  std::array<std::optional<double>, 8> crowns{};
  std::array<std::vector<FurnitureRule>, 7> furniture{};
  std::array<std::optional<MaterialSpec>, 32> materials{};
  std::array<std::array<std::optional<std::string>, 6>, 7> lamps_by{};
  std::optional<InfraSpec> infra;
};

// ---- types.ts: what a plan holds

struct SolidBox {
  std::array<double, 3> c{}, h{};
  double yaw = 0;
  int mat = 0;
  bool wedge = false;
  double lo = 0;
  bool has_grid = false;
  std::array<double, 4> grid{};
};
struct SolidCapsule {
  std::array<double, 3> a{}, b{};
  double r = 0;
  int mat = 0;
};
struct BuildingSolid {
  int lod = 0, layer = 0;
  std::variant<SolidBox, SolidCapsule> shape;
  /** Keeps the level it was placed at (foundations.ts keepLevel). Working state of a build, not saved. */
  bool kept = false;
  const SolidBox* box() const { return std::get_if<SolidBox>(&shape); }
  const SolidCapsule* capsule() const { return std::get_if<SolidCapsule>(&shape); }
};
struct ParkedVehicle {
  std::string key;
  double x = 0, y = 0, z = 0, yaw = 0, hw = 0, hd = 0;
};
/** A route's point: x, z and sometimes a height. */
struct RoutePoint {
  double x = 0, z = 0, y = 0;
  bool has_y = false;
};
struct ParkingBay : ParkedVehicle {
  bool occupied = false;
  std::vector<RoutePoint> route;
};
struct GarageSurface {
  double x = 0, z = 0, yaw = 0, hw = 0, hd = 0, back = 0, front = 0;
};
using Point2 = std::array<double, 2>;
enum class Activity : std::uint8_t { none, fitness, play };
struct BuildingWalk {
  std::string key;
  double width = 0, clearance = 0;
  std::vector<Point2> path;
  Activity activity = Activity::none;
  std::optional<double> y;
};
struct ActivityAccess {
  std::string walk;
  std::vector<Point2> path;
};
struct BuildingActivityArea {
  int version = 1;
  std::string key;
  Activity kind = Activity::fitness;
  Point2 center{};
  double y = 0, heading = 0, radius = 0, body_radius = 0;
  ActivityAccess access;
};
struct BuildingApproach {
  double x = 0, z = 0, fx = 0, fz = 0, length = 0, half_width = 0;
};
struct Barrier {
  double x = 0, z = 0, hw = 0, hd = 0, yaw = 0, y_min = 0, y_max = 0;
};
struct DoorHole {
  double x = 0, z = 0, hw = 0, h = 0;
};
struct Door {
  double x = 0, z = 0, ground = 0, pave = 0;
};
struct LightSpot {
  double x = 0, z = 0, r = 0;
};
enum class TrafficSignKind : std::uint8_t { speed, stop, yield, no_entry, one_way, crossing, bend, parking, no_parking, merge, chevron };
std::string_view name_of(TrafficSignKind k);
struct TrafficSignSpec {
  TrafficSignKind kind = TrafficSignKind::speed;
  double limit = 50, variant = 0;
  int direction = 1;
  std::optional<int> road;
};
struct PropSpot {
  std::optional<TrafficSignSpec> sign;
  PropKind kind = PropKind::lamp;
  double x = 0, z = 0, r = 0;
  bool breaks = false;
};
struct PlantSpot {
  PlantKind kind = PlantKind::street;
  double x = 0, y = 0, z = 0, scale = 0, seed = 0;
};
enum class AdKind : std::uint8_t { billboard, backlit, shelter };
struct AdSlotSpec {
  std::string id;
  AdKind kind = AdKind::billboard;
  std::array<double, 2> size{};
  std::array<double, 3> pos{};
  std::array<double, 2> normal{};
};
struct WaterSpec {
  Obb obb;
  double y = 0;
};
struct AnchorSpot {
  double x = 0, y = 0, z = 0;
};
/** A building's piece: the name its op or function has in the TS, and its run of plan.solids, [from, to). */
struct BuildingPart {
  std::string name;
  int from = 0, to = 0;
};
enum class Condition : std::uint8_t { pristine, worn, derelict };
std::string_view name_of(Condition c);
struct BuildingPlan {
  std::vector<BuildingActivityArea> activity_areas;
  std::vector<BuildingWalk> walks;
  std::vector<BuildingApproach> approaches;
  std::vector<GarageSurface> surfaces;
  std::vector<Barrier> barriers;
  std::vector<DoorHole> doors;
  std::vector<ParkedVehicle> vehicles;
  std::vector<ParkingBay> parking;
  std::string key, archetype = "none";
  Condition condition = Condition::pristine;
  AnySlot wall = S::concreteLight;
  std::vector<BuildingSolid> solids;
  std::vector<Obb> footprint;
  double height = 0;
  std::optional<double> base, foot;
  std::optional<Door> door;
  std::vector<LightSpot> lights;
  std::vector<PropSpot> props;
  std::vector<PlantSpot> plants;
  std::vector<AdSlotSpec> ads;
  std::vector<WaterSpec> water;
  std::vector<AnchorSpot> anchors;
  /** kPartBuilding + the lot's index in City.lots. */
  int part = 0;
  std::vector<BuildingPart> parts;
};
struct DistrictLook {
  std::string key;
  DistrictKind kind = DistrictKind::core;
  std::vector<double> hues;
  double share = 0, warm = 0, dirt = 0, wealth = 0;
};

inline constexpr int kPartBuilding = kPartLot, kPartChunk = 6000000, kPartProp = 7000000;

// ---- frame.ts

struct Frame {
  double x = 0, z = 0, yaw = 0, hw = 0, hd = 0, y = 0;
};
const LotFront* main_front(const Lot& lot);
Frame frame_of(const Lot& lot);

// ---- zoning.ts

struct Rect {
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0;
};
enum class FeatureKind : std::uint8_t { pond, fountain, playground, bandstand };
struct Feature {
  double u = 0, v = 0, r = 0;
  FeatureKind kind = FeatureKind::pond;
  std::string lot;
};
struct Pier {
  double u = 0, v = 0, du = 0, dv = 0, len = 0;
  std::string lot;
};
/** A block kept whole as a park or a lake: its box, its water, its lots' boxes, its pieces, in the block's frame. */
struct CommonsBlock {
  int block = 0;
  bool lake = false;
  Rect rect;
  std::optional<Rect> water;
  double cx = 0, cz = 0, yaw = 0;
  std::unordered_map<std::string, Rect> lots;
  std::vector<Feature> features;
  std::optional<Pier> pier;
  Draws D;
};
struct Blend {
  DistrictKind kind = DistrictKind::core;
  double t = 0;
  Range band{};
};
/** What a city decides before any lot draws. Keeps its city and catalogue alive; there is one for the two together. */
struct Zoning {
  std::shared_ptr<const Catalogue> cat;
  std::shared_ptr<const City> city;
  std::map<int, std::string> landmarks;
  std::map<int, CommonsBlock> commons;
  std::unordered_map<std::string, std::string> assigned;
  std::unordered_map<std::string, Blend> blend;
  std::unordered_map<std::string, int> lot_index;
  const Lot* lot(std::string_view key) const;
};
std::shared_ptr<const Zoning> zoning_of(std::shared_ptr<const Catalogue> cat, std::shared_ptr<const City> city);
std::array<double, 2> lake_level(const CommonsBlock& c, const CityHeight& height);
std::optional<WaterSpec> lake_of(const CommonsBlock& c, double level);

// ---- plan.ts, city.ts

inline constexpr double kDoorLift = 0.02, kRiser = 0.17, kTread = 0.3, kLanding = 0.9, kCapShows = 0.12;

struct PlanOptions {
  bool resident_access_only = false, activity_areas = false;
  auto operator<=>(const PlanOptions&) const = default;
};
struct Planning {
  std::shared_ptr<const Catalogue> cat;
  std::shared_ptr<const City> city;
  /** Null: flat ground. */
  std::shared_ptr<const CityHeight> height;
  PlanOptions options;
};
/** The plan for a lot's building, as planLot makes it: before its approaches and site. */
BuildingPlan plan_lot(const Planning& p, const Lot& lot);
/** One lot alone, whole: its building, approaches and site, the same bits as in plan_city. */
BuildingPlan building_alone(const Planning& p, std::string_view lot_key);

struct BlockPlan {
  std::string key;
  int block = 0;
  DistrictLook look;
  std::vector<BuildingPlan> plans;
  std::optional<WaterSpec> lake;
};
/** One block alone, the same bits as in plan_city. Nothing if the block has no lots. */
std::optional<BlockPlan> block_alone(const Planning& p, int block);
std::vector<BlockPlan> plan_city(const Planning& p);
/** One copy of a city's plans for one city, catalogue, ground and options. */
std::shared_ptr<const std::vector<BlockPlan>> plans_of(const Planning& p);
/** plan_city after small batches of lots and blocks: progress() is the TS's yielded number after each stop. */
class PlanCitySteps {
 public:
  explicit PlanCitySteps(Planning p);
  ~PlanCitySteps();
  PlanCitySteps(const PlanCitySteps&) = delete;
  PlanCitySteps& operator=(const PlanCitySteps&) = delete;
  bool step();
  double progress() const;
  std::vector<BlockPlan> finish();

 private:
  struct State;
  std::unique_ptr<State> s_;
};

// ---- world.ts

/** What a world of solids is, with each solid's building or chunk. */
struct PlanWorld {
  std::vector<SolidBox> boxes;
  std::vector<SolidCapsule> capsules;
  std::vector<int> box_parts, capsule_parts;
};
PlanWorld world_of(const BuildingPlan& plan, int lod = 0, int layer = 0);
PlanWorld block_world(std::span<const BuildingPlan> plans, int lod = 0, int layer = 0);

// ---- paint.ts

struct FacadePattern {
  std::string kind;
  double freq = 1, angle = 0, width = 4, shift = 0;
};
struct FacadeLook {
  double hue = 0, chroma = 0, light = 0, span = 0;
  std::string finish;
  FacadePattern pattern;
};
struct FacadePaint {
  FacadeLook look;
  std::optional<FacadeLook> ink;
  std::string screen;
  double dither = 0;
  std::optional<double> mirror;
  std::optional<FacadeDetail> detail;
};
struct FacadeLayer {
  std::array<std::optional<FacadePaint>, 32> paint{};
  std::vector<float> bloom = std::vector<float>(32 * 4, 0.0f);
};
DistrictLook look_of(const Catalogue& cat, const District& district, double variant);
double block_variant(const Catalogue& cat, std::string_view seed, const District& district, int block);
FacadeLayer district_paint(const Catalogue& cat, const DistrictLook& look, bool night = true);
FacadeLayer street_paint(const StreetCatalogue& sc, const DistrictLook& look, bool night = true);

// ---- road-safety.ts

enum class GuardMaterial : std::uint8_t { timber, steel, concrete };
std::string_view name_of(GuardMaterial m);
struct GuardSpec {
  GuardMaterial material = GuardMaterial::timber;
  double height = 0, strength = 0, mass = 0;
  bool breaks = false;
};
struct RoadGuard : GuardSpec {
  double x = 0, z = 0, y = 0, yaw = 0, hw = 0, hd = 0;
};
std::optional<GuardSpec> road_protection(double drop, double curve, bool major = false);
/** `half` holds one half width, or one per sample. */
std::vector<RoadGuard> road_guards(std::span<const double> x, std::span<const double> z, std::span<const double> y, std::span<const double> half, const std::function<double(double, double)>& ground, bool major = false,
                                   const std::function<bool(double, double, double)>& clear = {});

// ---- street/roadside.ts

struct TrafficSignOptions {
  std::optional<double> variant;
  std::optional<int> direction;
};
std::vector<BuildingSolid> traffic_sign_solids(TrafficSignKind kind, double limit = 50, double x = 0, double y = 0, double z = 0, double yaw = 0, const TrafficSignOptions& options = {});
double traffic_sign_radius(TrafficSignKind kind, double variant);

// ---- street/plan.ts

struct StreetChunk {
  std::string key;
  int district = 0;
  std::vector<BuildingSolid> solids;
};
struct PropPart {
  std::string chunk;
  int from = 0, to = 0;
};
struct StreetBarrier {
  double x = 0, z = 0, hw = 0, hd = 0, yaw = 0;
  /** A guard's, where this is one. */
  std::optional<RoadGuard> guard;
  double y_min = 0, y_max = 0;
};
struct StreetSign {
  std::string id, text;
  std::array<double, 2> size{};
  std::array<double, 3> pos{};
  std::array<double, 2> normal{};
};
struct StreetPlan {
  std::vector<StreetChunk> chunks;
  std::vector<LightSpot> lights;
  std::vector<PropSpot> props;
  std::vector<std::optional<PropPart>> parts;
  std::vector<PlantSpot> plants;
  std::vector<AdSlotSpec> ads;
  std::vector<StreetBarrier> barriers;
  std::vector<StreetSign> signs;
};
struct Driveway {
  double x = 0, z = 0, fx = 0, fz = 0;
  std::optional<double> length, half_width;
};
struct XZ {
  double x = 0, z = 0;
};
struct StreetGrid {
  std::vector<Driveway> driveways;
  std::vector<XZ> substations, feeds;
};
struct StreetPlanning {
  std::shared_ptr<const StreetCatalogue> sc;
  std::shared_ptr<const City> city;
  std::shared_ptr<const CityHeight> height;
  StreetGrid grid;
};
StreetPlan plan_streets(const StreetPlanning& p);
/** One copy of a city's street plan, for a plan with no grid: a grid is data of the caller's. */
std::shared_ptr<const StreetPlan> streets_of(const StreetPlanning& p);
/** plan_streets paused between ordered batches: progress() is the TS's yielded number after each stop. */
class PlanStreetsSteps {
 public:
  explicit PlanStreetsSteps(StreetPlanning p);
  ~PlanStreetsSteps();
  PlanStreetsSteps(const PlanStreetsSteps&) = delete;
  PlanStreetsSteps& operator=(const PlanStreetsSteps&) = delete;
  bool step();
  double progress() const;
  StreetPlan finish();

 private:
  struct State;
  std::unique_ptr<State> s_;
};
/** A chunk of the street plan by its key, or by its grid cell ("x,z"). */
const StreetChunk* street_chunk(const StreetPlan& plan, std::string_view key);

// ---- parts and saves

/** A city's buildings and streets by name: block[n], lot[key] with its archetype, its pieces under it, street chunks and props. */
std::vector<CityPart> architecture_parts(std::span<const BlockPlan> blocks, const StreetPlan* streets = nullptr);
std::vector<std::uint8_t> save_plans(std::span<const BlockPlan> blocks);
std::vector<BlockPlan> load_plans(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> save_streets(const StreetPlan& plan);
StreetPlan load_streets(std::span<const std::uint8_t> bytes);

}  // namespace keel
