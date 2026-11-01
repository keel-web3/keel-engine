// packages/camera/src/camera.ts, in its order.
#include "keel/camera.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"

namespace keel::camera {
namespace {


constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.141592653589793;

double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scale(const Vec3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double len(const Vec3& a) { return dhypot(a[0], a[1], a[2]); }
Vec3 lerp3(const Vec3& a, const Vec3& b, double k) { return {a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k}; }
double smoothstep(double k) { return k * k * (3 - 2 * k); }
double ease(double rate, double dt) { return 1 - jsmath::exp(-rate * dt); }
Vec3 along(const Vec3& a, const Vec3& b, double t) {
  const Vec3 d = sub(b, a);
  const double l = len(d);
  return l < 1e-9 ? a : add(a, scale(d, t / l));
}
// `v || 1`: 0 and NaN are 1.
double or_one(double v) { return v == 0 || std::isnan(v) ? 1 : v; }

struct Arm {
  std::optional<double>& arm;
  double& vel;
};
double arm_to(Arm rig, double hit, double dt, double rate) {
  if (!rig.arm || hit <= *rig.arm) {
    rig.arm = hit;
    rig.vel = 0;
    return hit;
  }
  rig.vel += (rate * rate * (hit - *rig.arm) - 2 * rate * rig.vel) * dt;
  rig.arm = js::min(hit, *rig.arm + js::max(0, rig.vel) * dt);
  return *rig.arm;
}

Vec3 core_of(const Subject& s, double radius) { return {s.pos[0], s.pos[1] + js::max(s.height.value_or(1.1) * 0.5, radius + SKIN), s.pos[2]}; }
Vec3 safe_point(const CameraWorld& world, const Subject& s, const Vec3& p, double radius) {
  const Vec3 core = core_of(s, radius);
  const double t = sphere_cast(world, core, p, radius);
  return along(core, p, t >= len(sub(p, core)) - 1e-9 ? t : js::max(0, t - SKIN));
}
Vec3 vel_of(const Subject& s) { return s.vel.value_or(Vec3{0, 0, 0}); }
double heading_of(const Subject& s) {
  if (s.yaw) return *s.yaw;
  const Vec3 v = vel_of(s);
  return dhypot(v[0], v[2]) > 1e-6 ? yaw_of(*s.vel) : 0;
}
std::array<double, 2> look_of(const LookInput& input) { return input.look.value_or(std::array<double, 2>{0, 0}); }

Vec3 spline(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, double t) {
  const double t2 = t * t, t3 = t2 * t;
  Vec3 out{};
  for (int i = 0; i < 3; ++i) out[i] = 0.5 * (2 * p1[i] + (p2[i] - p0[i]) * t + (2 * p0[i] - 5 * p1[i] + 4 * p2[i] - p3[i]) * t2 + (3 * p1[i] - p0[i] - 3 * p2[i] + p3[i]) * t3);
  return out;
}

}  // namespace

std::optional<std::uint32_t> rig_part(std::string_view name) {
  for (std::uint32_t i = 0; i < RIG_PARTS.size(); ++i)
    if (RIG_PARTS[i] == name) return i;
  return std::nullopt;
}

Vec3 dir_of(double yaw, double pitch) { return {jsmath::sin(yaw) * jsmath::cos(pitch), jsmath::sin(pitch), jsmath::cos(yaw) * jsmath::cos(pitch)}; }
double fov_for_target(double w, double h, double base) { return base * clamp(jsmath::pow(js::min(w, h) / 128, 0.3), 0.6, 1); }
double fill_for_target(double w, double h) { return 0.72 + 0.14 * clamp((128 - js::min(w, h)) / 96, 0, 1); }

double clearance(const CameraWorld& world, const Vec3& p) {
  double d = kInf;
  for (const Solid& b : world.boxes) {
    const double q = solid_distance(p, b).d;
    if (q < d) d = q;
  }
  for (const Solid& b : world.wedges) {
    const double q = solid_distance(p, b).d;
    if (q < d) d = q;
  }
  if (world.floor_y) d = js::min(d, p[1] - *world.floor_y);
  if (world.distance) d = js::min(d, world.distance(p));
  return d;
}

double sphere_cast(const CameraWorld& world, const Vec3& from, const Vec3& to, double radius) {
  const Vec3 d = sub(to, from);
  const double L = len(d);
  if (L < 1e-9) return 0;
  double t = 0;
  for (int i = 0; i < 160; ++i) {
    const double c = clearance(world, add(from, scale(d, t / L))) - radius;
    if (c < 1e-3) return t;
    t += c;
    if (t >= L) return L;
  }
  return t;  // (grazing along a face: as far as it has proven clear)
}

Vec3 normal_at(const CameraWorld& world, const Vec3& p) {
  double best = kInf;
  Vec3 n{0, 1, 0};
  for (const auto& list : {world.boxes, world.wedges})
    for (const Solid& b : list) {
      const Hit q = solid_distance(p, b);
      if (q.d < best) {
        best = q.d;
        n = q.n;
      }
    }
  if (world.floor_y && p[1] - *world.floor_y < best) {
    best = p[1] - *world.floor_y;
    n = {0, 1, 0};
  }
  if (world.distance && world.distance(p) < best) {
    const double e = 1e-3;
    Vec3 g{};
    for (int i = 0; i < 3; ++i) {
      Vec3 a = p, b = p;
      a[i] += e;
      b[i] -= e;
      g[i] = world.distance(a) - world.distance(b);
    }
    n = scale(g, 1 / or_one(len(g)));
  }
  return n;
}

ArmPath arm_path(const CameraWorld& world, const Vec3& from, const Vec3& to, double radius) {
  const double L = len(sub(to, from));
  const double t = sphere_cast(world, from, to, radius);
  const Vec3 hit = along(from, to, t);
  if (t >= L - 1e-9) return {{from, hit}, t};
  const Vec3 n = normal_at(world, hit);
  const Vec3 rest = sub(to, hit);
  const double into = dot(rest, n);
  if (std::fabs(n[1]) < 0.7 || into >= 0) return {{from, hit}, t};
  const Vec3 off = add(hit, scale(n, SKIN));
  if (clearance(world, off) < radius) return {{from, hit}, t};
  const Vec3 slide_to = add(off, sub(rest, scale(n, into)));
  const double t2 = sphere_cast(world, off, slide_to, radius);
  return {{from, hit, off, along(off, slide_to, t2)}, t + SKIN + t2};
}

Vec3 along_path(std::span<const Vec3> points, double s) {
  double left = s;
  for (std::size_t i = 0; i + 1 < points.size(); ++i) {
    const double l = len(sub(points[i + 1], points[i]));
    if (left <= l || i + 2 == points.size()) return along(points[i], points[i + 1], js::min(left, l));
    left -= l;
  }
  return points[0];
}

// ---- orbit

OrbitRig::OrbitRig(const OrbitOptions& o) : Rig("orbit", false), opt(o), pitch(o.pitch) {}
void OrbitRig::enter(const CameraLike& cam, const Subject& s, bool fresh) {
  yaw = fresh ? heading_of(s) : cam.yaw;
  pitch = fresh ? opt.pitch : clamp(cam.pitch, opt.min_pitch, opt.max_pitch);
  pivot.reset();
  arm.reset();
  idle = 0;
}
RigView OrbitRig::step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) {
  const auto look = look_of(input);
  yaw = wrap_angle(yaw + look[0]);
  pitch = clamp(pitch + look[1], opt.min_pitch, opt.max_pitch);
  const Vec3 v = vel_of(s);
  const double hv = dhypot(v[0], v[2]);
  idle = std::fabs(look[0]) + std::fabs(look[1]) > 1e-6 ? 0 : idle + dt;
  if (opt.recenter > 0 && idle > opt.recenter && hv > 2) yaw = wrap_angle(yaw + wrap_angle(heading_of(s) - yaw) * ease(opt.recenter_rate, dt));
  const Vec3 r = right_of(yaw);
  const double h = s.height.value_or(1.1);
  const double k = cam ? jsmath::tan(cam->base_fov / 2) / jsmath::tan(1.15 / 2) : 1;
  const Vec3 want{s.pos[0] + r[0] * opt.shoulder, s.pos[1] + h * 0.5 + (h * 0.5 + opt.above) * k, s.pos[2] + r[2] * opt.shoulder};
  if (!pivot) pivot = want;
  else {
    const double kx = ease(opt.follow, dt), ky = ease(opt.follow_y, dt);
    pivot = Vec3{(*pivot)[0] + (want[0] - (*pivot)[0]) * kx, (*pivot)[1] + (want[1] - (*pivot)[1]) * ky, (*pivot)[2] + (want[2] - (*pivot)[2]) * kx};
  }
  const Vec3 p = safe_point(world, s, *pivot, opt.radius);
  const Vec3 f = dir_of(yaw, pitch);
  const ArmPath path = arm_path(world, p, sub(p, scale(f, opt.distance)), opt.radius);
  const double a = arm_to({arm, arm_vel}, path.reach, dt, opt.recover);
  const Vec3 eye = along_path(path.points, a);
  return {eye, add(p, scale(f, opt.distance - a)), std::nullopt};
}
RigState OrbitRig::save() const { return OrbitState{yaw, pitch, pivot, arm, arm_vel, idle}; }
void OrbitRig::load(const RigState& st) {
  const auto& s = std::get<OrbitState>(st);
  yaw = s.yaw;
  pitch = s.pitch;
  pivot = s.pivot;
  arm = s.arm;
  arm_vel = s.arm_vel;
  idle = s.idle;
}

// ---- chase

ChaseRig::ChaseRig(const ChaseOptions& o) : Rig("chase", false), opt(o) {}
void ChaseRig::enter(const CameraLike& cam, const Subject& s, bool fresh) {
  yaw = fresh ? heading_of(s) : cam.yaw;
  side = {0, 0};
  arm.reset();
  eye = fresh ? std::nullopt : std::optional<Vec3>(cam.eye);
  look = fresh ? std::nullopt : std::optional<Vec3>(cam.target);
}
RigView ChaseRig::step(double dt, const Subject& s, const CameraWorld& world, const LookInput&, const CameraLike*) {
  const Vec3 vel = vel_of(s);
  const double hv = dhypot(vel[0], vel[2]);
  const bool blocked = arm && *arm < 0.5 * reach;
  const double turn = (opt.turn + hv * opt.turn_by_speed) * (blocked ? opt.unblock : 1);
  if (hv > 1) yaw = wrap_angle(yaw + wrap_angle(heading_of(s) - yaw) * ease(turn, dt));
  const bool on_wall = s.mode == "wall" && s.wall;
  const std::array<double, 2> wall = on_wall ? std::array<double, 2>{(*s.wall)[0] * opt.swing, (*s.wall)[2] * opt.swing} : std::array<double, 2>{0, 0};
  const double ks = ease(opt.swing_rate, dt);
  side = {side[0] + (wall[0] - side[0]) * ks, side[1] + (wall[1] - side[1]) * ks};
  const Vec3 f = front_of(yaw);
  const Vec3 want_eye{s.pos[0] - f[0] * opt.distance + side[0], s.pos[1] + opt.height + opt.distance * opt.rise, s.pos[2] - f[2] * opt.distance + side[1]};
  const Vec3 want_look{s.pos[0] + f[0] * opt.look_ahead + vel[0] * opt.lead, s.pos[1] + opt.look_height, s.pos[2] + f[2] * opt.look_ahead + vel[2] * opt.lead};
  const Vec3 e = eye ? lerp3(*eye, want_eye, ease(opt.eye_rate * (blocked ? opt.unblock : 1), dt)) : want_eye;
  const Vec3 l = look ? lerp3(*look, want_look, ease(opt.look_rate, dt)) : want_look;
  eye = e;
  look = l;
  const Vec3 pivot = safe_point(world, s, Vec3{s.pos[0], s.pos[1] + s.height.value_or(1.1) + opt.above, s.pos[2]}, opt.radius);
  const ArmPath path = arm_path(world, pivot, e, opt.radius);
  const double a = arm_to({arm, arm_vel}, path.reach, dt, opt.recover);
  reach = len(sub(e, pivot));
  return {along_path(path.points, a), l, std::nullopt};
}
RigState ChaseRig::save() const { return ChaseState{yaw, side, eye, look, arm, arm_vel, reach}; }
void ChaseRig::load(const RigState& st) {
  const auto& s = std::get<ChaseState>(st);
  yaw = s.yaw;
  side = s.side;
  eye = s.eye;
  look = s.look;
  arm = s.arm;
  arm_vel = s.arm_vel;
  reach = s.reach;
}

// ---- first

FirstRig::FirstRig(const FirstOptions& o) : Rig("first", true), opt(o) {}
void FirstRig::enter(const CameraLike& cam, const Subject& s, bool fresh) {
  yaw = fresh ? heading_of(s) : cam.yaw;
  pitch = fresh ? 0 : clamp(cam.pitch, opt.min_pitch, opt.max_pitch);
}
RigView FirstRig::step(double, const Subject& s, const CameraWorld&, const LookInput& input, const CameraLike*) {
  const auto look = look_of(input);
  yaw = wrap_angle(yaw + look[0]);
  pitch = clamp(pitch + look[1], opt.min_pitch, opt.max_pitch);
  const Vec3 eye{s.pos[0], s.pos[1] + s.height.value_or(1.1) * opt.eye_height, s.pos[2]};
  return {eye, add(eye, dir_of(yaw, pitch)), std::nullopt};
}
RigState FirstRig::save() const { return FirstState{yaw, pitch}; }
void FirstRig::load(const RigState& st) {
  yaw = std::get<FirstState>(st).yaw;
  pitch = std::get<FirstState>(st).pitch;
}

// ---- frame

Bounds6 bounds_of(const Subject& s) {
  if (s.bounds) return *s.bounds;
  const double r = s.radius.value_or(0.3), h = s.height.value_or(1.1);
  return {s.pos[0] - r, s.pos[1], s.pos[2] - r, s.pos[0] + r, s.pos[1] + h, s.pos[2] + r};
}

FrameViewResult frame_view(const Subject& s, const FrameViewOptions& o) {
  const double fy = std::holds_alternative<std::monostate>(o.front) ? heading_of(s) : std::holds_alternative<Vec3>(o.front) ? yaw_of(std::get<Vec3>(o.front)) : std::get<double>(o.front);
  const double a = fy + o.turn;
  const Vec3 out{jsmath::sin(a) * jsmath::cos(o.elevation), jsmath::sin(o.elevation), jsmath::cos(a) * jsmath::cos(o.elevation)};
  const Vec3 fwd = scale(out, -1);
  const CameraBasis basis = camera_basis({0, 0, 0}, fwd);
  const Vec3& right = basis.right;
  const Vec3& up = basis.up;
  const auto [x0, y0, z0, x1, y1, z1] = bounds_of(s);
  std::array<Vec3, 8> corners;
  int c = 0;
  for (const double x : {x0, x1})
    for (const double y : {y0, y1})
      for (const double z : {z0, z1}) corners[c++] = {x, y, z};
  const double ty = jsmath::tan(o.fov / 2) * o.fill;
  const double tx = ty * o.aspect;
  Vec3 target{(x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2};
  double D = o.near;
  for (int pass = 0; pass < 3; ++pass) {
    D = o.near;
    for (const Vec3& p : corners) {
      const Vec3 rel = sub(p, target);
      const double z = dot(rel, fwd);
      D = js::max(js::max(D, std::fabs(dot(rel, right)) / tx - z), std::fabs(dot(rel, up)) / ty - z, o.near - z);
    }
    if (pass == 2) break;
    double lx = kInf, hx = -kInf, ly = kInf, hy = -kInf;
    for (const Vec3& p : corners) {
      const Vec3 rel = sub(p, target);
      const double z = D + dot(rel, fwd);
      const double sx = dot(rel, right) / z;
      const double sy = dot(rel, up) / z;
      lx = js::min(lx, sx);
      hx = js::max(hx, sx);
      ly = js::min(ly, sy);
      hy = js::max(hy, sy);
    }
    target = add(target, add(scale(right, ((lx + hx) / 2) * D), scale(up, ((ly + hy) / 2) * D)));
  }
  return {add(target, scale(out, D)), target, D, a + kPi};
}

FrameRig::FrameRig(const FrameOptions& o) : Rig("frame", false), opt(o), turn(o.turn) {}
void FrameRig::enter(const CameraLike&, const Subject&, bool) {
  turn = opt.turn;
  eye.reset();
  target.reset();
}
RigView FrameRig::step(double dt, const Subject& s, const CameraWorld& world, const LookInput& input, const CameraLike* cam) {
  if (!cam) throw std::invalid_argument("The frame rig steps inside a camera (it reads the target size).");
  turn += opt.spin * dt + (input.look ? (*input.look)[0] : 0);
  const bool pixels = opt.pixels && *opt.pixels != 0 && !std::isnan(*opt.pixels);
  const double fill = pixels ? clamp(*opt.pixels / cam->height, 0.1, 0.95) : opt.fill ? *opt.fill : fill_for_target(cam->width, cam->height);
  FrameViewOptions fv;
  fv.front = opt.front;
  fv.turn = turn;
  fv.elevation = opt.elevation;
  fv.fov = cam->base_fov;
  fv.aspect = cam->aspect;
  fv.fill = fill;
  const FrameViewResult v = frame_view(s, fv);
  const double k = opt.rate > 0 && eye ? ease(opt.rate, dt) : 1;
  const Vec3 e = eye ? lerp3(*eye, v.eye, k) : v.eye;
  const Vec3 t = target ? lerp3(*target, v.target, k) : v.target;
  eye = e;
  target = t;
  if (!opt.collide || !(!world.boxes.empty() || !world.wedges.empty())) return {e, t, std::nullopt};
  const Vec3 from = safe_point(world, s, t, opt.radius);
  return {along_path(arm_path(world, from, e, opt.radius).points, kInf), t, std::nullopt};
}
RigState FrameRig::save() const { return FrameState{turn, eye, target}; }
void FrameRig::load(const RigState& st) {
  const auto& s = std::get<FrameState>(st);
  turn = s.turn;
  eye = s.eye;
  target = s.target;
}

// ---- rail

RailRig::RailRig(RailOptions o) : Rig(o.name, false), opt(std::move(o)) {}
void RailRig::enter(const CameraLike&, const Subject&, bool) { t = 0; }
RigView RailRig::at(double when, const Subject* s) const {
  const auto& keys = opt.keys;
  if (keys.empty()) throw std::invalid_argument("rail: no keys");
  const auto aim = [&](const RailKey& k) -> Vec3 { return k.target ? *k.target : s ? Vec3{s->pos[0], s->pos[1] + s->height.value_or(1.1) * 0.6, s->pos[2]} : Vec3{0, 0, 0}; };
  if (keys.size() == 1) return {keys[0].eye, aim(keys[0]), keys[0].fov};
  const auto n = static_cast<double>(keys.size());
  const double first = keys[0].at, last = keys.back().at;
  const double period = opt.period ? *opt.period : last - first + (last - first) / (n - 1);
  double tt = first + when;
  if (opt.loop) tt = first + std::fmod(std::fmod(when, period) + period, period);
  else tt = clamp(tt, first, last);
  long long i = static_cast<long long>(keys.size()) - 1;
  while (i > 0 && keys[static_cast<std::size_t>(i)].at > tt) i -= 1;
  const auto size = static_cast<long long>(keys.size());
  const auto next = [&](long long j) -> const RailKey& {
    return keys[static_cast<std::size_t>(opt.loop ? ((j % size) + size) % size : j < 0 ? 0 : j > size - 1 ? size - 1 : j)];
  };
  const RailKey& here = keys[static_cast<std::size_t>(i)];
  const double end = i == size - 1 ? (opt.loop ? first + period : last) : keys[static_cast<std::size_t>(i + 1)].at;
  const double u = end > here.at ? clamp((tt - here.at) / (end - here.at), 0, 1) : 0;
  const RailKey& k0 = next(i - 1);
  const RailKey& k1 = next(i);
  const RailKey& k2 = next(i + 1);
  const RailKey& k3 = next(i + 2);
  const std::optional<double> fov = k1.fov && k2.fov ? std::optional<double>(*k1.fov + (*k2.fov - *k1.fov) * u) : k1.fov;
  return {spline(k0.eye, k1.eye, k2.eye, k3.eye, u), spline(aim(k0), aim(k1), aim(k2), aim(k3), u), fov};
}
RigView RailRig::step(double dt, const Subject& s, const CameraWorld&, const LookInput&, const CameraLike*) {
  t += dt * opt.speed;
  if (!opt.keys.empty()) return at(t, &s);
  return {{0, 2, -4}, {0, 1, 0}, std::nullopt};
}
RigState RailRig::save() const { return RailState{t}; }
void RailRig::load(const RigState& st) { t = std::get<RailState>(st).t; }

std::shared_ptr<RailRig> fixed_rig(const FixedOptions& o) {
  RailOptions r = o.rest;
  if (!o.keys_given) {
    r.keys.clear();
    if (o.eye) r.keys.push_back({0, *o.eye, o.target, o.fov});
  }
  return std::make_shared<RailRig>(std::move(r));
}

Subject subject_of(const BodyState& body, double height, double radius) {
  Subject s;
  s.pos = body.pos;
  s.yaw = body.facing;
  s.vel = body.vel;
  s.height = height;
  s.radius = radius;
  s.mode = std::string(name_of(body.mode));
  if (body.mode == BodyMode::wall) s.wall = body.wall;
  return s;
}

// ---- the camera

Camera::Camera(CameraOptions o) : mode(o.mode), width(o.width), height(o.height), near_subject(kInf), opt_(std::move(o)) {
  rigs_ = {{"orbit", std::make_shared<OrbitRig>(opt_.orbit)},
           {"chase", std::make_shared<ChaseRig>(opt_.chase)},
           {"first", std::make_shared<FirstRig>(opt_.first)},
           {"frame", std::make_shared<FrameRig>(opt_.frame)},
           {"rail", std::make_shared<RailRig>(opt_.rail)},
           {"fixed", fixed_rig(opt_.fixed)}};
  for (const auto& added : opt_.rigs) {
    const auto it = std::find_if(rigs_.begin(), rigs_.end(), [&](const auto& r) { return r.first == added.first; });
    if (it == rigs_.end()) rigs_.push_back(added);
    else it->second = added.second;
  }
  fov = opt_.fov ? *opt_.fov : fov_for_target(width, height);
}

double Camera::base_fov() const { return opt_.fov ? *opt_.fov : fov_for_target(width, height); }
Rig& Camera::rig_of(std::string_view name) const {
  for (const auto& [n, r] : rigs_)
    if (n == name) return *r;
  throw std::invalid_argument("no camera mode \"" + std::string(name) + "\"");
}
OrbitRig& Camera::orbit() const { return dynamic_cast<OrbitRig&>(rig_of("orbit")); }
ChaseRig& Camera::chase() const { return dynamic_cast<ChaseRig&>(rig_of("chase")); }
FrameRig& Camera::frame() const { return dynamic_cast<FrameRig&>(rig_of("frame")); }
CameraLike Camera::like() const { return {eye, target, yaw, pitch, width, height, aspect(), base_fov()}; }

bool Camera::hides_subject() const { return (rig_of(mode).hides_subject() && (!blending_ || blending_->t > blending_->dur * 0.5)) || near_subject < opt_.hide_within; }
void Camera::set_target(double w, double h) {
  width = w;
  height = h;
}
void Camera::set_mode(std::string_view name, std::optional<double> blend) {
  rig_of(name);
  if (name == mode) return;
  const double b = blend.value_or(opt_.blend);
  if (b > 0 && !fresh_) blending_ = Blend{View{eye, target, fov}, 0, b};
  else blending_.reset();
  mode = std::string(name);
  entering_ = true;
}

void Camera::step(double dt, const Subject& subject, const CameraWorld& world, const LookInput& input) {
  time += dt;
  Rig& rig = rig_of(mode);
  if (entering_) {
    const CameraLike now = like();
    rig.enter(now, subject, fresh_);
    entering_ = false;
    fresh_ = false;
  }
  const CameraLike now = like();
  const RigView out = rig.step(dt, subject, world, input, &now);
  double f = out.fov ? *out.fov : base_fov();
  if (opt_.fov_kick != 0 && !std::isnan(opt_.fov_kick)) {
    const Vec3 v = vel_of(subject);
    const double hv = dhypot(v[0], v[2]);
    const auto [s0, s1] = opt_.kick_speeds;
    kick_ += (clamp((hv - s0) / (s1 - s0), 0, 1) - kick_) * ease(4, dt);
    f *= 1 + opt_.fov_kick * kick_;
  }
  Vec3 e = out.eye, t = out.target;
  if (blending_) {
    blending_->t += dt;
    const double k = smoothstep(clamp(blending_->t / blending_->dur, 0, 1));
    e = lerp3(blending_->from.eye, e, k);
    t = lerp3(blending_->from.target, t, k);
    f = blending_->from.fov + (f - blending_->from.fov) * k;
    if (blending_->t >= blending_->dur) blending_.reset();
  }
  eye = e;
  target = t;
  fov = f;
  const double r = subject.radius.value_or(0.3);
  const double ay = clamp(e[1], subject.pos[1] + r, subject.pos[1] + js::max(r, subject.height.value_or(1.1) - r));
  near_subject = len(sub(e, Vec3{subject.pos[0], ay, subject.pos[2]})) - r;
  const Vec3 d = sub(t, e);
  const double fl = or_one(len(d));
  if (dhypot(d[0], d[2]) > 1e-9) yaw = yaw_of(d);
  pitch = jsmath::asin(clamp(d[1] / fl, -1, 1));
  trauma = js::max(0, trauma - opt_.shake.decay * dt);
  nod_vel += (-180 * nod - 13.4 * nod_vel) * dt;
  nod += nod_vel * dt;
}

void Camera::shake(double amount) { trauma = clamp(trauma + amount, 0, 1); }
void Camera::thud(double amount) { nod_vel -= amount * 24.5; }

View Camera::view() const {
  const Vec3 d = sub(target, eye);
  const double L = or_one(len(d));
  const double t = time;
  const double s = trauma * trauma * opt_.shake.max;
  const double jy = s * (0.6 * jsmath::sin(t * 37.1 + 1.3) + 0.4 * jsmath::sin(t * 61.7));
  const double jp = s * (0.6 * jsmath::sin(t * 43.3 + 0.7) + 0.4 * jsmath::sin(t * 71.9 + 2.1)) + nod;
  if (jy == 0 && jp == 0) return {eye, target, fov};
  return {eye, add(eye, scale(dir_of(yaw + jy, clamp(pitch + jp, -1.55, 1.55)), L)), fov};
}
std::pair<double, double> Camera::move(double forward, double strafe) const { return move_from_view(yaw, forward, strafe); }

CameraState Camera::save() const {
  CameraState st;
  st.eye = eye;
  st.target = target;
  st.fov = fov;
  st.yaw = yaw;
  st.pitch = pitch;
  st.mode = mode;
  st.width = width;
  st.height = height;
  st.time = time;
  st.trauma = trauma;
  st.nod = nod;
  st.nod_vel = nod_vel;
  if (std::isfinite(near_subject)) st.near_subject = near_subject;
  st.entering = entering_;
  st.fresh = fresh_;
  st.blending = blending_;
  st.kick = kick_;
  for (const auto& r : rigs_) {
    RigState rig = r.second->save();
    if (!std::holds_alternative<std::monostate>(rig)) st.rigs.emplace_back(r.first, std::move(rig));
  }
  return st;
}

void Camera::load(const CameraState& st) {
  rig_of(st.mode);
  eye = st.eye;
  target = st.target;
  fov = st.fov;
  yaw = st.yaw;
  pitch = st.pitch;
  mode = st.mode;
  width = st.width;
  height = st.height;
  time = st.time;
  trauma = st.trauma;
  nod = st.nod;
  nod_vel = st.nod_vel;
  near_subject = st.near_subject.value_or(kInf);
  entering_ = st.entering;
  fresh_ = st.fresh;
  blending_ = st.blending;
  kick_ = st.kick;
  for (const auto& s : st.rigs)
    for (const auto& r : rigs_)
      if (r.first == s.first) r.second->load(s.second);
}

// ---- bytes

namespace {

void put(PlainWriter& w, const std::optional<double>& v) {
  w.value(static_cast<std::uint8_t>(v ? 1 : 0));
  w.value(v.value_or(0));
}
void put(PlainWriter& w, const std::optional<Vec3>& v) {
  w.value(static_cast<std::uint8_t>(v ? 1 : 0));
  w.value(v.value_or(Vec3{0, 0, 0}));
}
std::optional<double> get_num(PlainReader& r) {
  const bool has = r.value<std::uint8_t>() != 0;
  const auto v = r.value<double>();
  return has ? std::optional<double>(v) : std::nullopt;
}
std::optional<Vec3> get_vec(PlainReader& r) {
  const bool has = r.value<std::uint8_t>() != 0;
  const auto v = r.value<Vec3>();
  return has ? std::optional<Vec3>(v) : std::nullopt;
}

}  // namespace

std::vector<std::uint8_t> save_camera(const CameraState& s) {
  PlainWriter w;
  w.value(s.eye);
  w.value(s.target);
  for (const double v : {s.fov, s.yaw, s.pitch}) w.value(v);
  w.text(s.mode);
  for (const double v : {s.width, s.height, s.time, s.trauma, s.nod, s.nod_vel}) w.value(v);
  put(w, s.near_subject);
  w.value(static_cast<std::uint8_t>(s.entering));
  w.value(static_cast<std::uint8_t>(s.fresh));
  w.value(static_cast<std::uint8_t>(s.blending ? 1 : 0));
  if (s.blending) {
    w.value(s.blending->from.eye);
    w.value(s.blending->from.target);
    w.value(s.blending->from.fov);
    w.value(s.blending->t);
    w.value(s.blending->dur);
  }
  w.value(s.kick);
  w.value(static_cast<std::uint64_t>(s.rigs.size()));
  for (const auto& [name, rig] : s.rigs) {
    w.text(name);
    w.value(static_cast<std::uint8_t>(rig.index()));
    if (const auto* o = std::get_if<OrbitState>(&rig)) {
      w.value(o->yaw);
      w.value(o->pitch);
      put(w, o->pivot);
      put(w, o->arm);
      w.value(o->arm_vel);
      w.value(o->idle);
    } else if (const auto* c = std::get_if<ChaseState>(&rig)) {
      w.value(c->yaw);
      w.value(c->side);
      put(w, c->eye);
      put(w, c->look);
      put(w, c->arm);
      w.value(c->arm_vel);
      w.value(c->reach);
    } else if (const auto* f = std::get_if<FirstState>(&rig)) {
      w.value(f->yaw);
      w.value(f->pitch);
    } else if (const auto* m = std::get_if<FrameState>(&rig)) {
      w.value(m->turn);
      put(w, m->eye);
      put(w, m->target);
    } else if (const auto* t = std::get_if<RailState>(&rig)) {
      w.value(t->t);
    } else if (const auto* b = std::get_if<std::vector<std::uint8_t>>(&rig)) {
      w.array(*b);
    }
  }
  return w.take();
}

CameraState load_camera(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  CameraState s;
  s.eye = r.value<Vec3>();
  s.target = r.value<Vec3>();
  s.fov = r.value<double>();
  s.yaw = r.value<double>();
  s.pitch = r.value<double>();
  s.mode = r.text();
  s.width = r.value<double>();
  s.height = r.value<double>();
  s.time = r.value<double>();
  s.trauma = r.value<double>();
  s.nod = r.value<double>();
  s.nod_vel = r.value<double>();
  s.near_subject = get_num(r);
  s.entering = r.value<std::uint8_t>() != 0;
  s.fresh = r.value<std::uint8_t>() != 0;
  if (r.value<std::uint8_t>() != 0) {
    Blend b;
    b.from.eye = r.value<Vec3>();
    b.from.target = r.value<Vec3>();
    b.from.fov = r.value<double>();
    b.t = r.value<double>();
    b.dur = r.value<double>();
    s.blending = b;
  }
  s.kick = r.value<double>();
  const auto n = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < n; ++i) {
    std::string name = r.text();
    const auto kind = r.value<std::uint8_t>();
    RigState rig;
    if (kind == 1) {
      OrbitState o;
      o.yaw = r.value<double>();
      o.pitch = r.value<double>();
      o.pivot = get_vec(r);
      o.arm = get_num(r);
      o.arm_vel = r.value<double>();
      o.idle = r.value<double>();
      rig = o;
    } else if (kind == 2) {
      ChaseState c;
      c.yaw = r.value<double>();
      c.side = r.value<std::array<double, 2>>();
      c.eye = get_vec(r);
      c.look = get_vec(r);
      c.arm = get_num(r);
      c.arm_vel = r.value<double>();
      c.reach = r.value<double>();
      rig = c;
    } else if (kind == 3) {
      FirstState f;
      f.yaw = r.value<double>();
      f.pitch = r.value<double>();
      rig = f;
    } else if (kind == 4) {
      FrameState m;
      m.turn = r.value<double>();
      m.eye = get_vec(r);
      m.target = get_vec(r);
      rig = m;
    } else if (kind == 5) {
      rig = RailState{r.value<double>()};
    } else if (kind == 6) {
      rig = r.array<std::uint8_t>();
    }
    s.rigs.emplace_back(std::move(name), std::move(rig));
  }
  return s;
}

}  // namespace keel::camera
