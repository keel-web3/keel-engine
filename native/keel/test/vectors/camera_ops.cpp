// The ops behind packages/camera: vectors/tools/camera-ops.ts, op for op. camera.run reloads through JSON text mid-run and camera.car
// through bytes, at the step the case names, into a new camera.
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/camera.hpp"
#include "keel/camera_json.hpp"
#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::camera;
std::string sha(std::span<const std::uint8_t> a) { return s(sha256_hex(a)); }
std::string sha(const std::vector<double>& a) { return sha(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))); }
void push(std::vector<double>& o, const Vec3& v) { o.insert(o.end(), v.begin(), v.end()); }

Vec3 v3(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number(), v[2].as_number()}; }
std::optional<double> num(const Value& o, std::string_view key) {
  const Value* v = o.find(key);
  return v && v->is_number() ? std::optional<double>(v->as_number()) : std::nullopt;
}
std::optional<Vec3> vec(const Value& o, std::string_view key) {
  const Value* v = o.find(key);
  return v && v->is_array() ? std::optional<Vec3>(v3(*v)) : std::nullopt;
}
Solid solid(const Value& v) {
  Solid b;
  b.c = v3(v["c"]);
  b.h = v3(v["h"]);
  b.yaw = num(v, "yaw").value_or(0);
  b.lo = num(v, "lo").value_or(0);
  if (const Value* k = v.find("kind")) b.wedge = k->as_string() == "wedge";
  return b;
}
struct WorldHold {
  std::vector<Solid> boxes, wedges;
  CameraWorld world;
  explicit WorldHold(const Value& t) {
    if (const Value* x = t.find("boxes"))
      for (const Value& b : x->as_array()) boxes.push_back(solid(b));
    if (const Value* x = t.find("wedges"))
      for (const Value& b : x->as_array()) wedges.push_back(solid(b));
    world.boxes = boxes;
    world.wedges = wedges;
    world.floor_y = num(t, "floorY");
    if (t.find("ball")) world.distance = [](const Vec3& p) { return dhypot(p[0] - 10, p[1] - 1, p[2] - 10) - 3; };
  }
};
Subject subject(const Value& m) {
  Subject q;
  q.pos = v3(m["pos"]);
  q.yaw = num(m, "yaw");
  q.vel = vec(m, "vel");
  q.height = num(m, "height");
  q.radius = num(m, "radius");
  if (const Value* x = m.find("mode")) q.mode = x->as_string();
  q.wall = vec(m, "wall");
  return q;
}
LookInput look(const Value& m) {
  LookInput in;
  if (const Value* x = m.find("look")) in.look = std::array<double, 2>{(*x)[std::size_t{0}].as_number(), (*x)[1].as_number()};
  return in;
}
CarPose pose_of(const Value& p) {
  CarPose c;
  c.x = p["x"].as_number();
  c.z = p["z"].as_number();
  c.yaw = p["yaw"].as_number();
  c.speed = p["speed"].as_number();
  c.y = num(p, "y");
  c.half_length = p["halfLength"].as_number();
  c.height = p["height"].as_number();
  if (const Value* h = p.find("hood")) {
    CarHood hood;
    hood.along = (*h)["along"].as_number();
    hood.up = (*h)["up"].as_number();
    hood.nose_along = num(*h, "noseAlong");
    hood.nose_up = num(*h, "noseUp");
    if (const Value* cr = h->find("crest")) {
      hood.crest.emplace();
      for (const Value& x : cr->as_array()) hood.crest->push_back(x.as_number());
    }
    c.hood = std::move(hood);
  }
  const auto place = [](const Value& v) { return CarPlace{v["along"].as_number(), v["up"].as_number(), num(v, "side")}; };
  if (const Value* v = p.find("cockpit")) c.cockpit = place(*v);
  if (const Value* v = p.find("dash")) c.dash = place(*v);
  c.bonnet = num(p, "bonnet");
  c.pitch = num(p, "pitch");
  c.roll = num(p, "roll");
  if (const Value* v = p.find("lens")) c.lens = CarLens{num(*v, "widen"), num(*v, "kick"), num(*v, "aspect")};
  return c;
}
std::shared_ptr<Rig> solo(const std::string& mode, const CameraOptions& o) {
  if (mode == "orbit") return std::make_shared<OrbitRig>(o.orbit);
  if (mode == "chase") return std::make_shared<ChaseRig>(o.chase);
  if (mode == "first") return std::make_shared<FirstRig>(o.first);
  if (mode == "frame") return std::make_shared<FrameRig>(o.frame);
  if (mode == "rail") return std::make_shared<RailRig>(o.rail);
  return fixed_rig(o.fixed);
}

}  // namespace

void add_camera_ops(Table& t) {
  t["camera.pure"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> o;
    const auto n = u(in.at(1));
    for (std::uint64_t i = 0; i < n; ++i) {
      const double a = (r() - 0.5) * 9, b = (r() - 0.5) * 3, w = 16 + r() * 300, h = 16 + r() * 300;
      push(o, dir_of(a, b));
      o.push_back(fov_for_target(w, h));
      o.push_back(fov_for_target(w, h, 0.9));
      o.push_back(fill_for_target(w, h));
      std::vector<Vec3> rig(3);
      for (Vec3& p : rig) {
        p[0] = r() * 4;
        p[1] = r() * 4;
        p[2] = r() * 4;
      }
      push(o, along_path(rig, r() * 7));
    }
    return Tokens{sha(o)};
  };
  t["camera.world"] = [](const Tokens& in) {
    const WorldHold hold(json::parse(s_of(in.at(0))));
    const CameraWorld& w = hold.world;
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
    std::vector<double> o;
    const auto n = u(in.at(2));
    for (std::uint64_t i = 0; i < n; ++i) {
      const auto draw = [&] { Vec3 p; p[0] = (r() - 0.5) * 24; p[1] = r() * 6 - 1; p[2] = (r() - 0.5) * 24; return p; };
      const Vec3 p = draw(), q = draw();
      const double radius = 0.1 + r() * 0.3;
      o.push_back(clearance(w, p));
      o.push_back(sphere_cast(w, p, q, radius));
      push(o, normal_at(w, p));
      const ArmPath a = arm_path(w, p, q, radius);
      o.push_back(a.reach);
      o.push_back(static_cast<double>(a.points.size()));
      for (const Vec3& x : a.points) push(o, x);
      push(o, along_path(a.points, a.reach * r()));
    }
    return Tokens{sha(o)};
  };
  t["camera.frame-view"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> o;
    const auto n = u(in.at(1));
    for (std::uint64_t i = 0; i < n; ++i) {
      Subject su;
      su.pos[0] = r() * 8;
      su.pos[1] = r() * 3;
      su.pos[2] = r() * 8;
      const int kind = static_cast<int>(i % 4);
      if (kind == 0) {
        Vec3 v;
        v[0] = r() - 0.5;
        v[1] = 0;
        v[2] = r() - 0.5;
        su.vel = v;
      } else if (kind == 1) su.yaw = r() * 6;
      if (kind == 2) {
        Bounds6 b;
        b[0] = su.pos[0] - 1;
        b[1] = su.pos[1];
        b[2] = su.pos[2] - r();
        b[3] = su.pos[0] + r();
        b[4] = su.pos[1] + 2;
        b[5] = su.pos[2] + 1;
        su.bounds = b;
      } else {
        su.height = 0.3 + r() * 2;
        su.radius = 0.1 + r();
      }
      FrameViewOptions f;
      if (i % 3 == 1) f.front = r() * 6;
      else if (i % 3 == 2) {
        Vec3 v;
        v[0] = r() - 0.5;
        v[1] = 0;
        v[2] = r() - 0.5;
        f.front = v;
      }
      f.turn = r() - 0.5;
      f.elevation = r() * 0.6;
      f.fov = 0.6 + r();
      f.aspect = 0.5 + r() * 2;
      f.fill = 0.5 + r() * 0.4;
      f.near = 0.1 + r();
      const FrameViewResult v = frame_view(su, f);
      push(o, v.eye);
      push(o, v.target);
      o.push_back(v.distance);
      o.push_back(v.yaw);
      const Bounds6 b = bounds_of(su);
      o.insert(o.end(), b.begin(), b.end());
    }
    return Tokens{sha(o)};
  };
  t["camera.run"] = [](const Tokens& in) {
    const Value options = json::parse(s_of(in.at(0)));
    auto cam = std::make_unique<Camera>(camera_options_from(options));
    const WorldHold hold(json::parse(s_of(in.at(1))));
    const Value script = json::parse(s_of(in.at(2)));
    const auto save_at = u(in.at(3));
    std::vector<double> out;
    std::uint64_t i = 0;
    for (const Value& m : script.as_array()) {
      if (const Value* x = m.find("to")) cam->set_mode(x->as_string(), num(m, "blend"));
      if (const auto x = num(m, "shake")) cam->shake(*x);
      if (const auto x = num(m, "thud")) cam->thud(*x);
      if (const Value* x = m.find("target")) cam->set_target((*x)[std::size_t{0}].as_number(), (*x)[1].as_number());
      cam->step(m["dt"].as_number(), subject(m), hold.world, look(m));
      const View v = cam->view();
      push(out, cam->eye);
      push(out, cam->target);
      for (const double x : {cam->fov, cam->yaw, cam->pitch, cam->near_subject, cam->hides_subject() ? 1.0 : 0.0, cam->base_fov(), cam->aspect()}) out.push_back(x);
      push(out, v.eye);
      push(out, v.target);
      out.push_back(v.fov);
      const auto mv = cam->move(1, 0.5);
      out.push_back(mv.first);
      out.push_back(mv.second);
      if (++i == save_at) {
        // Once through bytes, once through JSON text: either way it's the same camera.
        const CameraState through_bytes = load_camera(save_camera(cam->save()));
        const std::string text = json::canonical(camera_state_json(through_bytes));
        cam = std::make_unique<Camera>(camera_options_from(options));
        cam->load(camera_state_of(json::parse(text), *cam));
      }
    }
    return Tokens{sha(out), s(json::canonical(camera_state_json(cam->save())))};
  };
  t["camera.alone"] = [](const Tokens& in) {
    const std::string mode = s_of(in.at(0));
    const CameraOptions o = camera_options_from(json::parse(s_of(in.at(1))));
    const WorldHold hold(json::parse(s_of(in.at(2))));
    const Value moves = json::parse(s_of(in.at(3)));
    const auto rig = solo(mode, o);
    const double base = o.fov ? *o.fov : fov_for_target(128, 128);
    const CameraLike like{{0, 2, -4}, {0, 1, 0}, 0, 0, 128, 128, 1, base};
    std::vector<double> alone, whole;
    rig->enter(like, subject(moves[std::size_t{0}]), true);
    for (const Value& m : moves.as_array()) {
      const RigView v = rig->step(m["dt"].as_number(), subject(m), hold.world, look(m), &like);
      push(alone, v.eye);
      push(alone, v.target);
    }
    CameraOptions co = o;
    co.mode = mode;
    Camera cam(co);
    for (const Value& m : moves.as_array()) {
      cam.step(m["dt"].as_number(), subject(m), hold.world, look(m));
      push(whole, cam.eye);
      push(whole, cam.target);
    }
    return Tokens{sha(alone), sha(whole)};
  };
  t["camera.subject"] = [](const Tokens& in) {
    const Value b = json::parse(s_of(in.at(0)));
    BodyState body;
    body.pos = v3(b["pos"]);
    body.vel = v3(b["vel"]);
    body.facing = b["facing"].as_number();
    body.mode = b["mode"].as_string() == "wall" ? BodyMode::wall : BodyMode::air;
    body.wall = v3(b["wall"]);
    const Subject q = subject_of(body), r = subject_of(body, 2, 0.5);
    const auto arr = [](const Vec3& v) { return Value(json::Array{v[0], v[1], v[2]}); };
    return Tokens{s(json::canonical(Value(json::Array{arr(q.pos), *q.yaw, arr(*q.vel), *q.height, *q.radius, q.mode, q.wall ? arr(*q.wall) : Value(nullptr), *r.height, *r.radius})))};
  };
  t["camera.car"] = [](const Tokens& in) {
    const Value o = json::parse(s_of(in.at(0)));
    CarCameraOptions opts;
    if (const Value* x = o.find("mode")) opts.mode = car_mode_named(x->as_string());
    opts.fov = num(o, "fov");
    opts.speed_fov = num(o, "speedFov");
    opts.follow = num(o, "follow");
    if (const Value* x = o.find("cycle")) {
      opts.cycle.emplace();
      for (const Value& v : x->as_array()) opts.cycle->push_back(*car_mode_named(v.as_string()));
    }
    auto cam = std::make_unique<CarCamera>(opts);
    const Value script = json::parse(s_of(in.at(1)));
    const auto save_at = u(in.at(2));
    std::vector<double> out;
    std::uint64_t i = 0;
    for (const Value& m : script.as_array()) {
      if (m.find("cycle")) out.push_back(static_cast<double>(name_of(cam->cycle()).size()));
      if (m.find("reset")) cam->reset();
      if (const Value* x = m.find("mode")) cam->state.mode = *car_mode_named(x->as_string());
      const CarShot q = cam->step(pose_of(m["pose"]), m["dt"].as_number());
      push(out, q.eye);
      push(out, q.target);
      out.push_back(q.fov);
      if (++i == save_at) {
        const auto bytes = save_car_camera(cam->state);
        cam = std::make_unique<CarCamera>(opts);
        cam->state = load_car_camera(bytes);
      }
    }
    return Tokens{sha(out)};
  };
  t["camera.crest"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const auto n = u(in.at(1));
    std::vector<float> positions(n * 9);
    std::vector<std::uint32_t> indices(n * 3);
    for (float& p : positions) p = static_cast<float>((r() - 0.5) * 3);
    for (std::size_t i = 0; i < indices.size(); ++i) indices[i] = static_cast<std::uint32_t>(i);
    const CrestMesh mesh{positions, indices};
    const auto whole = bonnet_crest(std::span<const CrestMesh>(&mesh, 1), -0.5);
    CrestBuilder c(-0.5);
    const auto step = static_cast<double>((n + u(in.at(2)) - 1) / u(in.at(2)));
    for (double at = 0; at < static_cast<double>(n); at += step) c.add(mesh, at, at + step);
    return Tokens{sha(whole), sha(c.points()), keel::vectors::u(static_cast<std::uint64_t>(whole.size()))};
  };
  t["camera.mirror"] = [](const Tokens& in) {
    const Vec3 eye{d(in.at(0)), d(in.at(1)), d(in.at(2))};
    Tokens out;
    for (const CarShot& q : {mirror_shot(eye, d(in.at(3))), mirror_shot(eye, d(in.at(3)), 0.7, 12, 1)}) {
      for (const double x : q.eye) out.push_back(d(x));
      for (const double x : q.target) out.push_back(d(x));
      out.push_back(d(q.fov));
    }
    return out;
  };
}

}  // namespace keel::vectors
