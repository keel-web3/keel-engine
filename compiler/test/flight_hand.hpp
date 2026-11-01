// The flight step, written by hand from packages/flight/src/index.ts and packages/frames/src/index.ts, line for line,
// in the TS's own shape: a ship that changes in place. It's the second reference for flight.mol, so it reads no
// generated code, and the conversion sprint can take it over. gravity, ground and clearance are given, as in the TS.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>

namespace flight_hand {

constexpr double TICK = 120, DT = 1 / TICK, SECTOR = 16777216;
constexpr double SPEED_PER_METRE = 0.4, CRUISE_PER_METRE = SPEED_PER_METRE, CRUISE_TOP = 2.998e11, CRUISE_FLOOR = 150000;
constexpr double CRUISE_RESPONSE = 1.6, BRAKE_GAIN = 8, COMBAT_SPEED = 600, CRUISE_GAIN = 0.8, ASSIST_GAIN = 2.5, RATE_GAIN = 8;

struct V3 { double v[3] = {0, 0, 0}; double& operator[](int i) { return v[i]; } double operator[](int i) const { return v[i]; } };
struct Q { double x = 0, y = 0, z = 0, w = 1; };
struct Position { int32_t s[3] = {0, 0, 0}; double l[3] = {0, 0, 0}; };

struct Spec { double forward, reverse, lateral, vertical; V3 rate, spin; double groundSpeed, topSpeed, clearance; };
struct Stick { double pitch, yaw, roll, surge, sway, heave, throttle; bool assist, cruise; };

inline double roundJs(double x) { double r = std::floor(x); return x - r >= 0.5 ? r + 1 : r; }
inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline void normalised(Position& p) {
  for (int i = 0; i < 3; i += 1) {
    double n = roundJs(p.l[i] / SECTOR);
    if (n != 0) {
      p.s[i] = int32_t(uint32_t(p.s[i]) + uint32_t(int32_t(n)));
      p.l[i] = p.l[i] - n * SECTOR;
    }
  }
}
inline Position position(double x, double y, double z) { Position p; p.l[0] = x; p.l[1] = y; p.l[2] = z; normalised(p); return p; }
inline V3 offset(const Position& a, const Position& b) {
  V3 out;
  for (int i = 0; i < 3; i += 1) out[i] = double(int64_t(a.s[i]) - int64_t(b.s[i])) * SECTOR + (a.l[i] - b.l[i]);
  return out;
}
inline void shift(Position& p, V3 d) { for (int i = 0; i < 3; i += 1) p.l[i] = p.l[i] + d[i]; normalised(p); }

inline V3 rotate(Q q, V3 v) {
  double tx = 2 * (q.y * v[2] - q.z * v[1]), ty = 2 * (q.z * v[0] - q.x * v[2]), tz = 2 * (q.x * v[1] - q.y * v[0]);
  return V3{{v[0] + q.w * tx + (q.y * tz - q.z * ty), v[1] + q.w * ty + (q.z * tx - q.x * tz), v[2] + q.w * tz + (q.x * ty - q.y * tx)}};
}
inline V3 unrotate(Q q, V3 v) { return rotate(Q{-q.x, -q.y, -q.z, q.w}, v); }
inline Q integrateQuat(Q q, V3 w, double dt) {
  double h = 0.5 * dt;
  double nx = q.x + h * (w[0] * q.w + w[1] * q.z - w[2] * q.y);
  double ny = q.y + h * (w[1] * q.w + w[2] * q.x - w[0] * q.z);
  double nz = q.z + h * (w[2] * q.w + w[0] * q.y - w[1] * q.x);
  double ns = q.w + h * (-w[0] * q.x - w[1] * q.y - w[2] * q.z);
  double l = std::sqrt(nx * nx + ny * ny + nz * nz + ns * ns);
  if (l == 0 || l != l) l = 1;
  return Q{nx / l, ny / l, nz / l, ns / l};
}
inline void addScaled(V3& a, V3 b, double s) { a[0] += b[0] * s; a[1] += b[1] * s; a[2] += b[2] * s; }

struct View { Position at; Q attitude; V3 velocity; };

struct Ship {
  Spec spec;
  std::function<void(V3, V3&)> gravity;
  std::function<double(V3, V3&)> ground;
  std::function<double(V3)> clearance;
  double threshold, originSpeed;

  Position originAt; V3 originVelocity;
  V3 p, v;
  Q attitude, last;
  V3 spin, moved, place, up{{0, 1, 0}};
  double debt = 0, altitude = 0, limit = 0, impact = 0, cruiseSpeed = 0, cap = std::numeric_limits<double>::infinity();
  bool grounded = false, cruising = false;
  double thrustLeft = 1, turnLeft = 1;

  Position worldOf() const {
    Position out = originAt;
    for (int i = 0; i < 3; i += 1) out.l[i] = originAt.l[i] + p[i];
    normalised(out);
    return out;
  }
  V3 velocityOf() const { V3 out; for (int i = 0; i < 3; i += 1) out[i] = originVelocity[i] + v[i]; return out; }
  double speedLimit(double height) const {
    return clamp(height * SPEED_PER_METRE, spec.groundSpeed, spec.topSpeed);
  }
  static double cruiseLimit(double gap) { return clamp(gap * CRUISE_PER_METRE, 1000, CRUISE_TOP); }
  void look() {
    place = offset(worldOf(), Position{});
    altitude = ground(place, up);
    limit = cruising ? cruiseLimit(clearance(place)) : std::min(speedLimit(altitude), cap);
  }
  void follow() {
    bool far = std::max(std::max(std::fabs(p[0]), std::fabs(p[1])), std::fabs(p[2])) > threshold;
    bool fast = std::max(std::max(std::fabs(v[0]), std::fabs(v[1])), std::fabs(v[2])) > originSpeed;
    if (!far && !fast) return;
    if (far) { V3 d = p; shift(originAt, d); for (int i = 0; i < 3; i += 1) p[i] = p[i] - d[i]; }
    if (fast) { V3 d = v; for (int i = 0; i < 3; i += 1) { originVelocity[i] = originVelocity[i] + d[i]; v[i] = v[i] - d[i]; } }
  }
  void placeAt(const Position& at, V3 velocity, Q q) {
    p = offset(at, originAt);
    for (int i = 0; i < 3; i += 1) v[i] = velocity[i] - originVelocity[i];
    follow();
    attitude = q; last = q;
    spin = V3{}; moved = V3{};
    debt = 0; cruising = false;
    look();
  }
  void steer(const Stick& input) {
    for (int i = 0; i < 3; i += 1) {
      double raw = i == 0 ? input.pitch : i == 1 ? -input.yaw : -input.roll;
      double reach = spec.spin[i] * turnLeft;
      double accel = input.assist ? clamp((raw * spec.rate[i] - spin[i]) * RATE_GAIN, -reach, reach) : raw * reach;
      spin[i] = clamp(spin[i] + accel * DT, -spec.rate[i], spec.rate[i]);
    }
    last = attitude;
    attitude = integrateQuat(attitude, rotate(attitude, spin), DT);
  }
  void cruise(Stick& input) {
    if (limit <= CRUISE_FLOOR * CRUISE_PER_METRE) {
      cruising = false; input.cruise = false;
      V3 nose = rotate(attitude, V3{{0, 0, -1}});
      double speed = std::min(cruiseSpeed, spec.topSpeed);
      for (int i = 0; i < 3; i += 1) v[i] = nose[i] * speed - originVelocity[i];
      return;
    }
    double want = std::min(limit, std::max(0.0, input.throttle) * limit);
    cruiseSpeed += (want - cruiseSpeed) * std::min(1.0, CRUISE_RESPONSE * DT);
    if (cruiseSpeed > limit) cruiseSpeed = limit;
    V3 nose = rotate(attitude, V3{{0, 0, -1}});
    for (int i = 0; i < 3; i += 1) v[i] = nose[i] * cruiseSpeed - originVelocity[i];
  }
  void thrust(const Stick& input) {
    V3 grav;
    gravity(place, grav);
    V3 local = unrotate(attitude, velocityOf()), g = unrotate(attitude, grav), a;
    if (input.assist) {
      double speed = std::sqrt(dot(local, local));
      double reach = std::max(std::max(0.0, speed - COMBAT_SPEED) * CRUISE_GAIN, (speed - limit) * BRAKE_GAIN);
      auto axis = [&](double want, double have, double pull, double hi, double lo) { return clamp((want - have) * ASSIST_GAIN - pull, -std::max(lo, reach), std::max(hi, reach)); };
      a[0] = axis(input.sway * limit * 0.25, local[0], g[0], spec.lateral, spec.lateral);
      a[1] = axis(input.heave * limit * 0.25, local[1], g[1], spec.vertical, spec.vertical);
      a[2] = -axis(clamp(input.throttle + input.surge, -0.25, 1) * limit, -local[2], -g[2], spec.forward, spec.reverse);
    } else {
      double drive = input.surge < 0 ? input.surge : std::max(input.throttle, input.surge);
      a[0] = input.sway * spec.lateral;
      a[1] = input.heave * spec.vertical;
      a[2] = -drive * (drive > 0 ? spec.forward : spec.reverse);
    }
    a[0] *= thrustLeft; a[1] *= thrustLeft; a[2] *= thrustLeft;
    V3 world = rotate(attitude, a);
    for (int i = 0; i < 3; i += 1) v[i] = v[i] + (world[i] + grav[i]) * DT;
  }
  void land() {
    grounded = false;
    if (altitude >= spec.clearance) return;
    grounded = true;
    addScaled(p, up, spec.clearance - altitude);
    double closing = dot(velocityOf(), up);
    if (closing < 0) {
      impact = std::max(impact, -closing);
      addScaled(v, up, -closing);
    }
    altitude = spec.clearance;
  }
  // TRAVEL.md, rule 1. The compiled rule's `held_to`.
  void heldToTop() {
    V3 u = velocityOf();
    double top = cruising ? 2.998e11 : 20000, speed = std::sqrt(dot(u, u));
    if (speed > top) for (int i = 0; i < 3; i += 1) v[i] = u[i] * (top / speed) - originVelocity[i];
  }
  void tick(Stick input) {
    steer(input);
    if (cap != std::numeric_limits<double>::infinity()) input.cruise = false;
    if (input.cruise && !cruising) {
      if (!grounded && clearance(place) > CRUISE_FLOOR * 1.5) { cruising = true; V3 u = velocityOf(); cruiseSpeed = std::sqrt(dot(u, u)); look(); }
      else input.cruise = false;
    }
    if (cruising && !input.cruise) cruising = false;
    if (cruising) cruise(input); else thrust(input);
    heldToTop();
    Position before = worldOf();
    for (int i = 0; i < 3; i += 1) p[i] = p[i] + v[i] * DT;
    shift(originAt, V3{{originVelocity[0] * DT, originVelocity[1] * DT, originVelocity[2] * DT}});
    look();
    land();
    moved = offset(worldOf(), before);
    follow();
  }
  double takeImpact() { double i = impact; impact = 0; return i; }
  View view() const {
    double back = 1 - debt, a = debt;
    View out;
    out.at = worldOf();
    shift(out.at, V3{{-moved[0] * back, -moved[1] * back, -moved[2] * back}});
    double s = last.x * attitude.x + last.y * attitude.y + last.z * attitude.z + last.w * attitude.w < 0 ? -back : back;
    double x = last.x * s + attitude.x * a, y = last.y * s + attitude.y * a, z = last.z * s + attitude.z * a, w = last.w * s + attitude.w * a;
    double k = 1 / std::sqrt(x * x + y * y + z * z + w * w);
    out.attitude = Q{x * k, y * k, z * k, w * k};
    out.velocity = velocityOf();
    return out;
  }
};

}  // namespace flight_hand
