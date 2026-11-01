// packages/camera/src/car.ts, in its order.
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "keel/camera.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"

namespace keel::camera {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.141592653589793;
constexpr double kHorizonMost = 0.88;
constexpr double kClear = 0.15;
constexpr std::string_view kModes[] = {"chase", "cockpit", "dash", "first", "hood", "bumper"};

// A Map's key: 0 and -0 are one key, and so is every NaN.
std::uint64_t key_bits(double k) {
  if (std::isnan(k)) return 0x7ff8000000000000ull;
  return std::bit_cast<std::uint64_t>(k == 0 ? 0.0 : k);
}

}  // namespace

std::string_view name_of(CarMode mode) { return kModes[static_cast<int>(mode)]; }
std::optional<CarMode> car_mode_named(std::string_view name) {
  for (int i = 0; i < 6; ++i)
    if (kModes[i] == name) return static_cast<CarMode>(i);
  return std::nullopt;
}

CrestBuilder::CrestBuilder(double from, double cell, double across) : from_(from), cell_(cell), across_(across) {}

void CrestBuilder::put(double x, double y, double z) {
  if (z < from_) return;
  const double key = js_round((z - from_) / cell_) * 4096 + js_round(x / across_) + 2048;
  const auto found = at_.find(key_bits(key));
  if (found == at_.end()) {
    at_.emplace(key_bits(key), top_.size());
    top_.push_back({z, y, x, x});
    return;
  }
  auto& was = top_[found->second];
  if (y > was[1] + 0.005) was = {z, y, x, x};
  else if (y >= was[1] - 0.005) {
    if (y > was[1]) {
      was[0] = z;
      was[1] = y;
    }
    was[2] = js::min(was[2], x);
    was[3] = js::max(was[3], x);
  }
}

void CrestBuilder::add(const CrestMesh& mesh, double first, std::optional<double> end) {
  const auto& p = mesh.positions;
  const auto& ix = mesh.indices;
  const double last = js::min(static_cast<double>(ix.size()) / 3, end.value_or(kInf));
  for (double t = first * 3; t < last * 3; t += 3)
    for (int e = 0; e < 3; ++e) {
      const auto base = static_cast<std::size_t>(t);
      const std::size_t a = std::size_t{ix[base + static_cast<std::size_t>(e)]} * 3, b = std::size_t{ix[base + static_cast<std::size_t>((e + 1) % 3)]} * 3;
      const double ax = p[a], ay = p[a + 1], az = p[a + 2], bx = p[b], by = p[b + 1], bz = p[b + 2];
      if (az < from_ && bz < from_) continue;
      const double n = js::max(1, std::ceil(dhypot(bx - ax, by - ay, bz - az) / 0.01));
      for (double k = 0; k <= n; k += 1) {
        const double s = k / n;
        put(ax + (bx - ax) * s, ay + (by - ay) * s, az + (bz - az) * s);
      }
    }
}

std::vector<double> CrestBuilder::points() const {
  std::vector<double> out;
  out.reserve(top_.size() * 4);
  for (const auto& q : top_) out.insert(out.end(), q.begin(), q.end());
  return out;
}

std::vector<double> bonnet_crest(std::span<const CrestMesh> meshes, double from, double cell, double across) {
  CrestBuilder c(from, cell, across);
  for (const CrestMesh& m : meshes) c.add(m);
  return c.points();
}

CarCamera::CarCamera(const CarCameraOptions& o)
    : order_(o.cycle.value_or(std::vector<CarMode>{CarMode::chase, CarMode::cockpit, CarMode::dash, CarMode::first})),
      base_fov_(o.fov.value_or(1.05)), speed_fov_(o.speed_fov.value_or(0.3)), follow_(o.follow.value_or(4.5)) {
  state.mode = o.mode.value_or(CarMode::chase);
  state.fov_now = base_fov_;
}

CarMode CarCamera::cycle() {
  const auto it = std::find(order_.begin(), order_.end(), state.mode);
  const std::size_t i = it == order_.end() ? 0 : static_cast<std::size_t>(it - order_.begin()) + 1;
  state.mode = order_[i % order_.size()];
  reset();
  return state.mode;
}
void CarCamera::reset() {
  state.yaw_lag.reset();
  state.lens_fov.reset();
}

CarShot CarCamera::step(const CarPose& pose, double dt) {
  const CarShot shot = frame(pose, dt);
  const double y = pose.y.value_or(0);
  if (y == 0) return shot;
  return {{shot.eye[0], shot.eye[1] + y, shot.eye[2]}, {shot.target[0], shot.target[1] + y, shot.target[2]}, shot.fov};
}

CarShot CarCamera::frame(const CarPose& pose, double dt) {
  const double t = js::min(0.1, js::max(0, dt));
  const double pace = js::min(1, std::fabs(pose.speed) / 72);
  state.fov_now += (base_fov_ + speed_fov_ * pace - state.fov_now) * js::min(1, t * 3);
  const double fx = jsmath::sin(pose.yaw), fz = jsmath::cos(pose.yaw);
  if (state.mode == CarMode::chase) {
    if (!state.yaw_lag) state.yaw_lag = pose.yaw;
    double d = pose.yaw - *state.yaw_lag;
    while (d > kPi) d -= 2 * kPi;
    while (d < -kPi) d += 2 * kPi;
    *state.yaw_lag += d * js::min(1, t * follow_);
    const double lx = jsmath::sin(*state.yaw_lag), lz = jsmath::cos(*state.yaw_lag);
    state.dist += (pose.half_length * 2.4 + 2.2 + pace * 2.5 - state.dist) * js::min(1, t * 2);
    return {{pose.x - lx * state.dist, pose.height + 1.3 + pace * 0.4, pose.z - lz * state.dist}, {pose.x + fx * 3, pose.height * 0.55, pose.z + fz * 3}, state.fov_now};
  }
  const double pitch = pose.pitch.value_or(0), roll = pose.roll.value_or(0);
  const CarMode mode = state.mode;
  const bool seat = mode == CarMode::cockpit || mode == CarMode::first;
  // `at`: the place the mode reads. The hood has no side.
  std::optional<CarPlace> at;
  if (seat) at = pose.cockpit;
  else if (mode == CarMode::dash && pose.dash) at = pose.dash;
  else if ((mode == CarMode::dash || mode == CarMode::hood) && pose.hood) at = CarPlace{pose.hood->along, pose.hood->up, std::nullopt};
  const double along = at ? at->along : (seat ? -pose.half_length * 0.1 : mode == CarMode::bumper ? pose.half_length + 0.05 : pose.half_length * 0.45);
  double up = at ? at->up : (seat ? pose.height - 0.15 : mode == CarMode::bumper ? 0.45 : pose.height * 0.8);
  const double side = at && at->side ? *at->side : 0;
  const double fov = state.fov_now + (mode == CarMode::bumper ? 0.08 : 0);
  double tip = seat ? 0.05 : mode == CarMode::bumper ? 0.008 : 0.03;
  const double share = mode == CarMode::dash ? js::min(0.29, pose.bonnet.value_or(0.25)) : mode == CarMode::hood ? 0.27 : 0;
  const std::vector<double>* crest = share > 0 && pose.hood && pose.hood->crest ? &*pose.hood->crest : nullptr;
  const auto off = [&](std::size_t i) { return js::max(0, (*crest)[i + 2] - side, side - (*crest)[i + 3]); };
  if (crest)
    for (std::size_t i = 0; i + 3 < crest->size(); i += 4) {
      const double ahead = (*crest)[i] - along;
      if (ahead > 0.05 && off(i) < ahead * 2 + 0.1) up = js::max(up, (*crest)[i + 1] + ahead * jsmath::tan(kClear));
    }
  const CarLens lens = pose.lens.value_or(CarLens{});
  const double drawn = (fov + lens.widen.value_or(0)) * lens.kick.value_or(1);
  state.lens_fov = !state.lens_fov ? drawn : *state.lens_fov + (drawn - *state.lens_fov) * js::min(1, t * 30);
  if (share > 0) {
    const double tan_half = jsmath::tan(*state.lens_fov / 2), tan_side = tan_half * lens.aspect.value_or(16.0 / 9);
    const auto tip_of = [&](double dep) {
      const auto tip_for = [&](double s) { return dep - jsmath::atan((1 - 2 * s) * tan_half); };
      return js::max(tip_for(BONNET_LEAST), js::min(tip_for(share), jsmath::atan((2 * kHorizonMost - 1) * tan_half)));
    };
    const auto highest = [&](double tipped) {
      double slope = kInf;
      const double c = jsmath::cos(tipped), s = jsmath::sin(tipped);
      for (std::size_t i = 0; i + 3 < crest->size(); i += 4) {
        const double ahead = (*crest)[i] - along, below = up - (*crest)[i + 1];
        if (ahead < 0.05 || below > slope * ahead || off(i) > (ahead * c + below * s) * tan_side + 0.01) continue;
        slope = below / ahead;
      }
      return slope == kInf ? kInf : jsmath::atan(slope);
    };
    if (crest && highest(1.2) != kInf) {
      double lo = -1.2, hi = 1.2;
      for (int k = 0; k < 16; ++k) {
        const double mid = (lo + hi) / 2, dep = highest(mid);
        if (dep == kInf || tip_of(dep) >= mid) lo = mid;
        else hi = mid;
      }
      const double settled = highest(lo);
      tip = settled != kInf && tip_of(settled) <= hi ? js::max(lo, tip_of(settled)) : lo;
    } else if (pose.hood && pose.hood->nose_along && pose.hood->nose_up) {
      tip = tip_of(jsmath::atan2(up - *pose.hood->nose_up, js::max(0.3, *pose.hood->nose_along - along)));
    }
  }
  const double rx = jsmath::cos(pose.yaw), rz = -jsmath::sin(pose.yaw);
  const double sway = (seat ? 0.35 : 0.2) * roll;
  const double cp = jsmath::cos(pitch), sp = jsmath::sin(pitch);
  const double fore = along * cp + up * sp, lift = up * cp - along * sp;
  const Vec3 eye{pose.x + fx * fore + rx * (side + sway), lift, pose.z + fz * fore + rz * (side + sway)};
  const double ahead = 30;
  const Vec3 target{eye[0] + fx * ahead - rx * roll * 3, lift - jsmath::tan(tip + pitch) * ahead, eye[2] + fz * ahead - rz * roll * 3};
  return {eye, target, fov};
}

CarShot mirror_shot(const Vec3& eye, double yaw, double fov, double look, double drop) {
  const double bx = -jsmath::sin(yaw), bz = -jsmath::cos(yaw);
  return {eye, {eye[0] + bx * look, eye[1] - drop, eye[2] + bz * look}, fov};
}

std::vector<std::uint8_t> save_car_camera(const CarCameraState& s) {
  PlainWriter w;
  w.value(static_cast<std::uint8_t>(s.mode));
  w.value(static_cast<std::uint8_t>(s.yaw_lag ? 1 : 0));
  w.value(s.yaw_lag.value_or(0));
  w.value(s.dist);
  w.value(s.fov_now);
  w.value(static_cast<std::uint8_t>(s.lens_fov ? 1 : 0));
  w.value(s.lens_fov.value_or(0));
  return w.take();
}
CarCameraState load_car_camera(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  CarCameraState s;
  s.mode = static_cast<CarMode>(r.value<std::uint8_t>());
  const bool lag = r.value<std::uint8_t>() != 0;
  const auto yaw = r.value<double>();
  if (lag) s.yaw_lag = yaw;
  s.dist = r.value<double>();
  s.fov_now = r.value<double>();
  const bool lens = r.value<std::uint8_t>() != 0;
  const auto fov = r.value<double>();
  if (lens) s.lens_fov = fov;
  return s;
}

}  // namespace keel::camera
