// keel/driver: mistakeAt and drive, a line for line port of mind.ts and driver.ts. road's point_at comes from its library; lockAt and tuningAt are vehicle's, ported here.
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/road.hpp"
#include "kp.hpp"

namespace {

namespace js = keel::js;
constexpr double STRETCH = 25, G = 9.81;

inline double js_sign(double v) { return v > 0 ? 1 : v < 0 ? -1 : v; }

// ---- mind.ts
inline std::uint32_t mix32(std::uint32_t a, std::uint32_t b) {
  std::uint32_t h = (a ^ (b * 0x9e3779b1u)) * 0x85ebca6bu;
  h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
  return h;
}
inline std::uint32_t to_int32(double v) {
  if (!std::isfinite(v)) return 0;
  return static_cast<std::uint32_t>(static_cast<std::int64_t>(std::fmod(std::trunc(v), 18446744073709551616.0)));
}
inline double roll2(std::uint32_t seed, double a, std::uint32_t b) { return mix32(mix32(seed, to_int32(a)), b) / 4294967296.0; }

struct Skills { double cornering, braking, weaving, control, aggression, nerve; };
struct Mistake { int kind = -1; double size = 0, side = 0; };
enum { OVERCOOK, LATE_BRAKE, LIFT, TWITCH, DIVE };

Mistake mistake_at(std::uint32_t seed, double n, const Skills& sk, double bend, double speed, double pressure, double rate, const double* scale, double bigger) {
  const double nerves = 1 + pressure * 2 * (1 - sk.nerve);
  const double corner = bend > 1.0 / 220 ? js::min(1, bend * 60) : 0;
  const double odds[5] = {
      corner * 0.15 * (1 - sk.cornering) * (0.6 + sk.aggression * 0.8),
      corner * 0.12 * (1 - sk.braking),
      corner * 0.08 * (1 - sk.control),
      speed > 25 ? 0.03 * (1 - sk.control) : 0,
      pressure > 0 || corner > 0 ? 0.06 * sk.aggression * (1 - sk.weaving) : 0,
  };
  const double u = roll2(seed, n, 1);
  double acc = 0;
  for (int k = 0; k < 5; k += 1) {
    acc += odds[k] * nerves * rate * (scale ? scale[k] : 1);
    if (u < acc) return {k, js::min(1.5, (0.35 + roll2(seed, n, 2) * 0.65) * bigger), roll2(seed, n, 3) < 0.5 ? -1.0 : 1.0};
  }
  return {};
}

// ---- assist.ts
struct Tuning { double kAlpha, kDownforce, downforceCap, latScale; };
Tuning tuning_at(double arcade) {
  const double a = js::max(0, js::min(1, arcade));
  const auto c = [a](double sim, double nfs, double arc) { return a <= 0.7 ? sim + ((nfs - sim) * a) / 0.7 : nfs + ((arc - nfs) * (a - 0.7)) / 0.3; };
  return {c(0, 0.6, 0.45), c(0, 1e-4, 1.5e-4), c(1, 1.35, 1.5), c(1, 1.15, 1.25)};
}
inline double grip_at_speed(const Tuning& t, double v) { return js::min(t.downforceCap, 1 + t.kDownforce * v * v); }
struct Spec { double frontAxle, rearAxle, grip, steerLock, steerFade, peakAngle; };
double lock_at(const Spec& spec, double speed, double arcade) {
  const double v = std::fabs(speed), plain = spec.steerLock / (1 + v / spec.steerFade);
  if (arcade <= 0) return plain;
  const Tuning t = tuning_at(arcade);
  const double L = spec.frontAxle - spec.rearAxle, aMax = spec.grip * G * grip_at_speed(t, v) * t.latScale;
  const double grip = js::min(spec.steerLock, (L * aMax) / js::max(1, v * v) + t.kAlpha * spec.peakAngle);
  const double k = js::min(1, arcade / 0.7);
  return plain + (js::min(plain, grip) - plain) * k;
}

// ---- driver.ts
/** Everything drive reads, as doubles in this order. */
struct Args {
  double x, z, yaw, speed, yawRate;
  Spec spec;
  double s, skill, line, look, half, surface, cruise, arcade;
  double hasMind, seed, rate, hasScale, size;
  Skills skills;
  double scale[5];
  double trafficCount;
};
constexpr int ARGS_DOUBLES = sizeof(Args) / sizeof(double), MAX_TRAFFIC = 256;
struct Pedals { double throttle, brake, steer; };

Pedals drive(const Args& a, const keel::Path& route, const double* traffic) {
  const Spec& spec = a.spec;
  const double v = js::max(0, a.speed), half = a.half, s = a.s;
  const bool mind = a.hasMind != 0;
  const Skills* sk = mind ? &a.skills : nullptr;
  const int count = static_cast<int>(a.trafficCount);
  const double weave = sk ? 10 + sk->weaving * 12 : 14, dodge = sk ? 2.6 + sk->weaving * 1.2 : 3.2;
  double pressure = 0;
  for (int i = 0; i < count; i += 1) {
    const double gap = traffic[i * 2];
    if (gap < 0 && gap > -12) pressure = js::max(pressure, 1 + gap / 12);
  }
  const auto bend_of = [&](double n) { return std::fabs(keel::point_at(route, (n + 0.5) * STRETCH).curve); };
  const std::uint32_t seed = static_cast<std::uint32_t>(a.seed);
  const auto slip = [&](double n) { return mind ? mistake_at(seed, n, a.skills, bend_of(n), v, pressure, a.rate, a.hasScale != 0 ? a.scale : nullptr, a.size) : Mistake{}; };
  const double here = std::floor(s / STRETCH);
  const Mistake now = slip(here);
  const keel::PathPoint ahead = keel::point_at(route, s + 10 + v * 0.5);
  const double aheadSign = js_sign(ahead.curve);
  double offset = a.line * half + aheadSign * half * 0.6 * js::min(1, std::fabs(ahead.curve) * 32);
  const bool holds = sk ? sk->aggression > 0.7 && sk->weaving < 0.5 : false;
  for (int i = 0; i < count; i += 1) {
    const double gap = traffic[i * 2], d = traffic[i * 2 + 1];
    if (!(gap > 0 && gap < weave && std::fabs(d - offset) < 2.6)) continue;
    if (now.kind == DIVE) offset = d + ((aheadSign != 0 && !std::isnan(aheadSign) ? aheadSign : 1)) * 1.2;
    else if (!holds) offset = d + (d > 0 ? -dodge : dodge);
  }
  offset = js::max(-half * 0.8, js::min(half * 0.8, offset));
  const double reach = (6 + v * 0.42 + js::max(0, v - 22) * 0.6) * a.look;
  const keel::PathPoint target = keel::point_at(route, s + reach, offset);
  const double alpha = keel::wrap_road_angle(keel::datan2(target.x - a.x, target.z - a.z) - a.yaw);
  const double wheelbase = spec.frontAxle - spec.rearAxle;
  const double kappa = (2 * keel::dsin(alpha)) / js::max(4, reach);
  const double angle = keel::datan2(wheelbase * kappa, 1) + (sk ? 0.03 + sk->control * 0.06 : 0.06) * (v * kappa - a.yawRate);
  const double arcade = a.arcade, lock = lock_at(spec, v, arcade);
  double steer = js::max(-1, js::min(1, angle / lock));
  if (now.kind == TWITCH) steer += now.side * 0.35 * now.size * keel::dsin(keel::kPi * ((s - here * STRETCH) / STRETCH));
  double surface = a.surface;
  if (arcade > 0) { const Tuning t = tuning_at(arcade); surface = a.surface * (grip_at_speed(t, v) * t.latScale); }
  const double lateral = spec.grip * 9.81 * a.skill * (sk ? 0.9 + sk->cornering * 0.2 : 1) * (0.84 - js::min(0.14, js::max(0, v - 25) * 0.006)) * surface;
  const double decel = spec.grip * 9.81 * (sk ? 0.5 + sk->braking * 0.2 : 0.6) * surface;
  double allow = a.cruise;
  for (int k = 0; k <= 30; k += 1) {
    const double ds = k * 5;
    const double c = std::fabs(keel::point_at(route, s + ds).curve);
    const Mistake m = mind ? slip(std::floor((s + ds) / STRETCH)) : Mistake{};
    const double lat = m.kind == OVERCOOK ? lateral * (1 + 0.8 * m.size) : lateral;
    const double dec = m.kind == LATE_BRAKE ? decel * (1 - 0.6 * js::min(1, m.size)) : decel;
    const double vc = c > 1e-4 ? std::sqrt(lat / c) : 200;
    allow = js::min(allow, std::sqrt(vc * vc + 2 * dec * ds));
  }
  double throttle = js::max(0, js::min(1, (allow - v) * 0.6));
  double brake = js::max(0, js::min(1, (v - allow - 0.5) * 0.35));
  if (now.kind == LIFT) {
    const double f = (s - here * STRETCH) / STRETCH;
    if (f < 0.5) { throttle = 0; brake = 0; } else throttle = 1;
  }
  if (sk && sk->aggression > 0.6) {
    for (int i = 0; i < count; i += 1) {
      const double gap = traffic[i * 2], d = traffic[i * 2 + 1];
      if (gap > 0 && gap < 8 && std::fabs(d - offset) < 1.8) brake *= 0.5;
    }
  }
  const double heading = keel::point_at(route, s).yaw, off = keel::wrap_road_angle(heading - a.yaw);
  if (std::fabs(off) > 2.2) { steer = js_sign(off); throttle = 0.5; brake = 0; }
  return {throttle, brake, steer};
}

alignas(8) double io[ARGS_DOUBLES + MAX_TRAFFIC * 2 + 8];
std::unordered_map<int, keel::Path> routes;
int next_route = 1;

Args held_args;
std::vector<double> held_traffic;
int held_route = 0;

}  // namespace

/** Copies a route in, once. x, z, yaw and curve are `length` doubles each, one after another. */
KP_EXPORT int kp_route_add(const double* data, int length, int closed) {
  keel::Path p;
  p.length = length;
  p.closed = closed != 0;
  const auto n = static_cast<std::size_t>(length);
  p.x.assign(data, data + n);
  p.z.assign(data + n, data + 2 * n);
  p.yaw.assign(data + 2 * n, data + 3 * n);
  p.curve.assign(data + 3 * n, data + 4 * n);
  const int id = next_route++;
  routes.emplace(id, std::move(p));
  return id;
}
KP_EXPORT void kp_route_free(int id) { routes.erase(id); }

KP_EXPORT double* kp_drive_io() { return io; }
KP_EXPORT int kp_drive_args() { return ARGS_DOUBLES; }
KP_EXPORT int kp_drive_traffic() { return MAX_TRAFFIC; }
KP_EXPORT void kp_drive(int route) {
  const Pedals p = drive(*reinterpret_cast<const Args*>(io), routes.at(route), io + ARGS_DOUBLES);
  io[0] = p.throttle; io[1] = p.brake; io[2] = p.steer;
}
/** Holds the arguments the glue just left in io; call before kp_drive overwrites them. */
KP_EXPORT void kp_drive_prepare(int route) {
  held_args = *reinterpret_cast<const Args*>(io);
  held_traffic.assign(io + ARGS_DOUBLES, io + ARGS_DOUBLES + static_cast<int>(held_args.trafficCount) * 2);
  held_route = route;
}
KP_EXPORT double kp_drive_repeat(int n) {
  const keel::Path& route = routes.at(held_route);
  Args a = held_args;
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    // (A little further along each turn.)
    a.s = held_args.s + (i % 1024) * 0.01;
    const Pedals p = drive(a, route, held_traffic.data());
    sum += p.throttle + p.steer;
  }
  return sum;
}

/** io: cornering, braking, weaving, control, aggression, nerve, then the five scales. Leaves kind, size, side in io; kind is -1 for none. */
KP_EXPORT void kp_mistake_at(std::uint32_t seed, double n, double bend, double speed, double pressure, double rate, int hasScale, double bigger) {
  const Mistake m = mistake_at(seed, n, *reinterpret_cast<const Skills*>(io), bend, speed, pressure, rate, hasScale ? io + 6 : nullptr, bigger);
  io[0] = m.kind; io[1] = m.size; io[2] = m.side;
}
Skills held_skills;
double held_bend = 0, held_speed = 0;
KP_EXPORT void kp_mistake_prepare(double bend, double speed) { held_skills = *reinterpret_cast<const Skills*>(io); held_bend = bend; held_speed = speed; }
KP_EXPORT double kp_mistake_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += mistake_at(9, i, held_skills, held_bend, held_speed, 0.5, 1, nullptr, 1).kind;
  return sum;
}
