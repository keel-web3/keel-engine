// A city as data: packages/city. A site, a road graph held by keel_road, blocks and the lots in them, districts, and past them the
// ground, the weather, the plows, a world of places and the land round a city. All a function of the seed.
//
// Everything is one hierarchy: city(seed, size, cell, wants, options), then its parts. CityPlan is the identity: it always runs, and
// a block's lots are cut from it alone, so one block built by itself has the same bits as that block in the whole city. Roads stay
// keel_road's: a city holds a shared RoadGraph and a RoadField and never a copy of either.
//
// Parts: city_parts names them apart from the geometry, so no vectored bit moves. Numeric ids stay underneath:
//
//   id    0..        a road, by edge id
//         1000000+n  block n
//         2000000+n  lot n, in City.lots order
//         3000000+n  district n
//         4000000+n  landmark n
//
// Everything a generator returns is plain data with save and load beside it. Height and region queries read plain data only.
#pragma once

#include <cmath>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/elevation.hpp"
#include "keel/road.hpp"

namespace keel {

// ---- site.ts

/** Seeded draws: `u` is 0..1, `flat` -1..1, both by name and up to two indices. */
class Draws {
 public:
  Draws(std::string_view seed, std::string_view part);
  double u(std::string_view tag, double i = 0, double j = 0) const;
  double flat(std::string_view tag, double i = 0, double j = 0) const { return u(tag, i, j) * 2 - 1; }

 private:
  int base_ = 0;
};

enum class EdgeTrait : std::uint8_t { ocean, mountain, river, desert, forest };
std::string_view name_of(EdgeTrait trait);

struct SiteEdge {
  EdgeTrait trait = EdgeTrait::ocean;
  double bearing = 0;
};
/** A city's cell in a world grid. */
struct CellRef {
  std::string world;
  double x = 0, z = 0;
};
struct CitySite {
  std::string seed;
  double size = 1500, core = 0, yaw = 0, spacing = 0;
  std::vector<SiteEdge> edges;
  std::optional<CellRef> cell;
};
enum class GateSide : std::uint8_t { west, east, south, north };
struct Gate {
  double x = 0, z = 0;
  GateSide side = GateSide::west;
};
std::vector<Gate> gates_of(const CellRef& cell, double size);
CitySite site_of(std::string_view seed, double size = 1500, const std::optional<CellRef>& cell = std::nullopt);

// ---- types.ts

struct Obb {
  double x = 0, z = 0, hw = 0, hd = 0, yaw = 0;
};
enum class LotUse : std::uint8_t { tower, block, shop, garage, yard };
std::string_view name_of(LotUse use);
struct LotFront {
  int edge = 0, face = 0;
  RoadClass cls = RoadClass::street;
};
struct Lot {
  Obb obb;
  std::array<double, 2> height{};
  LotUse use = LotUse::block;
  int frontage = -1, block = 0, district = 0;
  /** "block:k:row": the seed of everything built here. */
  std::string key;
  std::vector<LotFront> fronts;
  std::optional<std::string> left, right;
};
enum class DistrictKind : std::uint8_t { core, midtown, oldtown, industrial, docks, strip, suburb };
std::string_view name_of(DistrictKind kind);
struct District {
  int id = 0;
  DistrictKind kind = DistrictKind::core;
  double density = 0, wealth = 0, decay = 0;
  std::vector<double> hues;
  std::vector<int> blocks;
};
struct Block {
  int id = 0;
  std::vector<std::array<double, 2>> corners;
  std::array<int, 2> cell{};
};
/** What a game wants a city to keep a place for. */
struct LandmarkWant {
  std::string kind, name;
  double half_l = 0, half_d = 0;
  std::optional<std::vector<DistrictKind>> districts;
  std::optional<RoadClass> road;
};
struct LandmarkGate {
  int edge = 0;
  double x = 0, z = 0, yaw = 0;
};
struct Landmark {
  std::string kind, name;
  Obb obb;
  int block = 0;
  LandmarkGate gate;
};
struct CityLink {
  double bearing = 0;
  bool bridge = false;
};
struct CityOptions {
  std::optional<int> bridges;
  std::optional<std::vector<SiteEdge>> edges;
  std::optional<std::vector<CityLink>> links;
};

// ---- sidewalks.ts

struct Sidewalk {
  double kerb = 0, slab = 0;
};
Sidewalk sidewalk_of(RoadClass cls);
inline double sidewalk_reach(RoadClass cls, double half) {
  const Sidewalk s = sidewalk_of(cls);
  return half + s.kerb + s.slab;
}
double junction_radius(const RoadGraph& g, int node);

// ---- terrain.ts, climate.ts

enum class Biome : std::uint8_t { city, ocean, mountain, river, desert, forest };
std::string_view name_of(Biome biome);
struct Ground {
  double height = 0;
  Biome biome = Biome::city;
};
inline constexpr double kSeaLevel = -2.5;
Ground ground_at(const CitySite& site, double x, double z);

enum class Climate : std::uint8_t { temperate, boreal, subtropical, mediterranean, arid };
std::string_view name_of(Climate climate);
struct ClimateAltitude {
  double conifers_above = 0, treeline = 0;
};
ClimateAltitude climate_altitude(Climate c);
Climate climate_of(const CitySite& site);

// ---- arterials.ts

struct CellStreet {
  char along = 'i';
  int from = -1, to = -1;
};
/** One lattice cell with four corners, and its street if it has one. The order is the order they were laid. */
struct LatticeCell {
  int i = 0, j = 0;
  std::optional<CellStreet> street;
};
struct LatticeNode {
  int i = 0, j = 0, node = 0;
};
/** The road network and the lattice it was laid from. The graph and its field are keel_road's, held once. */
struct Network {
  std::shared_ptr<const RoadGraph> graph;
  std::shared_ptr<RoadField> field;
  std::vector<LatticeNode> lattice;
  std::vector<LatticeCell> streets;
  /** Per CityOptions.links entry, the node its freeway ends at (-1: none could be laid). */
  std::vector<int> portals;
};
Network lay_roads(const CitySite& site, const CityOptions& options = {});
double portal_radius(const CitySite& site, double bearing);
double city_reach(const CitySite& site);
inline constexpr double kFreewayHalf = 12, kRampHalf = 4.4;

// ---- city.ts, blocks.ts, districts.ts, landmarks.ts

inline constexpr int kPartBlock = 1000000, kPartLot = 2000000, kPartDistrict = 3000000, kPartLandmark = 4000000;

/** A city's identity: everything but its lots. It always runs; a block's lots are cut from this alone. */
struct CityPlan {
  CitySite site;
  std::shared_ptr<const Network> net;
  std::vector<Block> blocks;
  std::vector<District> districts;
  /** Per block, its district. */
  std::vector<int> block_district;
  std::vector<Landmark> landmarks;
};
struct City {
  std::shared_ptr<const CityPlan> plan;
  std::vector<Lot> lots;
  const CitySite& site() const { return plan->site; }
  const RoadGraph& graph() const { return *plan->net->graph; }
};

CitySite city_site(std::string_view seed, double size = 1500, const std::optional<CellRef>& cell = std::nullopt, const CityOptions& options = {});
std::vector<Block> blocks_of(const Network& net);
std::array<double, 2> block_centre(const Block& b);
struct Districts {
  std::vector<District> districts;
  std::vector<int> block_district;
};
Districts districts_of(const CitySite& site, const std::vector<Block>& blocks);
std::vector<Landmark> claim_landmarks(const CitySite& site, const RoadGraph& graph, const std::vector<Block>& blocks, const std::vector<District>& districts, const std::vector<int>& block_district,
                                      std::span<const LandmarkWant> wants);

/** The identity from the seed: the site, the roads, the blocks, districts and landmarks. No lot is cut. */
CityPlan plan_city(std::string_view seed, double size = 1500, const std::optional<CellRef>& cell = std::nullopt, std::span<const LandmarkWant> wants = {}, const CityOptions& options = {});
/** One block's lots, alone: the same bits as that block's in generate_city. Empty for a landmark's block or one too small. */
std::vector<Lot> lots_of_block(const CityPlan& plan, int block);
/** One lot alone: its block's lots, then the one with this key. Nothing if it was dropped. */
std::optional<Lot> lot_alone(const CityPlan& plan, std::string_view key);
/** Every block's lots, in block order. */
City city_from_plan(std::shared_ptr<const CityPlan> plan);
City generate_city(std::string_view seed, double size = 1500, const std::optional<CellRef>& cell = std::nullopt, std::span<const LandmarkWant> wants = {}, const CityOptions& options = {});
/** One copy of a city for one set of arguments: the same arguments give the same pointer while anyone holds it. */
std::shared_ptr<const City> shared_city(std::string_view seed, double size = 1500, const std::optional<CellRef>& cell = std::nullopt, std::span<const LandmarkWant> wants = {}, const CityOptions& options = {});

/** One named part of a city. The names are the ones the TS already has. */
struct CityPart {
  std::string path, kind, tag, on;
  int id = 0;
};
/** Roads (keel_road's names under road.), districts, blocks, their lots, and landmarks. */
std::vector<CityPart> city_parts(const City& city);

std::vector<std::uint8_t> save_city(const City& city);
City load_city(std::span<const std::uint8_t> bytes);

// ---- junctions.ts

struct JunctionArm {
  int edge = 0;
  bool at_start = false;
  RoadClass cls = RoadClass::street;
  double half = 0, dx = 0, dz = 0;
  int group = -1;
  double box = 0;
  std::optional<std::array<double, 2>> crossing;
  std::optional<double> stop;
  double sight = 0;
};
struct JunctionCorner {
  int a = 0, b = 0;
  double r = 0;
};
struct Junction {
  int node = 0;
  double x = 0, z = 0;
  std::vector<JunctionArm> arms;
  std::vector<JunctionCorner> corners;
  double reach = 0;
};
inline constexpr double kCrossingWidth = 3, kCrossingGap = 0.5, kStopGap = 1.2, kStopWidth = 0.45, kSight = 9;
double kerb_return(RoadClass cls);

struct StreetAt {
  RoadAt road;
  RoadClass cls = RoadClass::street;
  double kerb = 0, kerb_w = 0, slab_w = 0;
  bool box = false, crossing = false, near_crossing = false, stop = false, sight = false;
  int node = -1;
  std::optional<JunctionArm> arm;
  double to_junction = 0;
};
struct JunctionNear {
  std::optional<JunctionArm> arm;
  int node = -1;
  double to_junction = 0;
};
struct Crossing {
  int edge = 0, node = 0;
  bool at_start = false;
  double from = 0, to = 0;
};

/** The streets of a network, read at any point. */
class Streets {
 public:
  explicit Streets(const Network& net);
  Streets(std::shared_ptr<const RoadGraph> graph, std::shared_ptr<RoadField> field);
  const std::vector<Junction>& junctions() const { return list_; }
  std::optional<StreetAt> at(double x, double z) const;
  StreetAt describe(double x, double z, const RoadAt& at) const;
  JunctionNear junction_at(int edge, double along) const;
  double kerb_at(double x, double z, const std::optional<RoadAt>& at) const;
  std::vector<Crossing> crossings() const;
  const RoadGraph& graph() const { return *graph_; }
  const RoadField& field() const { return *field_; }

 private:
  struct Shape {
    Junction j;
    std::vector<std::vector<double>> lines;
  };
  struct Ends {
    int s_node = -1, e_node = -1;
    std::optional<JunctionArm> start_arm, end_arm;
  };
  double group(const Shape& s, int g, double x, double z) const;
  double fillet(const Shape& s, double x, double z) const;
  void build();
  std::shared_ptr<const RoadGraph> graph_;
  std::shared_ptr<RoadField> field_;
  std::vector<Junction> list_;
  std::vector<Shape> shapes_;
  std::map<std::pair<long long, long long>, std::vector<int>> grid_;
  std::map<int, Ends> arms_of_;
};

// ---- terraces.ts, height.ts

/** A side's pavement back edge, sampled along it. */
struct TerraceSide {
  std::vector<double> x, z, y;
  double ax = 0, az = 0, ex = 0, ez = 0, l2 = 1;
};
/** A block's ground: exactly what its cells were set to. */
struct Terrace {
  int block = 0;
  std::vector<TerraceSide> sides;
  double at(double x, double z) const;
};

double max_grade(RoadClass cls);
inline constexpr double kKerbStep = 0.15;

/** A city's ground, one continuous surface. Plain data: heights, the land as it lay, road profiles and pads. */
struct CityHeight {
  HeightGrid grid, land;
  double min = 0, max = 0, slope = 0;
  std::vector<CorridorProfile> profiles;
  std::map<std::string, double> pads;
  std::shared_ptr<const RoadGraph> graph;
  std::shared_ptr<RoadField> field;

  double height_at(double x, double z) const { return sample(grid, x, z); }
  double natural(double x, double z) const { return sample(land, x, z); }
  double pad(const Lot& lot) const;
  double pavement_at(double x, double z, std::optional<int> edge = std::nullopt) const;
  double road_at(int edge, double s) const;
  std::array<double, 2> under(double x, double z, double hw, double hd, double yaw) const;
  /** The surface as keel_elevation reads it, with the land's own steepest in place of a bridge deck's flanks. */
  Elevation elevation() const { return {&grid, min, max, slope}; }
};

/** city_height a stretch at a time: bounded rows and batches, a road a step, a few blocks and lots a step. */
class CityHeightSteps {
 public:
  CityHeightSteps(std::shared_ptr<const City> city, double cell = 2);
  ~CityHeightSteps();
  CityHeightSteps(const CityHeightSteps&) = delete;
  CityHeightSteps& operator=(const CityHeightSteps&) = delete;
  /** One stretch. False when the ground is done. */
  bool step();
  double progress() const;
  /** Drains what's left. */
  std::shared_ptr<const CityHeight> finish();

 private:
  struct State;
  std::unique_ptr<State> s_;
};
std::shared_ptr<const CityHeight> city_height(std::shared_ptr<const City> city, double cell = 2);
/** One copy of a city's ground for one city and cell size. */
std::shared_ptr<const CityHeight> height_of(std::shared_ptr<const City> city, double cell = 2);

std::vector<std::uint8_t> save_height(const CityHeight& h);
/** The ground back from bytes, on the city it was made for: road queries read that city's graph. */
CityHeight load_height(std::span<const std::uint8_t> bytes, const City& city);

// ---- weather.ts

inline constexpr double kGameEpochMs = 1788220800000.0, kGameMinuteMs = 1000, kMinutesPerDay = 1440, kDaysPerYear = 360, kRoadSnow = 0.35;
inline double game_minute_at(double ms) { return std::floor((ms - kGameEpochMs) / kGameMinuteMs); }

enum class Season : std::uint8_t { spring, summer, autumn, winter };
std::string_view name_of(Season s);
struct Calendar {
  double minute = 0, year = 0, day_of_year = 0, minute_of_day = 0;
  Season season = Season::spring;
  double year_phase = 0, season_phase = 0, sun = 0;
};
Calendar calendar_at(double minute);

enum class CloudKind : std::uint8_t { clear, cirrus, cumulus, stratus, nimbostratus, storm, fog };
enum class Intensity : std::uint8_t { none, light, medium, heavy };
enum class Precip : std::uint8_t { none, rain, sleet, snow };
enum class RoadSurface : std::uint8_t { dry, wet, snow, ice };
std::string_view name_of(CloudKind k);
std::string_view name_of(Intensity k);
std::string_view name_of(Precip k);
std::string_view name_of(RoadSurface k);

struct Sky {
  double minute = 0, cover = 0;
  CloudKind kind = CloudKind::clear;
  double rate = 0, wind_dir = 0, wind = 0, gust = 0, lightning = 0, fog = 0, temp = 0;
};
struct AirNow {
  double temp = 0;
  Precip precip = Precip::none;
  Intensity intensity = Intensity::none;
  double rate = 0;
};
struct Here {
  AirNow air;
  double water = 0;
  bool ice = false;
  double snow = 0;
};

/** A city's weather: a pure function of the site and the minute. */
class Weather {
 public:
  explicit Weather(const CitySite& site);
  Climate climate() const { return climate_; }
  Sky sky(double minute) const;
  Here at(double x, double z, double altitude, double minute) const { return plowed(x, z, altitude, minute, {}); }
  AirNow now(double x, double z, double altitude, double minute) const;
  RoadSurface surface_at(double x, double z, double altitude, double minute) const;
  /** at() on a road the plows have been down, at these minutes (ascending). */
  Here plowed(double x, double z, double altitude, double minute, std::span<const double> passes) const;

 private:
  Climate climate_;
  int seed_ = 0;
  double ox_ = 0, oz_ = 0;
};
RoadSurface road_surface_of(const Here& h);

// ---- plows.ts

inline constexpr double kPlowShift = kMinutesPerDay;
struct PlowLeg {
  int plow = 0, edge = 0;
  bool fwd = false;
  double t0 = 0, t1 = 0;
};
struct PlowAt {
  int plow = 0, edge = 0;
  double s = 0;
  bool fwd = false;
  double x = 0, z = 0, yaw = 0;
};
class Plows {
 public:
  explicit Plows(std::shared_ptr<const City> city);
  int fleet() const { return fleet_; }
  const std::vector<PlowLeg>& legs(double shift) const { return drive(shift).legs; }
  std::vector<PlowAt> at(double minute) const;
  std::vector<double> passes(int edge, double s, double minute) const;
  Here road(double x, double z, double altitude, double minute) const;
  RoadSurface surface_at(double x, double z, double altitude, double minute) const { return road_surface_of(road(x, z, altitude, minute)); }
  double cleared(int edge, double s, double x, double z, double altitude, double minute) const;

 private:
  struct Shift {
    std::vector<PlowLeg> legs;
    std::map<int, std::vector<PlowLeg>> by_edge;
  };
  std::optional<double> call_out(double shift) const;
  const Shift& drive(double shift) const;
  std::shared_ptr<const City> city_;
  Weather weather_;
  int fleet_ = 0;
  std::vector<int> depots_;
  // A shift is the same drive however often it's read, and legs() hands out a reference to it: kept for the fleet's life.
  mutable std::mutex lock_;
  mutable std::map<double, std::optional<double>> callouts_;
  mutable std::map<double, Shift> shifts_;
};
/** One fleet for one city. */
std::shared_ptr<const Plows> plows_for(const std::shared_ptr<const City>& city);

// ---- venues.ts

enum class VenueKind : std::uint8_t { dirt, drift, derby };
enum class VenueSurface : std::uint8_t { dirt, tarmac, mud };
enum class CourseName : std::uint8_t { oval, rally, skidpad, technical, stage };
std::string_view name_of(VenueKind k);
std::string_view name_of(VenueSurface k);
std::string_view name_of(CourseName k);
struct CourseJump {
  int i = 0;
  double h = 0;
};
struct VenueCourse {
  CourseName name = CourseName::oval;
  VenueSurface surface = VenueSurface::dirt;
  bool closed = false;
  std::vector<double> x, z, half, crest;
  std::vector<CourseJump> jumps;
  double length = 0;
};
struct VenueGate {
  double x = 0, z = 0, yaw = 0;
};
struct VenueBowl {
  double v = 0, hw = 0, hd = 0;
};
struct Venue {
  VenueKind kind = VenueKind::dirt;
  std::string seed;
  double x = 0, z = 0, y = 0, yaw = 0, hw = 0, hd = 0;
  VenueSurface surface = VenueSurface::dirt;
  VenueGate gate;
  std::vector<VenueCourse> courses;
  std::optional<VenueBowl> bowl;
};
struct Splash {
  int i0 = 0, i1 = 0;
};
struct RallyStage {
  VenueCourse course;
  std::string seed;
  std::vector<double> y;
  std::vector<Splash> splashes;
  std::vector<int> hairpins;
  VenueGate start, finish;
  int road = 0;
};
/** A course laid out in the venue's frame, before it's put in the world. */
struct VenueLocal {
  std::vector<double> u, v, half, crest;
  std::vector<CourseJump> jumps;
  bool closed = false;
};
struct VenueLayoutCourse {
  CourseName name = CourseName::oval;
  VenueSurface surface = VenueSurface::dirt;
  VenueLocal local;
};
struct VenueLayout {
  std::vector<VenueLayoutCourse> courses;
  std::optional<VenueBowl> bowl;
};
std::array<double, 2> venue_box(VenueKind kind);
VenueLayout venue_layout(VenueKind kind, const Draws& d);
VenueCourse place_course(CourseName name, VenueSurface surface, const VenueLocal& l, double x, double z, double yaw);
std::array<double, 2> venue_local(double vx, double vz, double vyaw, double x, double z);
struct RallyControls {
  std::vector<double> xs, zs, rs;
};
RallyControls rally_controls(const Draws& d, int t, double sx, double sz, double ex, double ez);
struct Fillet {
  std::vector<double> x, z;
  int length = 0;
  double rmin = 0;
};
Fillet fillet_path(std::span<const double> xs, std::span<const double> zs, std::span<const double> rs);
struct RallyProfile {
  std::vector<double> crest;
  std::vector<CourseJump> jumps;
  std::vector<int> hairpins;
  std::vector<Splash> splashes;
};
RallyProfile rally_profile(const Draws& d, std::span<const double> x, std::span<const double> z, std::span<const double> y, const std::function<bool(int)>& wet);
bool nears_self(std::span<const double> x, std::span<const double> z, double clear, int gap, int step);

// ---- region-types.ts, region.ts

enum class RegionLand : std::uint8_t { plains, farmland, hills, mountains, valley, forest, desert, ocean, sprawl };
std::string_view name_of(RegionLand k);
enum class SettlementKind : std::uint8_t { metro, city, town, village, industrial };
std::string_view name_of(SettlementKind k);
enum class SiteKind : std::uint8_t { airport, windfarm, solar, powerplant, quarry, mast, farm, orchard, truckstop, drivein, golf, marina, lighthouse, park, trailers, motel, billboard, substation, dam, dirttrack, driftpark, derby, tankfarm };
std::string_view name_of(SiteKind k);
enum class RegionRoadKind : std::uint8_t { freeway, road, rail, dirt };
std::string_view name_of(RegionRoadKind k);
enum class LineKind : std::uint8_t { pylon, pole, pipe };
std::string_view name_of(LineKind k);

inline constexpr double kRegionReach = 9000;

struct RegionSector {
  double bearing = 0;
  RegionLand land = RegionLand::plains;
  double backdrop = 0;
  std::optional<double> shore;
};
struct Lake {
  double x = 0, z = 0, r = 0, level = 0;
};
struct River {
  std::vector<double> x, z;
  double width = 0, level = 0;
};
struct Sea {
  double bearing = 0, level = 0;
};
struct Settlement {
  SettlementKind kind = SettlementKind::town;
  double x = 0, z = 0, y = 0, r = 0, top = 0;
  std::string seed;
  std::optional<int> place;
};
struct RegionSite {
  SiteKind kind = SiteKind::farm;
  double x = 0, z = 0, y = 0, yaw = 0, size = 0;
  std::string seed;
  std::optional<int> tier;
};
struct Airport {
  double x = 0, z = 0, y = 0, yaw = 0, length = 0;
  int runways = 1;
  double spacing = 0;
  int tier = 0;
};
struct RegionCloud {
  double x = 0, z = 0, y = 0, r = 0;
  int seed = 0;
};
struct RegionSky {
  std::array<double, 2> wind{};
  double cover = 0;
  std::vector<RegionCloud> clouds;
};
struct RegionRoad {
  RegionRoadKind kind = RegionRoadKind::road;
  std::vector<double> x, z, y;
  std::vector<std::uint8_t> pier;
  double half = 0;
};
struct RegionLine {
  LineKind kind = LineKind::pylon;
  bool feed = false;
  std::vector<double> x, z, y;
};
struct RegionGround {
  RegionLand land = RegionLand::plains;
  std::optional<double> water;
  double forest = 0, rock = 0, snow = 0, sand = 0;
  int field = -1;
};
struct AroundPlace {
  int place = 0;
  SettlementKind kind = SettlementKind::town;
  double x = 0, z = 0, r = 0, land = 0, top = 0;
  std::string seed;
};
struct AroundRoad {
  int link = 0, portal = -1;
  bool bridge = false;
  std::vector<double> x, z, y;
};
/** What a city's region sees of its world, in its own frame. */
struct RegionAround {
  std::vector<AroundPlace> places;
  std::vector<AroundRoad> roads;
};
struct RegionLink {
  int link = 0, road = 0, portal = 0;
};
/** The land round a city: plain data, and its height and ground read from nothing else. */
struct Region {
  std::string seed;
  double edge = 0, reach = kRegionReach, sprawl = 0;
  std::vector<RegionSector> sectors;
  std::optional<Sea> sea;
  std::vector<Lake> lakes;
  std::optional<River> river;
  std::vector<Settlement> settlements;
  std::vector<RegionSite> sites;
  std::vector<RegionRoad> roads;
  std::vector<RegionLine> lines, pipes;
  Airport airport;
  /** Whether `airport` stands yet: settled_height reads it once it does. */
  bool has_airport = false;
  /** dirt, drift, derby. */
  std::vector<Venue> venues;
  RallyStage rally;
  std::optional<Settlement> industry;
  RegionSky sky;
  std::vector<double> exits;
  std::vector<RegionLink> links;

  // What the land is worked from, kept so a saved region reads the same.
  CitySite site;
  int land_seed = 0;
  double ox = 0, oz = 0;
  std::vector<AroundPlace> places;
  struct CorridorCell {
    double x = 0, z = 0, y = 0, d = 0;
  };
  std::unordered_map<long long, CorridorCell> corridor;
  std::unordered_map<long long, std::vector<int>> buckets;

  double height_at(double x, double z) const;
  RegionGround ground(double x, double z) const;
  // The stages of the land: what the generator reads as it goes.
  double noise(double s, double x, double z, double scale, int octaves = 4) const;
  void weights(double x, double z, std::vector<double>& out) const;
  RegionLand land_at_point(double x, double z) const;
  double backdrop_at(double x, double z, double e) const;
  double base_height(double x, double z) const;
  double wet_height(double x, double z) const;
  double settled_height(double x, double z) const;
  bool wet_at(double x, double z) const;
  double lake_r(const Lake& l, double x, double z) const;
  void add_bucket(double x, double z, int id, int i);

 private:
  double ridged(double s, double x, double z, double scale) const;
  double land_height(RegionLand land, double x, double z, double e, double shore) const;
  double corridor_at(double x, double z, double h) const;
};

inline constexpr int kPartSettlement = 5000000, kPartRegionRoad = 5100000, kPartSite = 5200000, kPartLine = 5300000, kPartPipe = 5400000, kPartVenue = 5500000, kPartRally = 5600000;
Region city_region(const City& city, const RegionAround* around = nullptr);
/** One copy of a city's region. */
std::shared_ptr<const Region> region_of(std::shared_ptr<const City> city, const RegionAround* around = nullptr);
/** A region's named parts: venues, rally stage, airport, sites, roads, lines. */
std::vector<CityPart> region_parts(const Region& region);
std::vector<std::uint8_t> save_region(const Region& region);
Region load_region(std::span<const std::uint8_t> bytes);

// ---- world.ts

enum class PlaceKind : std::uint8_t { metro, city, suburb, town, industrial };
std::string_view name_of(PlaceKind k);
enum class LinkKind : std::uint8_t { freeway, bridge };
std::string_view name_of(LinkKind k);
struct WorldPlace {
  int id = 0;
  PlaceKind kind = PlaceKind::city;
  std::string seed;
  double size = 0, x = 0, z = 0;
  int parent = -1, depth = 0;
  std::vector<int> links;
  CityOptions options;
};
struct WorldLink {
  int id = 0;
  LinkKind kind = LinkKind::freeway;
  int a = 0, b = 0;
  std::array<int, 2> at{};
  std::shared_ptr<const Path> path;
  std::vector<double> y;
  double seam = 0, clearance = 0;
};
struct CityWorld {
  std::string seed;
  std::vector<WorldPlace> places;
  std::vector<WorldLink> links;
};
CityWorld generate_city_world(std::string_view seed, std::optional<int> places = std::nullopt);
/** One place's city alone: the world's layout always runs, and no other place is built. */
City world_city(const CityWorld& world, int place, std::span<const LandmarkWant> wants = {}, CityOptions options = {});
RegionAround region_around(const CityWorld& world, int place, double reach = 9000);
int place_at(const CityWorld& world, double x, double z);
std::vector<std::uint8_t> save_world(const CityWorld& world);
CityWorld load_world(std::span<const std::uint8_t> bytes);

}  // namespace keel
