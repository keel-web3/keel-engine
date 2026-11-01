// A character's body and the solids it collides with: packages/physics. Kinematic, stepped at a fixed rate, every angle through
// dmath, so a run is the same bits on every host. Solids and rails are the world's own and the body only reads them, so one
// world can feed any number of bodies. The body's state is plain values: BodyState saves and reloads with the same bits.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "keel/frame.hpp"

namespace keel {

/** A box or a wedge, turned about y. A wedge's top slopes from its foot at local +z (lo x its height there) to full height at -z. */
struct Solid {
  Vec3 c{0, 0, 0}, h{0, 0, 0};
  double yaw = 0;
  bool wedge = false;
  double lo = 0;
};

/** A distance and the outward normal there. */
struct Hit {
  double d = 0;
  Vec3 n{0, 0, 0};
};

using Rail = std::vector<Vec3>;
struct RailPoint {
  double d = 0;
  int i = 0;
  double t = 0;
  Vec3 q{0, 0, 0}, tan{0, 0, 0};
  double seg_len = 0;
};

Hit box_distance(const Vec3& p, const Solid& box);
Hit wedge_distance(const Vec3& p, const Solid& wedge);
/** Either, by what the solid says it is. */
Hit solid_distance(const Vec3& p, const Solid& solid);
/** A wedge's cross-section (local z, y), counter-clockwise. */
std::array<std::array<double, 2>, 4> wedge_section(const Solid& wedge);
/** A wedge's slope in radians: 0 flat, pi/2 a wall. */
double slope_of(const Solid& wedge);
/** The nearest point on a rail to p; nothing for a rail of fewer than two points. */
std::optional<RailPoint> nearest_on_rail(const Vec3& p, const Rail& rail);

/** The body's feel. Each default is TUNING's. */
struct Tuning {
  double radius = 0.26, gravity = 24, run_speed = 9.5, run_accel = 48, friction = 30, air_accel = 16, jump = 8.6;
  double coyote = 0.1, buffer = 0.12, wall_min = 4.5, wall_gravity = 0.16, wall_time = 1.35, wall_kick = 7.5, wall_up = 7.4;
  double rail_snap = 0.45, rail_lift = 0.28, rail_push = 3, rail_cruise = 11, rail_max = 14, skim_min = 6.5, skim_drag = 1.4, respawn = 0.9;
  double slope_max = 42, max_fall = 30, step_down = 0.3;
};

enum class BodyMode : std::uint8_t { ground, air, wall, grind, skim, sink };
enum class BodyEventType : std::uint8_t { landed, jumped, wall_start, wall_running, wall_end, wall_jump, rail_start, grinding, rail_end, skim_start, skimming, splash_in, respawn };
std::string_view name_of(BodyMode mode);
std::string_view name_of(BodyEventType type);

/** One thing that happened in a step. `speed` for landed, `n` for wall events, `tan` for grinding. */
struct BodyEvent {
  BodyEventType type = BodyEventType::jumped;
  Vec3 at{0, 0, 0};
  double speed = 0;
  Vec3 dir{0, 0, 0};
};

struct BodyInput {
  std::array<double, 2> move{0, 0};
  bool jump = false, hold = false;
};

/** Solids and rails a body collides with. Boxes marked wedge are moved over to the wedges, as the TypeScript does. */
struct CharacterWorld {
  std::vector<Solid> boxes, wedges;
  std::vector<Rail> rails;
  double water_y = 0;
};

/** Everything that changes as a body runs. Plain values only. */
struct BodyState {
  Vec3 pos{0, 1, 0}, vel{0, 0, 0};
  BodyMode mode = BodyMode::air;
  double facing = 0, time = 0, wall_time = 0, rail_s = 0, rail_dir = 1, coyote = 0, buffer = 0, sinking = 0;
  std::optional<Vec3> wall, wall_face, slope;
  int rail = -1;
  Vec3 checkpoint{0, 1, 0};
  std::vector<BodyEvent> events;
};
std::vector<std::uint8_t> save_body(const BodyState& state);
BodyState load_body(std::span<const std::uint8_t> bytes);

class Character {
 public:
  Character(std::shared_ptr<const CharacterWorld> world, Vec3 spawn = {0, 1, 0}, Tuning tuning = {});
  /** One fixed step. */
  const BodyState& step(double dt, const BodyInput& input);
  BodyState state;

 private:
  struct Contact;
  struct Below;
  struct Beside;
  Contact collide();
  std::optional<Below> ground_below() const;
  bool runnable(const Vec3& n, const Solid& b) const;
  std::optional<Beside> wall_beside(const std::optional<Vec3>& face = std::nullopt) const;
  void emit(BodyEventType type, double speed = 0, const Vec3& dir = {0, 0, 0});

  std::shared_ptr<const CharacterWorld> world_;
  Tuning k_;
  double walkable_;
};

}  // namespace keel
