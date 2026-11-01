// keel/vehicle: stepVehicle on flat ground, a line for line port of vehicle.ts, tyre.ts, powertrain.ts, assist.ts and math.ts.
// Ground callbacks and a damaged car stay in JavaScript, so FLAT's constant height and grip are folded in below.
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "kp.hpp"

namespace {

namespace js = keel::js;
using V = std::array<double, 3>;
using Q = std::array<double, 4>;

constexpr double G = 9.81, TYRE_SLOPE = 2.4, ROLLING = 0.012, BURNOUT_WALK = 0.3, BURNOUT_SHIMMY = 0.06;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr int SUBSTEPS = 8, TABLE_N = 512, IO_DOUBLES = 4096, MAX_GEARS = 16, MAX_CORNERS = 256;
constexpr double SPAN = 8;

inline V add(const V& a, const V& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline V sub(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline V scale(const V& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline V norm(const V& a) {
  const double l = std::sqrt(dot(a, a));
  return l > 1e-12 ? scale(a, 1 / l) : V{0, 0, 0};
}
inline void add_scaled(V& a, const V& b, double s) { a[0] += b[0] * s; a[1] += b[1] * s; a[2] += b[2] * s; }
inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double sign(double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

V rotate(const Q& q, const V& v) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  const double tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
  return {v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx)};
}
inline V unrotate(const Q& q, const V& v) { return rotate({-q[0], -q[1], -q[2], q[3]}, v); }
Q integrate_quat(const Q& q, const V& w, double dt) {
  const double x = q[0], y = q[1], z = q[2], s = q[3], h = 0.5 * dt;
  const double nx = x + h * (w[0] * s + w[1] * z - w[2] * y);
  const double ny = y + h * (w[1] * s + w[2] * x - w[0] * z);
  const double nz = z + h * (w[2] * s + w[0] * y - w[1] * x);
  const double ns = s + h * (-w[0] * x - w[1] * y - w[2] * z);
  double l = std::sqrt(nx * nx + ny * ny + nz * nz + ns * ns);
  if (l == 0 || std::isnan(l)) l = 1;
  return {nx / l, ny / l, nz / l, ns / l};
}

// ---- tyre.ts
std::array<double, TABLE_N + 1> make_table() {
  std::array<double, TABLE_N + 1> t{};
  const double C = 1.6, B = keel::dtan(keel::kPi / (2 * C));
  for (int i = 0; i <= TABLE_N; i += 1) t[static_cast<std::size_t>(i)] = keel::dsin(C * keel::datan(B * ((static_cast<double>(i) / TABLE_N) * SPAN)));
  return t;
}
const std::array<double, TABLE_N + 1> TABLE = make_table();

double curve(double s) {
  const double a = std::fabs(s);
  if (a >= SPAN) return TABLE[TABLE_N];
  if (std::isnan(a)) return a;
  const double f = (a / SPAN) * TABLE_N, fi = std::floor(f), t = f - fi;
  const auto i = static_cast<std::size_t>(fi);
  return TABLE[i] + (TABLE[i + 1] - TABLE[i]) * t;
}
struct TyreForce { double fx, fy, slide; };
TyreForce tyre_force(double ratio, double angle, double load, double mu, double peakRatio, double peakAngle, double latScale, double floor) {
  if (load <= 0) return {0, 0, 0};
  const double sx = ratio / peakRatio, sy = angle / peakAngle;
  const double s = std::sqrt(sx * sx + sy * sy);
  if (s < 1e-9) return {0, 0, 0};
  const double c = curve(s), f = mu * load * (s > 1 && c < floor ? floor : c);
  return {(f * sx) / s, (-f * sy * latScale) / s, js::max(0, s - 1)};
}

// ---- spec.ts
struct Spec {
  double mass, width, height, length, comHeight, frontAxle, rearAxle, halfTrack, wheelRadius, wheelWidth, crushBelt;
  double springLength, springRate, damping, antiRoll, grip, rearGrip, peakAngle, peakRatio;
  double power, peakRpm, idleRpm, redline, reverse, finalDrive, drivetrain, diffLock, brakeBias, brakeTorque, abs, handbrakeTorque;
  double steerLock, steerRate, steerFade, loadSens, drag, downforce, gearCount, cornerCount;
  double gears[MAX_GEARS];
};
constexpr int SPEC_DOUBLES = sizeof(Spec) / sizeof(double);
enum { FWD = 0, RWD = 1, AWD = 2 };

struct Derived {
  V invI, inertia;
  std::array<V, 4> mounts;
  double wheelI, tanLock, staticLoad;
  std::vector<V> corners;
};
Derived derive(const Spec& s, const double* contacts) {
  Derived d;
  const double m = s.mass, w = s.width, h = s.height, l = s.length;
  d.inertia = {(m / 12) * (h * h + l * l), (m / 12) * (w * w + l * l), (m / 12) * (w * w + h * h)};
  const double hw = s.width / 2, hl = s.length / 2, lo = -s.comHeight + 0.12, hi = -s.comHeight + s.height;
  if (s.cornerCount >= 0) {
    for (int i = 0; i < static_cast<int>(s.cornerCount); i += 1) d.corners.push_back({contacts[i * 3], contacts[i * 3 + 1], contacts[i * 3 + 2]});
  } else {
    for (const double y : {lo, hi}) for (const double x : {-hw, hw}) for (const double z : {-hl, hl}) d.corners.push_back({x, y, z});
  }
  d.invI = {1 / d.inertia[0], 1 / d.inertia[1], 1 / d.inertia[2]};
  const double sag = (s.mass * G) / 4 / s.springRate, y = s.wheelRadius + s.springLength - sag - s.comHeight;
  d.mounts = {V{-s.halfTrack, y, s.frontAxle}, V{s.halfTrack, y, s.frontAxle}, V{-s.halfTrack, y, s.rearAxle}, V{s.halfTrack, y, s.rearAxle}};
  d.wheelI = 1.1 * (s.wheelRadius / 0.33) * (s.wheelRadius / 0.33);
  d.tanLock = keel::dtan(s.steerLock);
  d.staticLoad = (s.mass * G) / 4;
  return d;
}

// ---- assist.ts
struct Tuning { double kAlpha, kTurn, kp, kd, alphaMax, stickAngle, stickTau, muExtra, betaMax, kCounter, kDownforce, downforceCap, rearScale, latScale, floor, handbrakeSlip, boostAccel, rollArm; };
Tuning tuning_at(double arcade) {
  const double a = js::max(0, js::min(1, arcade));
  const auto c = [a](double sim, double nfs, double arc) { return a <= 0.7 ? sim + ((nfs - sim) * a) / 0.7 : nfs + ((arc - nfs) * (a - 0.7)) / 0.3; };
  return {c(0, 0.6, 0.45), c(1, 1, 1.05), c(0, 7, 10), c(0, 0.03, 0.04), c(0, 5, 8), c(0, 0.7, 0.8), c(0.1, 0.1, 0.06), c(0, 0.2, 0.35), c(9, 0.14, 0.1), c(0, 0.7, 0.9),
          c(0, 1e-4, 1.5e-4), c(1, 1.35, 1.5), c(1, 1.1, 1.15), c(1, 1.15, 1.25), c(0, 0.8, 0.9), c(-1, -0.35, -0.25), c(0, 3.5, 4.5), c(1, 0.45, 0.35)};
}
inline double grip_at_speed(const Tuning& t, double v) { return js::min(t.downforceCap, 1 + t.kDownforce * v * v); }
double lock_at(const Spec& spec, double speed, double arcade, const Tuning* t) {
  const double v = std::fabs(speed), plain = spec.steerLock / (1 + v / spec.steerFade);
  if (arcade <= 0) return plain;
  const double L = spec.frontAxle - spec.rearAxle, mu = spec.grip;
  const double aMax = mu * G * grip_at_speed(*t, v) * t->latScale;
  const double grip = js::min(spec.steerLock, (L * aMax) / js::max(1, v * v) + t->kAlpha * spec.peakAngle);
  const double k = js::min(1, arcade / 0.7);
  return plain + (js::min(plain, grip) - plain) * k;
}

// ---- the car
struct Wheel { double compression, spin, turned, load, contact, slide, spinSlip, sideSlip, strikeCooldown; };
struct Car {
  V p; Q q; V v; V w;
  double steer, upsideDown, tcCut, yawRate, gear, rpm, shifting, brakeReverse;  // brakeReverse: 0 unset, 1 false, 2 true
  Wheel wheels[4];
};
constexpr int CAR_DOUBLES = sizeof(Car) / sizeof(double);
struct Input { double throttle, brake, steer, handbrake, manual, shift, fullSteering, boost, traction, stability, hold, arcade; };
constexpr int INPUT_DOUBLES = sizeof(Input) / sizeof(double);
struct Contact { double corner; V at; V normal; double speed, slide, work; };

Contact contacts[MAX_CORNERS + 4];
int contact_count = 0;

void record_ground(int corner, const V& at, const V& normal, double speed, double slide, double work) {
  for (int i = 0; i < contact_count; i += 1) {
    Contact& old = contacts[i];
    if (old.corner != corner) continue;
    old.work += work;
    old.slide = js::max(old.slide, slide);
    if (speed > old.speed) { old.speed = speed; old.at = at; old.normal = normal; }
    return;
  }
  contacts[contact_count++] = {static_cast<double>(corner), at, normal, speed, slide, work};
}

inline void push(V& F, V& T, const V& p, const V& at, const V& f) {
  add_scaled(F, f, 1);
  const V t = cross(sub(at, p), f);
  add_scaled(T, t, 1);
}
inline double dcos_small(double a) { return 1 - (a * a) / 2 + (a * a * a * a) / 24; }
inline double dsin_small(double a) { return a - (a * a * a) / 6 + (a * a * a * a * a) / 120; }

// ---- powertrain.ts
constexpr double TAU = keel::kPi * 2;
double engine_torque(const Spec& s, double rpm) {
  const double r = js::max(s.idleRpm, js::min(s.redline, rpm));
  const double peakT = s.peakRpm * 0.7;
  const double shape = r < peakT ? 0.62 + 0.38 * ((r - s.idleRpm) / js::max(1, peakT - s.idleRpm)) : 1 - 0.3 * ((r - peakT) / js::max(1, s.redline - peakT));
  const double shapeAtPeak = 1 - 0.3 * ((s.peakRpm - peakT) / js::max(1, s.redline - peakT));
  const double tMax = s.power / ((s.peakRpm * TAU) / 60) / shapeAtPeak;
  return tMax * shape;
}
inline double gear_at(const Spec& s, double index) { return index >= 0 && index < s.gearCount ? s.gears[static_cast<int>(index)] : 1; }
double ratio_of(const Spec& s, double gear) {
  if (gear > 0) return gear_at(s, gear - 1) * s.finalDrive;
  if (gear < 0) return -s.reverse * s.finalDrive;
  return 0;
}
void step_gearbox(Car& p, const Spec& s, double wheelSpeed, double forward, double throttle, double brake, double dt, bool manual, double shift) {
  if (p.shifting > 0) p.shifting = js::max(0, p.shifting - dt);
  if (!manual && p.gear == 0) p.gear = 1;
  if (manual && shift != 0 && p.shifting <= 0) {
    const double next = js::max(-1, js::min(s.gearCount, p.gear + shift));
    const double roadRpm = std::fabs(forward / s.wheelRadius * ratio_of(s, next)) * 60 / TAU;
    if (next != p.gear && ((next > 0 && p.gear >= 0) || std::fabs(forward) < 1.5) && (next >= p.gear || roadRpm < s.redline * .98)) {
      p.gear = next; p.shifting = .16; p.brakeReverse = 1;
    }
  }
  if (p.gear > 0 && std::fabs(forward) < 0.6 && brake > 0.3 && throttle < 0.05 && shift == 0) {
    p.gear = -1; p.shifting = 0.2; p.brakeReverse = 2;
  } else if (p.gear < 0 && (!manual || p.brakeReverse == 2) && throttle > 0.05 && forward > -0.6) {
    p.gear = 1; p.shifting = 0.2; p.brakeReverse = 1;
  }
  const double ratio = ratio_of(s, p.gear);
  const double wheelRpm = std::fabs(wheelSpeed * ratio) * (60 / TAU);
  const double held = p.gear == 1 && throttle > 0.5 && brake > 0.5 ? 0.85 : 0.55;
  const double launch = s.idleRpm + (s.peakRpm * held - s.idleRpm) * js::min(1, js::max(throttle, brake * (p.gear < 0 ? 1 : 0)));
  p.rpm = js::max(s.idleRpm, js::min(s.redline * 1.02, js::max(wheelRpm, p.gear <= 1 ? launch : 0)));
  if (manual || p.gear <= 0 || p.shifting > 0) return;
  const double roadRpm = (std::fabs(forward / s.wheelRadius) * ratio * 60) / TAU;
  if (roadRpm > s.redline * 0.93 && p.gear < s.gearCount) { p.gear += 1; p.shifting = 0.16; }
  else if (p.gear > 1 && roadRpm < s.peakRpm * 0.5 && roadRpm * (gear_at(s, p.gear - 2) / gear_at(s, p.gear - 1)) < s.redline * 0.75) { p.gear -= 1; p.shifting = 0.12; }
}
double drive_torque(const Car& p, const Spec& s, double throttle) {
  if (p.shifting > 0 || p.gear == 0 || p.rpm >= s.redline) return 0;
  return engine_torque(s, p.rpm) * ratio_of(s, p.gear) * 0.88 * throttle;
}

void spin_free(Wheel& wheel, int k, double drive, double brake, double handbrake, const Spec& s, double wheelI, double h) {
  const double brakeT = brake * s.brakeTorque + (k >= 2 ? handbrake * s.handbrakeTorque : 0);
  double spin = wheel.spin + (drive / wheelI) * h;
  const double hold = (brakeT * h) / wheelI + 0.02 * std::fabs(spin) * h;
  spin = std::fabs(spin) <= hold ? 0 : spin - sign(spin) * hold;
  wheel.spin = spin;
  wheel.turned += spin * h;
}

void substep(Car& car, const Spec& s, const Derived& D, const Input& input, double shift, double h) {
  const V up = rotate(car.q, {0, 1, 0}), fwd = rotate(car.q, {0, 0, 1}), right = rotate(car.q, {1, 0, 0});
  const double forward = dot(car.v, fwd);
  const double A = clamp(input.arcade, 0, 1);
  Tuning tuning{};
  const Tuning* t = nullptr;
  if (A > 0) { tuning = tuning_at(A); t = &tuning; }
  const double lock = input.fullSteering != 0 && A == 0 ? s.steerLock : lock_at(s, forward, A, t);
  double wantSteer = clamp(input.steer, -1, 1) * lock;
  if (t && forward > 3 && input.handbrake < 0.1) {
    const double beta = dot(car.v, right) / js::max(forward, 3);
    wantSteer += clamp(t->kCounter * beta, -lock, lock) * (1 - js::max(0, clamp(input.steer, -1, 1) * sign(beta)));
  }
  car.steer += clamp(wantSteer - car.steer, -s.steerRate * h, s.steerRate * h);
  Wheel* W = car.wheels;
  const int kind = static_cast<int>(s.drivetrain);
  const int first = kind == RWD ? 2 : 0, last = kind == FWD ? 2 : 4;
  double meanSpin = 0;
  for (int k = first; k < last; k += 1) meanSpin += W[k].spin;
  meanSpin /= last - first;
  step_gearbox(car, s, meanSpin, forward, input.throttle, input.brake, h, input.manual != 0, shift);
  const bool rev = car.gear < 0 && (input.manual == 0 || car.brakeReverse == 2);
  const double throttle = clamp(rev ? input.brake : input.throttle, 0, 1);
  const bool against = car.shifting > 0 && (car.gear < 0 ? forward > 0 : car.gear > 0 && forward < 0);
  const double brake = input.hold != 0 ? 1 : clamp((rev ? input.throttle : input.brake) + (against ? (rev ? input.brake : input.throttle) : 0), 0, 1);
  const bool staged = input.hold != 0;
  const double held = staged ? brake : js::max(brake, clamp(input.handbrake, 0, 1));
  const bool lineLock = car.gear > 0 && throttle > 0.5 && held > 0.5 && std::fabs(forward) < 4 && (staged || kind != AWD);
  const double assist = lineLock || input.handbrake > 0.2 ? 0 : clamp(input.traction, 0, 1);
  double drive = drive_torque(car, s, throttle) * (t ? 1 : 1 + js::max(0, input.boost));
  car.tcCut = 0;
  if (assist > 0 && drive != 0) {
    const double mu = s.grip, dir = sign(drive), asked = std::fabs(drive);
    double holds = 0, spinning = 0;
    for (int k = first; k < last; k += 1) {
      const Wheel& w = W[k];
      const double side = curve(js::min(1, std::fabs(w.sideSlip)));
      holds += mu * w.load * s.wheelRadius * std::sqrt(js::max(0.0025, 1 - side * side)) * 0.92;
      spinning = js::max(spinning, dir * w.spinSlip - 0.8);
    }
    holds *= spinning > 0 ? clamp(1 - spinning * 1.5, 0.3, 1) : 1;
    const double capped = js::min(asked, holds + (1 - assist) * asked);
    car.tcCut = 1 - capped / asked;
    drive = dir * capped;
  }
  const double axleTorque = drive;
  std::array<double, 4> split = {0, 0, 1, 1};
  if (!(lineLock && kind != FWD)) {
    if (kind == AWD) split = {0.4, 0.4, 0.6, 0.6};
    else if (kind == FWD) split = {1, 1, 0, 0};
  }
  const double splitSum = 0 + split[0] + split[1] + split[2] + split[3];

  V F = {0, -s.mass * G, 0}, T = {0, 0, 0};
  double comp[4] = {0, 0, 0, 0};
  V at[4];
  bool contact[4];
  for (int k = 0; k < 4; k += 1) {
    const V mount = add(car.p, rotate(car.q, D.mounts[static_cast<std::size_t>(k)]));
    const double gy = 0;
    const double r = up[1] > 0.25 ? (mount[1] - gy - s.wheelRadius) / up[1] : kInf;
    const double c = s.springLength - r;
    contact[k] = c > 0;
    comp[k] = clamp(c, 0, s.springLength);
    at[k] = {mount[0] - up[0] * r, gy, mount[2] - up[2] * r};
  }
  for (int k = 0; k < 4; k += 1) {
    Wheel& wheel = W[k];
    wheel.strikeCooldown = js::max(0, wheel.strikeCooldown - h);
    const double rate = (comp[k] - wheel.compression) / h;
    wheel.compression = comp[k];
    wheel.contact = contact[k] ? 1 : 0;
    if (!contact[k]) {
      wheel.load = 0; wheel.slide = 0; wheel.spinSlip = 0; wheel.sideSlip = 0;
      spin_free(wheel, k, split[static_cast<std::size_t>(k)] * axleTorque / splitSum, brake, input.handbrake, s, D.wheelI, h);
      continue;
    }
    const int other = k ^ 1;
    const double arb = s.antiRoll * (comp[k] - comp[other]);
    const double damper = clamp(s.damping * rate, -2 * D.staticLoad, 2 * D.staticLoad);
    const double Fs = js::max(0, s.springRate * comp[k] + damper + arb);
    wheel.load = Fs;
    const V mount = add(car.p, rotate(car.q, D.mounts[static_cast<std::size_t>(k)]));
    push(F, T, car.p, mount, scale(up, Fs));
    const double steerK = k < 2 ? car.steer : 0;
    const double c = dcos_small(steerK), sn = dsin_small(steerK);
    const V wf = norm({fwd[0] * c + right[0] * sn, 0, fwd[2] * c + right[2] * sn});
    const V wl = {wf[2], 0, -wf[0]};
    const V& cp = at[k];
    const V vc = add(car.v, cross(car.w, sub(cp, car.p)));
    const double vLong = dot(vc, wf), vLat = dot(vc, wl);
    const double soft = js::max(std::fabs(vLong), 3);
    const double ratio = (wheel.spin * s.wheelRadius - vLong) / soft;
    const double angle = vLat / soft;
    const double sens = clamp(1 - s.loadSens * (Fs / D.staticLoad - 1), 0.55, 1.3);
    const double mu = s.grip * sens * (k >= 2 ? s.rearGrip * (t ? t->rearScale : 1) : 1) * (t ? grip_at_speed(*t, std::fabs(forward)) : 1), tyreGrip = mu * Fs;
    const TyreForce tyre = tyre_force(ratio, angle, Fs, mu, s.peakRatio, s.peakAngle, t ? t->latScale : 1, t ? t->floor : 0);
    wheel.slide = tyre.slide;
    wheel.spinSlip = ratio / s.peakRatio;
    wheel.sideSlip = angle / s.peakAngle;
    const V at2 = t ? add(cp, scale(up, dot(sub(car.p, cp), up) * (1 - t->rollArm))) : cp;
    push(F, T, car.p, at2, {wf[0] * tyre.fx + wl[0] * tyre.fy, 0, wf[2] * tyre.fx + wl[2] * tyre.fy});
    if (t && input.handbrake < 0.1 && std::fabs(forward) > 2 && std::fabs(angle) < t->stickAngle * s.peakAngle) {
      const double extra = clamp((-vLat * (s.mass / 4)) / t->stickTau, -t->muExtra * Fs, t->muExtra * Fs);
      push(F, T, car.p, at2, scale(wl, extra));
    }
    const double driveK = (split[static_cast<std::size_t>(k)] * axleTorque) / splitSum;
    const bool drivenK = kind == FWD ? k < 2 : k >= 2;
    const double full = (lineLock ? (drivenK ? 0 : held) : brake) * s.brakeTorque * (k < 2 ? s.brakeBias : 1 - s.brakeBias) * 2;
    const bool locking = s.abs != 0 && ratio * sign(vLong) < -s.peakRatio;
    const double pedal = locking ? js::min(full, std::fabs(tyre.fx) * s.wheelRadius * 0.7) : js::min(full, s.abs != 0 ? tyreGrip * s.wheelRadius * (k < 2 ? 0.85 : 0.55) : kInf);
    const double handbrake = k >= 2 && !(lineLock && drivenK) ? input.handbrake * s.handbrakeTorque * (t && ratio * sign(vLong) < t->handbrakeSlip ? 0.15 : 1) : 0;
    const double brakeT = pedal + handbrake;
    const double stiff = tyre.slide > 0 ? 0 : (mu * Fs * TYRE_SLOPE * s.wheelRadius * s.wheelRadius) / (s.peakRatio * soft);
    const double roll = ROLLING * Fs * s.wheelRadius * sign(wheel.spin);
    double spin = wheel.spin + ((driveK - tyre.fx * s.wheelRadius - roll) / D.wheelI) * h / (1 + (h * stiff) / D.wheelI);
    const double hold = (brakeT * h) / D.wheelI;
    spin = std::fabs(spin) <= hold ? 0 : spin - sign(spin) * hold;
    wheel.spin = spin;
    wheel.turned += spin * h;
  }
  for (int k = 0; k < 4; k += 2) {
    if (split[static_cast<std::size_t>(k)] == 0) continue;
    Wheel& l = W[k];
    Wheel& r = W[k + 1];
    const double pull = ((r.spin - l.spin) / 2) * s.diffLock;
    l.spin += pull;
    r.spin -= pull;
  }
  if (lineLock && !staged) {
    const bool front = kind == FWD;
    const int a = front ? 0 : 2;
    const double axle = front ? s.frontAxle : s.rearAxle;
    const double load = W[a].load + W[a + 1].load;
    const double shimmy = BURNOUT_SHIMMY * keel::dsin(W[a].turned * 0.021);
    const double side = (BURNOUT_WALK * clamp(input.steer, -1, 1) * (front ? 1 : -1) + shimmy) * s.grip * load * clamp(throttle, 0, 1);
    push(F, T, car.p, add(car.p, rotate(car.q, {0, -s.comHeight * 0.5, axle})), scale({right[0], 0, right[2]}, side));
  }
  const bool rolled = up[1] < 0.5;
  const V localDown = rolled ? unrotate(car.q, {0, -1, 0}) : V{0, 0, 0};
  const int cornerCount = static_cast<int>(D.corners.size());
  for (int cornerIndex = 0; cornerIndex < cornerCount + (rolled ? 4 : 0); cornerIndex += 1) {
    V corner;
    if (cornerIndex < cornerCount) {
      const V& p = D.corners[static_cast<std::size_t>(cornerIndex)];
      const double belt = s.crushBelt;
      corner = p[1] > belt ? V{p[0], belt + (p[1] - belt) * 1, p[2]} : p;
    } else {
      const int k = cornerIndex - cornerCount;
      const V& m = D.mounts[static_cast<std::size_t>(k)];
      const V c = {m[0], m[1] - (s.springLength - W[k].compression), m[2]};
      const V& down = localDown;
      const double radial = std::sqrt(down[1] * down[1] + down[2] * down[2]);
      corner = {c[0] + sign(down[0]) * s.wheelWidth / 2, c[1] + (radial > 1e-6 ? down[1] / radial * s.wheelRadius : 0), c[2] + (radial > 1e-6 ? down[2] / radial * s.wheelRadius : 0)};
    }
    const V pt = add(car.p, rotate(car.q, corner));
    const double pen = 0 - pt[1];
    if (pen <= 0) continue;
    const V vc = add(car.v, cross(car.w, sub(pt, car.p)));
    const double n = js::max(0, pen * s.mass * 60 - vc[1] * s.mass * 3);
    const double hv = std::sqrt(vc[0] * vc[0] + vc[2] * vc[2]);
    const double fr = hv > 1e-6 ? js::min(n * 0.6, (hv * s.mass) / (h * 8)) / hv : 0;
    record_ground(cornerIndex, pt, {0, 1, 0}, js::max(0, -vc[1]), hv, fr * hv * hv * h);
    push(F, T, car.p, pt, {-vc[0] * fr, n, -vc[2] * fr});
  }
  const double speed = std::sqrt(dot(car.v, car.v));
  if (speed > 1e-6) add_scaled(F, car.v, -s.drag * speed);
  add_scaled(F, up, -s.downforce * forward * forward);
  int contactsOn = 0;
  for (int k = 0; k < 4; k += 1) if (W[k].contact != 0) contactsOn += 1;
  if (t) {
    const double r = dot(car.w, up), v = std::fabs(forward);
    if (v > 3 && contactsOn > 0 && input.handbrake < 0.1) {
      const double L = s.frontAxle - s.rearAxle, aMax = s.grip * G * grip_at_speed(*t, v) * t->latScale;
      const double rDes = clamp(input.steer, -1, 1) * js::min((v * D.tanLock) / L, aMax / v) * t->kTurn * sign(forward);
      const double e = rDes - r;
      double acc = clamp(t->kp * e - (t->kd * (r - car.yawRate)) / h, -t->alphaMax, t->alphaMax);
      if (sign(e) == sign(rDes) && std::fabs(r) < std::fabs(rDes)) acc *= 1 - clamp(js::max(std::fabs(W[0].sideSlip), std::fabs(W[1].sideSlip)) - 1, 0, 1);
      const double beta = dot(car.v, right) / js::max(v, 3), over = (std::fabs(beta) - 0.5 * t->betaMax) / (0.5 * t->betaMax);
      if (acc * beta * sign(forward) < 0 && over > 0) acc *= 1 - clamp(over, 0, 1);
      if (std::fabs(beta) > t->betaMax) acc += 30 * (beta - sign(beta) * t->betaMax) * sign(forward);
      add_scaled(T, up, (acc / D.invI[1]) * (static_cast<double>(contactsOn) / 4));
    }
    car.yawRate = r;
    if (input.boost > 0 && contactsOn > 0) add_scaled(F, fwd, s.mass * t->boostAccel * (static_cast<double>(contactsOn) / 4));
  }
  const double esc = t ? 0 : clamp(input.stability, 0, 1) * (input.handbrake > 0.1 ? 0 : 1);
  if (esc > 0 && std::fabs(forward) > 5) {
    const double lateral = dot(car.v, right), bodySlip = std::fabs(lateral) / js::max(1, std::fabs(forward));
    const double leave = esc >= 1 ? kInf : 0.1 + (1 - esc) * 0.4;
    if (bodySlip < leave) {
      const double asked = (forward * car.steer) / js::max(1, s.frontAxle - s.rearAxle);
      const double yaw = dot(car.w, up);
      const double over = std::fabs(yaw) > std::fabs(asked) && sign(yaw) != -sign(asked) ? yaw - asked : 0;
      const double beta = lateral / js::max(1, std::fabs(forward)), slideBeyond = std::fabs(beta) > 0.08 ? beta - 0.08 * sign(beta) : 0;
      add_scaled(T, up, (-over * 4 + slideBeyond * 6 * sign(forward)) * esc * D.inertia[1] * (esc >= 1 ? 1 : 1 - bodySlip / leave));
    }
  }
  add_scaled(car.v, F, h / s.mass);
  const V tb = unrotate(car.q, T);
  const V ab = {tb[0] * D.invI[0], tb[1] * D.invI[1], tb[2] * D.invI[2]};
  add_scaled(car.w, rotate(car.q, ab), h);
  car.w = scale(car.w, 1 - 0.15 * h);
  add_scaled(car.p, car.v, h);
  car.q = integrate_quat(car.q, car.w, h);
  car.upsideDown = up[1] < 0.2 ? car.upsideDown + h : 0;
}

void step_vehicle(Car& car, const Spec& s, const Derived& D, const Input& input, double dt) {
  contact_count = 0;
  const double h = dt / SUBSTEPS;
  for (int i = 0; i < SUBSTEPS; i += 1) substep(car, s, D, input, i == 0 ? input.shift : 0, h);
}

// The one block the glue fills: spec, car, input, dt, then the corners. The result is the car, the contact count, the contacts.
alignas(8) double io[IO_DOUBLES];
constexpr int AT_CAR = SPEC_DOUBLES, AT_INPUT = AT_CAR + CAR_DOUBLES, AT_DT = AT_INPUT + INPUT_DOUBLES, AT_CORNERS = AT_DT + 1;
constexpr int AT_COUNT = AT_CORNERS + MAX_CORNERS * 3, AT_CONTACTS = AT_COUNT + 1;
static_assert(AT_CONTACTS + (MAX_CORNERS + 4) * static_cast<int>(sizeof(Contact) / sizeof(double)) <= IO_DOUBLES);

Spec held_spec;
Car held_car;
std::vector<double> held_corners;
double held_dt = 0;
int held_frames = 0;

}  // namespace

KP_EXPORT double* kp_vehicle_io() { return io; }
KP_EXPORT int kp_vehicle_layout(int which) {
  const int all[] = {SPEC_DOUBLES, CAR_DOUBLES, INPUT_DOUBLES, AT_CAR, AT_INPUT, AT_DT, AT_CORNERS, AT_COUNT, AT_CONTACTS, MAX_GEARS, MAX_CORNERS};
  return all[which];
}
KP_EXPORT void kp_vehicle_step() {
  const Spec& s = *reinterpret_cast<const Spec*>(io);
  Car& car = *reinterpret_cast<Car*>(io + AT_CAR);
  const Input& input = *reinterpret_cast<const Input*>(io + AT_INPUT);
  const Derived D = derive(s, io + AT_CORNERS);
  step_vehicle(car, s, D, input, io[AT_DT]);
  io[AT_COUNT] = contact_count;
  for (int i = 0; i < contact_count; i += 1) *reinterpret_cast<Contact*>(io + AT_CONTACTS + i * static_cast<int>(sizeof(Contact) / sizeof(double))) = contacts[i];
}

/** Takes the spec, the car and dt the glue left in io, as the start of each repeat. */
KP_EXPORT void kp_vehicle_prepare(int frames) {
  held_spec = *reinterpret_cast<const Spec*>(io);
  held_car = *reinterpret_cast<const Car*>(io + AT_CAR);
  held_corners.assign(io + AT_CORNERS, io + AT_CORNERS + MAX_CORNERS * 3);
  held_dt = io[AT_DT];
  held_frames = frames;
}
/** n drives of the workload's script. The wheel moves a hair each turn, or the compiler could lift the drive out. */
KP_EXPORT double kp_vehicle_repeat(int n) {
  const Derived D = derive(held_spec, held_corners.data());
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    Car car = held_car;
    for (int f = 0; f < held_frames; f += 1) {
      Input in{};
      in.throttle = 1; in.traction = 1; in.stability = 0.5; in.arcade = 0.6;
      in.steer = (f % 20) / 20.0 - 0.5 + i * 1e-12;
      step_vehicle(car, held_spec, D, in, held_dt);
    }
    sum += car.p[0] + car.p[2];
  }
  return sum;
}
