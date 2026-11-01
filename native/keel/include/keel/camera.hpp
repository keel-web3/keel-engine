// packages/camera: cameras and the rigs that move them. A camera is an eye, a target, a fov, a yaw and a pitch, and a rig steps it on the
// game's fixed steps: orbit, chase, first, frame, rail, fixed. Every rig is a part, by name in RIG_PARTS, and any rig runs alone without
// a camera around it. The car cameras are here too: packages/camera/src/car.ts.
//
// Math.sin and the like are the host's in the TypeScript, so this is keel::jsmath, and the vectors hold on darwin-arm64 only.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "keel/frame.hpp"
#include "keel/physics.hpp"

namespace keel::camera {

/** An AABB: x0, y0, z0, x1, y1, z1. */
using Bounds6 = std::array<double, 6>;

/** Anything a camera watches. `pos` is its feet. Each optional reads as the TypeScript's undefined. */
struct Subject {
  Vec3 pos{0, 0, 0};
  std::optional<double> yaw;
  std::optional<Vec3> vel;
  std::optional<double> height, radius;
  std::string mode;
  std::optional<Vec3> wall;
  std::optional<Bounds6> bounds;
};

/** What the camera must not enter. The spans are read for the call, not kept. */
struct CameraWorld {
  std::span<const Solid> boxes;
  std::span<const Solid> wedges;
  std::optional<double> floor_y;
  std::function<double(const Vec3&)> distance;
};

struct LookInput {
  std::optional<std::array<double, 2>> look;
};

/** What a rig makes each step. */
struct RigView {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  std::optional<double> fov;
};
/** What to render. */
struct View {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  double fov = 0;
};

/** The camera as a rig sees it. */
struct CameraLike {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  double yaw = 0, pitch = 0, width = 0, height = 0, aspect = 0, base_fov = 0;
};

struct OrbitState {
  double yaw = 0, pitch = 0;
  std::optional<Vec3> pivot;
  std::optional<double> arm;
  double arm_vel = 0, idle = 0;
};
struct ChaseState {
  double yaw = 0;
  std::array<double, 2> side{0, 0};
  std::optional<Vec3> eye, look;
  std::optional<double> arm;
  double arm_vel = 0, reach = 0;
};
struct FirstState {
  double yaw = 0, pitch = 0;
};
struct FrameState {
  double turn = 0;
  std::optional<Vec3> eye, target;
};
struct RailState {
  double t = 0;
};
/** A rig's own state: nothing for a rig that has none to save, the built-in rigs' by type, and a rig of your own's as bytes. */
using RigState = std::variant<std::monostate, OrbitState, ChaseState, FirstState, FrameState, RailState, std::vector<std::uint8_t>>;

class Rig {
 public:
  virtual ~Rig() = default;
  const std::string& name() const { return name_; }
  bool hides_subject() const { return hides_; }
  virtual void enter(const CameraLike&, const Subject&, bool /*fresh*/) {}
  virtual RigView step(double dt, const Subject& subject, const CameraWorld& world, const LookInput& input, const CameraLike* cam) = 0;
  virtual RigState save() const { return std::monostate{}; }
  virtual void load(const RigState&) {}

 protected:
  Rig(std::string name, bool hides) : name_(std::move(name)), hides_(hides) {}

 private:
  std::string name_;
  bool hides_;
};

/** The rigs by part id: the index in this table. The table holds names and nothing else. */
inline constexpr std::array<std::string_view, 6> RIG_PARTS = {"orbit", "chase", "first", "frame", "rail", "fixed"};
/** A rig's part id, or nothing for a name that isn't a built-in rig. */
std::optional<std::uint32_t> rig_part(std::string_view name);

Vec3 dir_of(double yaw, double pitch);
double fov_for_target(double w, double h, double base = 1.15);
double fill_for_target(double w, double h);
double clearance(const CameraWorld& world, const Vec3& p);
double sphere_cast(const CameraWorld& world, const Vec3& from, const Vec3& to, double radius = 0.2);
inline constexpr double SKIN = 0.08;
Vec3 normal_at(const CameraWorld& world, const Vec3& p);
struct ArmPath {
  std::vector<Vec3> points;
  double reach = 0;
};
ArmPath arm_path(const CameraWorld& world, const Vec3& from, const Vec3& to, double radius = 0.2);
Vec3 along_path(std::span<const Vec3> points, double s);
Bounds6 bounds_of(const Subject& s);

struct OrbitOptions {
  double distance = 3.4, above = 0.45, shoulder = 0, pitch = -0.28, min_pitch = -1.2, max_pitch = 0.55;
  double follow = 18, follow_y = 9, recover = 6, radius = 0.2, recenter = 0, recenter_rate = 1.5;
};
class OrbitRig final : public Rig {
 public:
  explicit OrbitRig(const OrbitOptions& o = {});
  void enter(const CameraLike& cam, const Subject& s, bool fresh) override;
  RigView step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) override;
  RigState save() const override;
  void load(const RigState& st) override;
  OrbitOptions opt;
  double yaw = 0, pitch = 0;
  std::optional<Vec3> pivot;
  std::optional<double> arm;
  double arm_vel = 0, idle = 0;
};

struct ChaseOptions {
  double distance = 3, height = 1.5, rise = 0.12, look_height = 0.7, look_ahead = 1.4, lead = 0.12;
  double turn = 1.45, turn_by_speed = 0.145, swing = 1.5, swing_rate = 3.6, eye_rate = 7.4, look_rate = 14, recover = 6, radius = 0.2;
  double above = 0.35, unblock = 4;
};
class ChaseRig final : public Rig {
 public:
  explicit ChaseRig(const ChaseOptions& o = {});
  void enter(const CameraLike& cam, const Subject& s, bool fresh) override;
  RigView step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) override;
  RigState save() const override;
  void load(const RigState& st) override;
  ChaseOptions opt;
  double yaw = 0;
  std::array<double, 2> side{0, 0};
  std::optional<Vec3> eye, look;
  std::optional<double> arm;
  double arm_vel = 0, reach = 0;
};

struct FirstOptions {
  double eye_height = 0.88, min_pitch = -1.45, max_pitch = 1.45;
};
class FirstRig final : public Rig {
 public:
  explicit FirstRig(const FirstOptions& o = {});
  void enter(const CameraLike& cam, const Subject& s, bool fresh) override;
  RigView step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) override;
  RigState save() const override;
  void load(const RigState& st) override;
  FirstOptions opt;
  double yaw = 0, pitch = 0;
};

/** A yaw, a direction, or nothing: the subject's heading. */
using Front = std::variant<std::monostate, double, Vec3>;

struct FrameViewOptions {
  Front front;
  double turn = 0, elevation = 0.14, fov = 1.15, aspect = 1, fill = 0.8, near = 0.3;
};
struct FrameViewResult {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  double distance = 0, yaw = 0;
};
FrameViewResult frame_view(const Subject& s, const FrameViewOptions& o = {});

struct FrameOptions {
  double turn = 0.45, elevation = 0.14, spin = 0, rate = 6;
  std::optional<double> fill;
  /** Truthy only: 0, like null, means none. */
  std::optional<double> pixels;
  Front front;
  bool collide = true;
  double radius = 0.2;
};
class FrameRig final : public Rig {
 public:
  explicit FrameRig(const FrameOptions& o = {});
  void enter(const CameraLike& cam, const Subject& s, bool fresh) override;
  RigView step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) override;
  RigState save() const override;
  void load(const RigState& st) override;
  FrameOptions opt;
  double turn = 0;
  std::optional<Vec3> eye, target;
};

/** At `at` seconds the eye is here, looking at `target` (none: at the subject), with this fov (none: the camera's). */
struct RailKey {
  double at = 0;
  Vec3 eye{0, 0, 0};
  std::optional<Vec3> target;
  std::optional<double> fov;
};
struct RailOptions {
  std::vector<RailKey> keys;
  bool loop = true;
  double speed = 1;
  std::optional<double> period;
  std::string name = "rail";
};
class RailRig final : public Rig {
 public:
  explicit RailRig(RailOptions o = {});
  void enter(const CameraLike& cam, const Subject& s, bool fresh) override;
  RigView step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) override;
  RigState save() const override;
  void load(const RigState& st) override;
  /** The view at rig time t (for scrubbing). Throws with no keys. */
  RigView at(double t, const Subject* s) const;
  RailOptions opt;
  double t = 0;
};

struct FixedOptions {
  std::optional<Vec3> eye, target;
  std::optional<double> fov;
  /** `rest`: what a rail takes. keys_given: rest has its own keys, and they win over `eye`. */
  RailOptions rest;
  bool keys_given = false;
  FixedOptions() { rest.name = "fixed"; }
};
std::shared_ptr<RailRig> fixed_rig(const FixedOptions& o = {});

/** A physics body as a camera reads it. */
Subject subject_of(const BodyState& body, double height = 1.1, double radius = 0.26);

struct ShakeOptions {
  double max = 0.05, decay = 1.6;
};
struct CameraOptions {
  std::string mode = "orbit";
  double width = 128, height = 128;
  std::optional<double> fov;
  double blend = 0.3, fov_kick = 0;
  std::array<double, 2> kick_speeds{6, 12};
  double hide_within = 0.35;
  ShakeOptions shake;
  OrbitOptions orbit;
  ChaseOptions chase;
  FirstOptions first;
  FrameOptions frame;
  RailOptions rail;
  FixedOptions fixed;
  /** More rigs by name, or replacements for the built-in ones. */
  std::vector<std::pair<std::string, std::shared_ptr<Rig>>> rigs;
};
struct Blend {
  View from;
  double t = 0, dur = 0;
};

/** Everything a camera knows that its options don't. The rigs are by name, in the camera's order; a rig with nothing to save is left out. */
struct CameraState {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  double fov = 0, yaw = 0, pitch = 0;
  std::string mode;
  double width = 0, height = 0, time = 0, trauma = 0, nod = 0, nod_vel = 0;
  /** (Infinity, before the first step, is nothing: the state is plain data.) */
  std::optional<double> near_subject;
  bool entering = false, fresh = false;
  std::optional<Blend> blending;
  double kick = 0;
  std::vector<std::pair<std::string, RigState>> rigs;
};
std::vector<std::uint8_t> save_camera(const CameraState& state);
CameraState load_camera(std::span<const std::uint8_t> bytes);

class Camera {
 public:
  explicit Camera(CameraOptions o = {});

  Vec3 eye{0, 2, -4}, target{0, 1, 0};
  double fov = 0, yaw = 0, pitch = 0;
  std::string mode;
  double width = 128, height = 128, time = 0, trauma = 0, nod = 0, nod_vel = 0;
  double near_subject = 0;

  double aspect() const { return width / height; }
  double base_fov() const;
  Rig& rig() const { return rig_of(mode); }
  /** A rig by name, as the mode names it; throws for a name there isn't. */
  Rig& rig_of(std::string_view name) const;
  const std::vector<std::pair<std::string, std::shared_ptr<Rig>>>& rigs() const { return rigs_; }
  OrbitRig& orbit() const;
  ChaseRig& chase() const;
  FrameRig& frame() const;

  bool hides_subject() const;
  void set_target(double w, double h);
  void set_mode(std::string_view name, std::optional<double> blend = std::nullopt);
  void step(double dt, const Subject& subject, const CameraWorld& world = {}, const LookInput& input = {});
  void shake(double amount);
  void thud(double amount);
  View view() const;
  std::pair<double, double> move(double forward, double strafe) const;
  CameraState save() const;
  void load(const CameraState& st);

 private:
  CameraLike like() const;

  CameraOptions opt_;
  std::vector<std::pair<std::string, std::shared_ptr<Rig>>> rigs_;
  bool entering_ = true, fresh_ = true;
  std::optional<Blend> blending_;
  double kick_ = 0;
};

// ---- packages/camera/src/car.ts

enum class CarMode : std::uint8_t { chase, cockpit, dash, first, hood, bumper };
std::string_view name_of(CarMode mode);
std::optional<CarMode> car_mode_named(std::string_view name);

/** Metres forward of the centre, up from the road, and to the side (+ the car's right). */
struct CarPlace {
  double along = 0, up = 0;
  std::optional<double> side;
};
struct CarHood {
  double along = 0, up = 0;
  std::optional<double> nose_along, nose_up;
  /** Flat [along, up, sideFrom, sideTo] fours: bonnet_crest. */
  std::optional<std::vector<double>> crest;
};
struct CarLens {
  std::optional<double> widen, kick, aspect;
};
struct CarPose {
  double x = 0, z = 0, yaw = 0, speed = 0;
  std::optional<double> y;
  double half_length = 0, height = 0;
  std::optional<CarHood> hood;
  std::optional<CarPlace> cockpit, dash;
  std::optional<double> bonnet, pitch, roll;
  std::optional<CarLens> lens;
};
inline constexpr double BONNET_MOST = 1.0 / 3, BONNET_LEAST = 0.14;

struct CrestMesh {
  std::span<const float> positions;
  std::span<const std::uint32_t> indices;
};
/** bonnetCrest a piece at a time, so it can be spread over steps. points() gives the same whatever the runs were. */
class CrestBuilder {
 public:
  explicit CrestBuilder(double from, double cell = 0.025, double across = 0.02);
  /** Read triangles [first, end) of a mesh; end defaults to all of them. */
  void add(const CrestMesh& mesh, double first = 0, std::optional<double> end = std::nullopt);
  std::vector<double> points() const;

 private:
  void put(double x, double y, double z);
  double from_, cell_, across_;
  std::vector<std::array<double, 4>> top_;  // in the order a Map's first set() put them
  std::unordered_map<std::uint64_t, std::size_t> at_;
};
std::vector<double> bonnet_crest(std::span<const CrestMesh> meshes, double from, double cell = 0.025, double across = 0.02);

struct CarShot {
  Vec3 eye{0, 0, 0}, target{0, 0, 0};
  double fov = 0;
};
struct CarCameraOptions {
  std::optional<CarMode> mode;
  std::optional<double> fov, speed_fov, follow;
  std::optional<std::vector<CarMode>> cycle;
};
/** Everything a car camera knows that its options don't. */
struct CarCameraState {
  CarMode mode = CarMode::chase;
  std::optional<double> yaw_lag;
  double dist = 5.5, fov_now = 0;
  std::optional<double> lens_fov;
};
std::vector<std::uint8_t> save_car_camera(const CarCameraState& state);
CarCameraState load_car_camera(std::span<const std::uint8_t> bytes);

class CarCamera {
 public:
  explicit CarCamera(const CarCameraOptions& o = {});
  CarMode cycle();
  CarShot step(const CarPose& pose, double dt);
  void reset();
  CarCameraState state;

 private:
  CarShot frame(const CarPose& pose, double dt);
  std::vector<CarMode> order_;
  double base_fov_, speed_fov_, follow_;
};
CarShot mirror_shot(const Vec3& eye, double yaw, double fov = 0.55, double look = 30, double drop = 0.4);

}  // namespace keel::camera
