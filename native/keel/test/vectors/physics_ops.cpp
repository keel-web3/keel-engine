// The ops behind packages/physics: vectors/tools/physics-ops.ts, op for op.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/frame.hpp"
#include "keel/json.hpp"
#include "keel/physics.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
constexpr double kPi = 3.141592653589793;

std::string sha_doubles(const std::vector<double>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))));
}
Vec3 vec(const Value& v) { return {v[0].as_number(), v[1].as_number(), v[2].as_number()}; }
Solid solid_of(const Value& v) {
  Solid b;
  b.c = vec(v["c"]);
  b.h = vec(v["h"]);
  if (const Value* x = v.find("yaw")) b.yaw = x->as_number();
  if (const Value* x = v.find("kind")) b.wedge = x->is_string() && x->as_string() == "wedge";
  if (const Value* x = v.find("lo")) b.lo = x->as_number();
  return b;
}
Tuning tuning_of(const Value& v) {
  Tuning t;
  const auto set = [&](const char* name, double& to) { if (const Value* x = v.find(name)) to = x->as_number(); };
  set("radius", t.radius);
  set("gravity", t.gravity);
  set("runSpeed", t.run_speed);
  set("jump", t.jump);
  set("wallMin", t.wall_min);
  set("railSnap", t.rail_snap);
  set("skimMin", t.skim_min);
  return t;
}

BodyInput course_pilot(const BodyState& body, int i) {
  const double x = body.pos[0], z = body.pos[2];
  const bool ground = body.mode == BodyMode::ground, air = body.mode == BodyMode::air, wall = body.mode == BodyMode::wall;
  std::array<double, 2> move{0, 1};
  bool jump = false;
  if (z > 11 && z < 15) move = {-0.55, 1};
  if (z > 13.2 && z < 14 && ground) jump = true;
  if (wall && body.wall_time > 0.5 && x < 0) jump = true;
  if (wall && body.wall_time > 0.55 && x > 0) jump = true;
  if (z > 15 && z < 33 && air) {
    const double v = body.vel[0];
    move = {(v > 0 ? 1 : v < 0 ? -1 : v) * 0.8, 1};
  }
  if (z > 36 && z < 40 && ground) {
    move = {-x * 0.6, 1};
    jump = z > 39.2;
  }
  if (z > 40 && z < 58 && air) move = {-x * 0.6, 1};
  if (z > 66.5 && z < 68 && ground) jump = true;
  if (z > 72 && z < 73 && ground) jump = true;
  if (z > 77 && z < 78 && ground) jump = true;
  if (z > 86) move = {0, 0};
  return {move, jump, !(i % 97 < 6)};
}

struct Wander {
  std::uint32_t st;
  double a = 0;
  int hold = 0;
  explicit Wander(std::uint32_t seed) : st(seed) { a = r() * kPi * 2; }
  double r() {
    st = st * 1664525u + 1013904223u;
    return st / 4294967296.0;
  }
  BodyInput next() {
    a += (r() - 0.5) * 0.35;
    const bool jump = r() < 0.02;
    if (jump) hold = static_cast<int>(std::floor(r() * 40));
    hold = std::max(0, hold - 1);
    const bool still = r() < 0.05;
    BodyInput in;
    if (!still) in.move = {dsin(a), dcos(a)};
    in.jump = jump;
    in.hold = hold > 0;
    return in;
  }
};

Tokens run(const Tokens& in, bool saved) {
  const Value w = json::parse(s_of(in.at(0)));
  auto world = std::make_shared<CharacterWorld>();
  for (const Value& v : w["boxes"].as_array()) world->boxes.push_back(solid_of(v));
  if (const Value* x = w.find("wedges")) for (const Value& v : x->as_array()) world->wedges.push_back(solid_of(v));
  if (const Value* x = w.find("rails")) {
    for (const Value& r : x->as_array()) {
      Rail rail;
      for (const Value& p : r.as_array()) rail.push_back(vec(p));
      world->rails.push_back(std::move(rail));
    }
  }
  if (const Value* x = w.find("waterY")) world->water_y = x->as_number();
  Character body(world, vec(w["spawn"]), tuning_of(json::parse(s_of(in.at(4)))));
  const std::string drive = s_of(in.at(1));
  Wander walk(static_cast<std::uint32_t>(u(in.at(2))));
  const double DT = 1.0 / 120;
  Sha256 h;
  const auto bytes = [](const auto& a) { return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double)); };
  const int steps = static_cast<int>(u(in.at(3)));
  for (int i = 0; i < steps; ++i) {
    BodyInput input;
    if (drive == "course") input = course_pilot(body.state, i);
    else if (drive == "wander") input = walk.next();
    else input.move = {0, i < 300 ? 1.0 : 0.0};
    body.step(DT, input);
    const BodyState& b = body.state;
    const std::array<double, 7> buf{b.pos[0], b.pos[1], b.pos[2], b.vel[0], b.vel[1], b.vel[2], b.facing};
    h.update(bytes(buf)).update(name_of(b.mode));
    for (const BodyEvent& e : b.events) {
      h.update(name_of(e.type)).update(bytes(e.at));
      const std::array<double, 4> p{e.speed, e.dir[0], e.dir[1], e.dir[2]};
      h.update(bytes(p));
    }
    // Saved mid-run and put back: the rest of the run must not see it.
    if (saved && i % 37 == 0) body.state = load_body(save_body(body.state));
  }
  const BodyState& b = body.state;
  const auto or9 = [](const std::optional<Vec3>& v) { return v.value_or(Vec3{9, 9, 9}); };
  std::vector<double> state{b.pos[0], b.pos[1], b.pos[2], b.vel[0], b.vel[1], b.vel[2], b.facing, b.time, b.wall_time, b.rail_dir, b.coyote, b.buffer, b.sinking, b.checkpoint[0], b.checkpoint[1], b.checkpoint[2]};
  for (const Vec3& v : {or9(b.wall), or9(b.wall_face), or9(b.slope)}) state.insert(state.end(), v.begin(), v.end());
  state.push_back(b.rail);
  return {s(to_hex(h.finish())), s(name_of(b.mode)), sha_doubles(state)};
}

double c(double r) { return (r - 0.5) * 8; }
Vec3 point(Draw& r) { const auto v = take<3>(r); return {c(v[0]), c(v[1]), c(v[2])}; }
Solid solid_drawn(Draw& r, bool wedge) {
  Solid b;
  b.c = point(r);
  const auto v = take<3>(r);
  b.h = {0.1 + v[0] * 3, 0.1 + v[1] * 3, 0.1 + v[2] * 3};
  if (r() >= 0.2) b.yaw = (r() - 0.5) * 7;
  if (r() >= 0.4) b.lo = r() * 1.2 - 0.1;
  b.wedge = wedge;
  return b;
}
template <class At>
Tokens sweep(const Tokens& in, At at) {
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
  std::vector<double> out;
  for (unsigned long long i = 0; i < u(in.at(1)); ++i) at(r, out);
  return {sha_doubles(out)};
}
void add(std::vector<double>& o, const Vec3& v) { o.insert(o.end(), v.begin(), v.end()); }

}  // namespace

void add_physics_ops(Table& t) {
  t["physics.run"] = [](const Tokens& in) { return run(in, false); };
  t["physics.saved"] = [](const Tokens& in) { return run(in, true); };
  t["physics.box"] = [](const Tokens& in) {
    return sweep(in, [](Draw& r, std::vector<double>& o) {
      const Vec3 p = point(r);
      const Hit x = box_distance(p, solid_drawn(r, false));
      o.push_back(x.d);
      add(o, x.n);
    });
  };
  t["physics.wedge"] = [](const Tokens& in) {
    return sweep(in, [](Draw& r, std::vector<double>& o) {
      const Vec3 p = point(r);
      const Solid w = solid_drawn(r, true);
      const Hit x = wedge_distance(p, w), y = solid_distance(p, w);
      o.push_back(x.d);
      add(o, x.n);
      o.push_back(y.d);
      for (const auto& e : wedge_section(w)) o.insert(o.end(), e.begin(), e.end());
      o.push_back(slope_of(w));
    });
  };
  t["physics.rail"] = [](const Tokens& in) {
    return sweep(in, [](Draw& r, std::vector<double>& o) {
      const Vec3 p = point(r);
      Rail rail(static_cast<std::size_t>(std::floor(r() * 7)));
      for (Vec3& q : rail) q = point(r);
      if (const auto x = nearest_on_rail(p, rail)) {
        o.push_back(x->d);
        o.push_back(x->i);
        o.push_back(x->t);
        add(o, x->q);
        add(o, x->tan);
        o.push_back(x->seg_len);
      } else {
        o.push_back(-1);
      }
    });
  };
  t["physics.frame"] = [](const Tokens& in) {
    return sweep(in, [](Draw& r, std::vector<double>& o) {
      const Vec3 a = point(r), b = point(r);
      const auto v = take<3>(r);
      const double yaw = (v[0] - 0.5) * 20, f = v[1] * 2 - 1, st = v[2] * 2 - 1;
      const CameraBasis basis = camera_basis(a, b);
      const auto [x, z] = move_from_view(yaw, f, st);
      o.push_back(wrap_angle(yaw));
      add(o, front_of(yaw));
      add(o, right_of(yaw));
      o.push_back(yaw_of(a));
      o.push_back(yaw_to(a, b));
      add(o, local_to_world(a, yaw, b));
      add(o, world_to_local(a, yaw, b));
      add(o, basis.forward);
      add(o, basis.right);
      add(o, basis.up);
      o.push_back(x);
      o.push_back(z);
    });
  };
}

}  // namespace keel::vectors
