// What places solids, and a building under construction: frame.ts's Placer and Build, in the building's own metres and turned into
// the world as they're added. Every op and detail writes through this, so none of them do trig.
#pragma once

#include <array>
#include <cmath>
#include <coroutine>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/architecture.hpp"
#include "keel/js_math.hpp"

namespace keel::arch {

inline constexpr double kInf = std::numeric_limits<double>::infinity();
inline constexpr double kPi = 3.141592653589793;

inline double sign(double v) { return v > 0 ? 1 : v < 0 ? -1 : v; }
inline double clamp(double v, double lo, double hi) { return js::max(lo, js::min(hi, v)); }
/** Number.prototype.toFixed(1). */
std::string fixed1(double x);
std::string num(double x);

// zoning.ts
inline Draws draws_of(const City& city, const Lot& lot) { return Draws(city.site().seed, "bldg|" + lot.key); }
inline bool fits_lot(const Archetype& a, const Frame& f, const Lot& lot) { return f.hw * 2 >= a.fits.min_front && f.hd * 2 >= a.fits.min_depth && (!a.fits.corner || lot.fronts.size() >= 2); }

struct Mass {
  double x = 0, z = 0, hw = 0, hd = 0, y0 = 0, y1 = 0;
  AnySlot slot;
  /** A thing on the lot, not a building: it stands on the ground where it is, with no plinth. */
  bool thing = false;
};
struct Site {
  double x = 0, z = 0, hw = 0, hd = 0;
};
inline Mass mass_on(const Site& s, double y0, double y1, AnySlot slot) { return {s.x, s.z, s.hw, s.hd, y0, y1, slot}; }

/** A commons lot's building: its block, and its own middle in the block's frame. */
struct CommonsSite {
  const CommonsBlock* info = nullptr;
  double u = 0, v = 0, level = 0;
  std::optional<double> floor;
};

struct Placer {
  bool emit_solids = true;
  Draws D;
  Frame frame;
  std::vector<BuildingSolid>& solids;
  std::vector<PlantSpot>& plants;
  std::vector<AdSlotSpec>& ads;
  double top = 0;
  bool is_build = false;
};

/** What a build makes: held apart so that a copy of the Build (a raised deck) writes to the same place. */
struct BuildOut {
  std::vector<BuildingSolid> solids;
  std::vector<PlantSpot> plants;
  std::vector<AdSlotSpec> ads;
  std::vector<BuildingActivityArea> activity_areas;
  std::vector<BuildingWalk> walks;
  std::vector<GarageSurface> surfaces;
  std::vector<Barrier> barriers;
  std::vector<DoorHole> doors;
  std::vector<ParkedVehicle> vehicles;
  std::vector<ParkingBay> parking;
  std::vector<Mass> masses;
  std::vector<LightSpot> lights;
  std::vector<PropSpot> props;
  std::vector<WaterSpec> water;
  std::vector<AnchorSpot> anchors;
};

struct Build : Placer {
  bool activity_areas_enabled = false;
  BuildOut& out;
  std::string key;
  Site site;
  double bay = 0, storey = 0, ground_h = 0;
  double storeys = 0, height = 0;
  AnySlot wall;
  bool derelict = false;
  AnySlot neon;
  std::optional<CommonsSite> commons;
};

struct BoxOptions {
  bool grid = false;
  std::optional<std::array<double, 4>> metric;
  bool wedge = false;
  double lo = 0, turn = 0;
};
std::array<double, 2> to_frame(const Placer& b, double wx, double wz);
std::array<double, 3> to_world(const Placer& b, double x, double y, double z);
void add_box(Placer& b, int lod, double x, double y, double z, double w, double h, double d, AnySlot slot, const BoxOptions& o = {});
void add_capsule(Placer& b, int lod, const std::array<double, 3>& a, const std::array<double, 3>& e, double r, AnySlot slot);
Placer sub_placer(const Placer& p, double x, double z, double turn = 0);
Placer placer_at(const Draws& D, double x, double z, double yaw, std::vector<BuildingSolid>& solids, std::vector<PlantSpot>& plants, std::vector<AdSlotSpec>& ads, double y = 0);
void add_plant(Placer& p, PlantKind kind, double x, double y, double z, double scale, double seed);
void add_ad(Placer& p, std::string id, AdKind kind, double x, double y, double z, double w, double h);
void add_mass(Build& b, const Mass& m, int lod = 2);
const Mass* top_mass(const Build& b);
double within(const Draws& D, std::string_view tag, const Range& r, double i = 0);
double count(const Draws& D, std::string_view tag, const Range& r, double i = 0);

/** A name by weight, by a named draw (walked in the weights' own order). */
template <class K>
std::optional<K> pick(const Draws& D, std::string_view tag, const std::vector<std::pair<K, double>>& weights, double i = 0) {
  double total = 0;
  for (const auto& kv : weights) total += js::max(0, kv.second);
  if (total <= 0) return std::nullopt;
  double at = D.u(tag, i) * total;
  std::optional<K> last;
  for (const auto& kv : weights) {
    const double w = js::max(0, kv.second);
    if (w <= 0) continue;
    last = kv.first;
    if (at < w) return kv.first;
    at -= w;
  }
  return last;
}
inline AnySlot pick_slot(const Draws& D, std::string_view tag, const std::vector<std::pair<AnySlot, double>>& weights, AnySlot otherwise, double i = 0) { return pick(D, tag, weights, i).value_or(otherwise); }

// foundations.ts
Mass thing(Mass m);
void keep_level(Build& b, std::size_t from);
std::vector<Mass> ground_masses(const Build& b);
struct Floor {
  double base = 0, rise = 0;
  Door door;
};
Floor floor_of(const CityHeight& height, const Frame& f, const Site& s, const Draws& D, const std::optional<Range>& stoop, std::optional<int> edge);
double plinths(Build& b, const CityHeight& height);
void stoop_steps(Build& b, const CityHeight& height, double rise);
void settle(Build& b, const CityHeight& height);

// massing.ts
bool mass(Build& b, const MassOp& op);
void gable(Build& b, double x, double z, double hw, double hd, double y, double rise, AnySlot slot);
// business.ts
struct VehiclePlacement {
  VehicleKind kind = VehicleKind::car;
  double x = 0, z = 0, turn = 0, i = 0, y = 0;
  std::optional<AnySlot> paint;
};
void vehicle(Build& b, const VehiclePlacement& v);
struct LotMast {
  double x = 0, z = 0, h = 0;
  AnySlot head = S::sodium;
};
void mast(Build& b, const LotMast& m);
struct ParkingRows {
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0, fill = 0;
  bool lamps = true;
};
double parking_rows(Build& b, const ParkingRows& p);
bool business_op(Build& b, const MassOp& op);
// civic.ts
bool civic_op(Build& b, const MassOp& op);
// commons.ts
void commons(Build& b);
// roofs.ts
void roof(Build& b, const MassOp& op);
void crown(Build& b, const MassOp& op);
void cornice(Build& b);
void bands(Build& b, const MassOp& op);
void rooftop(Build& b, const std::vector<RoofRule>& rules);
// signs.ts
void signs(Build& b, const std::vector<SignRule>& rules);
// street/parks.ts
void park(Build& b, const MassOp& op);
void plaza(Build& b, const MassOp& op);
void mural(Build& b, double side);
// street/art.ts
double art(Placer& p, ArtKind kind, double x = 0, double z = 0);
ArtKind art_named(std::string_view name);
// street/furniture.ts
struct Lamp {
  double r = 0;
  std::vector<LightSpot> lights;
};
Lamp lamp(Placer& p, const LampStyle& s);
double bench(Placer& p, double x = 0, double z = 0);
double tree(Placer& p, double x = 0, double z = 0, double scale = 1, PlantKind kind = PlantKind::street);
double furniture(Placer& p, PropKind kind, std::optional<PlantKind> plant = std::nullopt);
double signal(Placer& p, double arm, AnySlot lit);
double signpost(Placer& p);
inline const LampStyle kLantern{LampKind::lantern, 3.6, 0, 1, S::lampWarm, 10};
// street/ground-cover.ts, park-activity.ts, activity-access.ts
void ground_cover(Build& b, const Site& s, const std::function<bool(double, double, double)>& clear);
bool park_activity(Build& b, double x, double z, int index);
std::optional<ActivityAccess> activity_access(const Build& b, const Point2& center);
inline constexpr double kActivityRadius = 1.7, kActivityBodyRadius = 0.35;
// street/roadside.ts
using Hook = std::array<double, 3>;
struct HookedPiece {
  double r = 0;
  std::vector<Hook> hooks;
};
HookedPiece pylon(Placer& p, double H);
HookedPiece steel_pole(Placer& p, double H);
HookedPiece utility_pole(Placer& p, double H, bool can);
void wire(Placer& p, int lod, const Hook& a, const Hook& b, double sag, int segs, double r, AnySlot slot = S::housing);
inline Hook hook_at(const Placer& p, const Hook& h) { return to_world(p, h[0], h[1], h[2]); }
struct GantryBoard {
  double x = 0, y = 0, z = 0, w = 0, h = 0;
  int facing = 1;
};
std::vector<GantryBoard> gantry(Placer& p, double reach, double half);
void rail_run(Placer& p, double len);
void wall_panel(Placer& p, double len, double h);
double billboard(Placer& p, const std::string& id, double pole, double w, double h);
double radio_mast(Placer& p, double H);
double traffic_sign(Placer& p, TrafficSignKind kind, double limit = 50, const TrafficSignOptions& options = {});
double traffic_camera(Placer& p);

// approaches.ts, site-access.ts
bool open_space(const Archetype& a);
void with_approaches(BuildingPlan& plan, const City& city, const Lot& lot, const CityHeight* height, const PlanOptions& options);
void with_site_access(BuildingPlan& plan, const City& city, const Lot& lot, const CityHeight* height, const PlanOptions& options);

/** A generator of numbers, ending in nothing: the TS's function*, as a stopping point after each yield. */
struct Steps {
  struct promise_type {
    double value = 0;
    std::exception_ptr error;
    Steps get_return_object() { return Steps{std::coroutine_handle<promise_type>::from_promise(*this)}; }
    std::suspend_always initial_suspend() noexcept { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    std::suspend_always yield_value(double v) {
      value = v;
      return {};
    }
    void return_void() {}
    void unhandled_exception() { error = std::current_exception(); }
  };
  explicit Steps(std::coroutine_handle<promise_type> h) : h_(h) {}
  Steps(Steps&& o) noexcept : h_(std::exchange(o.h_, {})) {}
  Steps(const Steps&) = delete;
  ~Steps() {
    if (h_) h_.destroy();
  }
  /** On to the next yield. False when it has finished. */
  bool next() {
    if (!h_ || h_.done()) return false;
    h_.resume();
    if (h_.promise().error) std::rethrow_exception(h_.promise().error);
    return !h_.done();
  }
  double value() const { return h_.promise().value; }

 private:
  std::coroutine_handle<promise_type> h_;
};

}  // namespace keel::arch
