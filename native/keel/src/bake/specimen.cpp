// keel/specimen.hpp: specimen.ts in the TypeScript's operation order. compileObject's per-frame body is frame_at (with
// at = frame / 16, time = at * period, as the TypeScript computes them), so live rendering at any `at` and the baked frames
// are the same code.
#include "keel/specimen.hpp"

#include <map>
#include <mutex>

#include "keel/codec.hpp"
#include "keel/json.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/patterns.hpp"
#include "keel/rng.hpp"
#include "keel/js_math.hpp"

namespace keel {
namespace {

V3 scaled(const V3& p, const V3& s) { return {p[0] * s[0], p[1] * s[1], p[2] * s[2]}; }

double period_of(const Program& program) { return program.motion ? program.motion->period : 1.6; }

// The pivot of a joint by name ([0, 0, 0] for root or an unknown name), unscaled.
V3 pivot_of(const Program& program, std::string_view name) {
  if (program.joints)
    for (const Joint& j : *program.joints)
      if (j.name == name) return j.pivot;
  return {0, 0, 0};
}

struct Physics {
  double speed, up, gravity, drag, size, light;
};
Physics physics_of(EmitterKind k) {
  switch (k) {
    case EmitterKind::ember: return {.10, .62, -.12, .6, .065, 1};
    case EmitterKind::smoke: return {.07, .35, -.08, 1.2, .10, .65};
    case EmitterKind::rain: return {.015, -.6, 1.2, 0, .035, .92};
    case EmitterKind::splash: return {.32, .42, 1.3, .3, .04, .9};
    case EmitterKind::spark: return {.42, .25, .8, .3, .035, 1};
    case EmitterKind::dust: return {.12, .09, 0, 1, .035, .7};
    case EmitterKind::bubble: return {.015, .32, -.08, .3, .05, 1};
  }
  return {};
}

void push3(std::vector<double>& out, const V3& v) { out.insert(out.end(), v.begin(), v.end()); }

int tier(const std::optional<int>& d) { return d.value_or(0); }

}  // namespace

int program_detail(const Program& program) {
  int d = 0;
  for (const Part& p : program.parts) d = std::max(d, tier(p.detail));
  if (program.patterns)
    for (const Pattern& p : *program.patterns) d = std::max({d, tier(p.detail), tier(p.part.detail)});
  if (program.motion)
    for (const Track& t : program.motion->tracks) d = std::max(d, tier(t.detail));
  if (program.emitters)
    for (const Emitter& e : *program.emitters) d = std::max(d, tier(e.detail));
  if (program.dynamics)
    for (const Dynamic& x : *program.dynamics) d = std::max(d, tier(x.detail));
  return d;
}

Program program_at_detail(const Program& program, int max_detail) {
  Program out = program;
  if (program_detail(program) <= max_detail) return out;
  auto keep = [&](auto& list) { std::erase_if(list, [&](const auto& e) { return tier(e.detail) > max_detail; }); };
  keep(out.parts);
  if (out.patterns) std::erase_if(*out.patterns, [&](const Pattern& p) { return tier(p.detail) > max_detail || tier(p.part.detail) > max_detail; });
  if (out.motion) keep(out.motion->tracks);
  if (out.emitters) keep(*out.emitters);
  if (out.dynamics) keep(*out.dynamics);
  return out;
}

std::vector<std::uint32_t> emitter_slots(const Program& program) {
  std::vector<std::uint32_t> out;
  std::map<int, std::uint32_t> rank;
  if (program.emitters)
    for (const Emitter& e : *program.emitters) {
      const int t = tier(e.detail);
      out.push_back(31 + static_cast<std::uint32_t>(t) * 1000 + rank[t]++ * 8);
    }
  return out;
}

V3 object_scale(const Program& program, std::string_view seed) {
  Stream r(Roll(normalize_seed(seed)), 0);
  const double v = program.variation;
  const double x = r.between(1 - v, 1 + v);
  const double y = r.between(1 - v, 1 + v);
  const double z = r.between(1 - v, 1 + v);
  return {x, y, z};
}

BakeWorld world_of(std::span<const Part> parts, const V3& scale) {
  BakeWorld w;
  for (const Part& p : parts) {
    const int mat = p.material.value_or(0) * 3 + p.tone.value_or(0);
    if (p.kind == PartKind::capsule) {
      w.capsules.push_back(BakeCapsule{scaled(p.a, scale), scaled(p.b, scale), p.r * (scale[0] + scale[2]) / 2, mat});
    } else {
      BakeBox b;
      b.c = scaled(p.c, scale);
      b.h = scaled(p.h, scale);
      b.yaw = p.yaw;
      b.lo = p.lo;
      b.mat = mat;
      (p.kind == PartKind::wedge ? w.wedges : w.boxes).push_back(b);
    }
  }
  return w;
}

BakeWorld object_world(const Program& program, std::string_view seed, int max_detail) {
  if (program_detail(program) > max_detail) return object_world(program_at_detail(program, max_detail), seed);
  const std::vector<Part> parts = specimen_parts(program);
  return world_of(parts, object_scale(program, seed));
}

KeyPose key_at(const std::vector<PoseKey>& keys, double at, Easing easing) {
  std::ptrdiff_t next = -1;
  for (std::size_t k = 0; k < keys.size(); ++k)
    if (keys[k].at > at) {
      next = static_cast<std::ptrdiff_t>(k);
      break;
    }
  const std::size_t i = next < 0 ? keys.size() - 2 : static_cast<std::size_t>(std::max<std::ptrdiff_t>(0, next - 1));
  const PoseKey &a = keys[i], &b = keys[i + 1];
  const double t = (at - a.at) / (b.at - a.at), q = easing == Easing::linear ? t : t * t * (3 - 2 * t);
  KeyPose out;
  for (int j = 0; j < 3; ++j) {
    out.rot[j] = a.rot[j] + (b.rot[j] - a.rot[j]) * q;
    out.off[j] = a.off[j] + (b.off[j] - a.off[j]) * q;
  }
  return out;
}

Skeleton skeleton_at(const Program& program, const V3& scale, double at, int max_detail) {
  if (program_detail(program) > max_detail) return skeleton_at(program_at_detail(program, max_detail), scale, at);
  std::map<std::string, V3, std::less<>> pivots{{"root", {0, 0, 0}}};
  std::vector<Bone> bones{{"root", std::nullopt, {0, 0, 0}}};
  Pose pose;
  pose.rot.emplace_back();
  std::map<std::string, KeyPose, std::less<>> keyed;
  if (program.motion)
    for (const Track& t : program.motion->tracks) keyed[t.joint] = key_at(t.keys, at, t.easing.value_or(Easing::smooth));
  if (program.joints)
    for (const Joint& j : *program.joints) {
      pivots[j.name] = scaled(j.pivot, scale);
      const V3& a = pivots[j.name];
      const V3& b = pivots[j.parent];
      const auto key = keyed.find(j.name);
      const bool has = key != keyed.end();
      V3 off;
      for (int i = 0; i < 3; ++i) off[i] = a[i] - b[i] + (has ? key->second.off[i] : 0) * scale[i];
      bones.push_back({j.name, j.parent, off});
      pose.rot.push_back(has ? std::optional<V3>(key->second.rot) : std::nullopt);
    }
  return pose_skeleton(make_rig(std::move(bones)), pose);
}

std::vector<RestPart> rest_parts(const Program& program, const V3& scale, const LookMeshOptions& options, int max_detail) {
  if (program_detail(program) > max_detail) return rest_parts(program_at_detail(program, max_detail), scale, options);
  const std::vector<Part> parts = specimen_parts(program);
  // Joints in first-seen order, each with its parts' indices in order.
  std::vector<std::pair<std::string, std::vector<int>>> groups;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::string name = parts[i].joint.value_or("root");
    auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == name; });
    if (it == groups.end()) groups.push_back({name, {static_cast<int>(i)}});
    else it->second.push_back(static_cast<int>(i));
  }
  std::vector<RestPart> out;
  for (const auto& [name, indices] : groups) {
    int bone = 0;
    if (program.joints)
      for (std::size_t j = 0; j < program.joints->size(); ++j)
        if ((*program.joints)[j].name == name) bone = static_cast<int>(j) + 1;
    const V3 pivot = scaled(pivot_of(program, name), scale);
    // One mesh per part (the same tessellation as a merged group), so every vertex knows which part it belongs to.
    for (int index : indices) {
      RestPart r;
      r.joint = name;
      r.bone = bone;
      r.index = index;
      r.pivot = pivot;
      r.mesh = look_mesh(world_of(std::span<const Part>(&parts[static_cast<std::size_t>(index)], 1), scale), options);
      out.push_back(std::move(r));
    }
  }
  return out;
}

std::vector<RestGroup> rest_groups(std::span<const RestPart> parts) {
  std::vector<RestGroup> out;
  for (const RestPart& r : parts) {
    if (out.empty() || out.back().joint != r.joint) {
      RestGroup g;
      g.joint = r.joint;
      g.bone = r.bone;
      g.pivot = r.pivot;
      out.push_back(std::move(g));
    }
    PartMesh& m = out.back().mesh;
    const auto base = static_cast<std::uint32_t>(m.positions.size() / 3);
    m.positions.insert(m.positions.end(), r.mesh.positions.begin(), r.mesh.positions.end());
    m.normals.insert(m.normals.end(), r.mesh.normals.begin(), r.mesh.normals.end());
    m.attrs.insert(m.attrs.end(), r.mesh.attrs.begin(), r.mesh.attrs.end());
    m.bodies.insert(m.bodies.end(), r.mesh.bodies.begin(), r.mesh.bodies.end());
    for (std::uint32_t i : r.mesh.indices) m.indices.push_back(i + base);
    m.parts.insert(m.parts.end(), r.mesh.positions.size() / 3, static_cast<float>(r.index));
  }
  return out;
}

std::array<float, 16> skin_matrix(const PosedBone& b, const V3& pivot) {
  const Mat3& m = b.m;  // row-major
  const V3 t = apply3(m, pivot);
  return {static_cast<float>(m[0]), static_cast<float>(m[3]), static_cast<float>(m[6]), 0,
          static_cast<float>(m[1]), static_cast<float>(m[4]), static_cast<float>(m[7]), 0,
          static_cast<float>(m[2]), static_cast<float>(m[5]), static_cast<float>(m[8]), 0,
          static_cast<float>(b.p[0] - t[0]), static_cast<float>(b.p[1] - t[1]), static_cast<float>(b.p[2] - t[2]), 1};
}

PosedFrame frame_at(const Program& program, std::string_view seed, const V3& scale, std::span<const RestPart> rest, double at, int max_detail) {
  if (program_detail(program) > max_detail) return frame_at(program_at_detail(program, max_detail), seed, scale, rest, at);
  PosedFrame f;
  f.skeleton = skeleton_at(program, scale, at);
  const Skeleton& skel = f.skeleton;
  std::vector<double> ps, ns;
  std::vector<float> attrs, body;
  std::vector<std::uint32_t> indices;
  std::vector<float> pid;
  for (const RestPart& g : rest) {
    const PosedBone& bone = skel.bone(g.joint);
    const auto base = static_cast<std::uint32_t>(ps.size() / 3);
    const LookMesh& m = g.mesh;
    for (std::size_t v = 0; v + 2 < m.positions.size(); v += 3) {
      push3(ps, bone_to_world(bone, {m.positions[v] - g.pivot[0], m.positions[v + 1] - g.pivot[1], m.positions[v + 2] - g.pivot[2]}));
      push3(ns, apply3(bone.m, {m.normals[v], m.normals[v + 1], m.normals[v + 2]}));
    }
    attrs.insert(attrs.end(), m.attrs.begin(), m.attrs.end());
    body.insert(body.end(), m.bodies.begin(), m.bodies.end());
    for (std::uint32_t i : m.indices) indices.push_back(i + base);
    pid.insert(pid.end(), m.positions.size() / 3, static_cast<float>(g.index));
  }
  const double period = period_of(program);
  if (program.dynamics)
    for (std::size_t n = 0; n < program.dynamics->size(); ++n) {
      const Dynamic& node = (*program.dynamics)[n];
      const MatterFrame field = matter_frame(node, seed, at * period, period);
      const V3 pivot = pivot_of(program, node.joint);
      const PosedBone& bone = skel.bone(node.joint);
      auto point = [&](double x, double y, double z) { return bone_to_world(bone, scaled({x - pivot[0], y - pivot[1], z - pivot[2]}, scale)); };
      for (const LookMesh& m : field.meshes) {
        const auto base = static_cast<std::uint32_t>(ps.size() / 3);
        for (std::size_t v = 0; v + 2 < m.positions.size(); v += 3) {
          push3(ps, point(m.positions[v], m.positions[v + 1], m.positions[v + 2]));
          push3(ns, apply3(bone.m, {m.normals[v], m.normals[v + 1], m.normals[v + 2]}));
        }
        attrs.insert(attrs.end(), m.attrs.begin(), m.attrs.end());
        body.insert(body.end(), m.bodies.begin(), m.bodies.end());
        for (std::uint32_t i : m.indices) indices.push_back(i + base);
        pid.insert(pid.end(), m.positions.size() / 3, static_cast<float>(1000 + n));
      }
      const std::vector<float>& d = field.volumes.data;
      for (std::size_t i = 0; i < field.volumes.count; ++i) {
        const std::size_t o = i * kVolumeFloats;
        const V3 p = point(d[o], d[o + 1], d[o + 2]);
        f.volumes.push(p[0], p[1], p[2], d[o + 3] * (scale[0] + scale[2]) / 2, d[o + 4], d[o + 5], d[o + 6], d[o + 7], d[o + 8], d[o + 9]);
      }
      for (const auto& p : field.points) f.points.push_back(point(p[0], p[1], p[2]));
    }
  f.mesh.positions.assign(ps.begin(), ps.end());
  f.mesh.normals.assign(ns.begin(), ns.end());
  f.mesh.attrs = std::move(attrs);
  f.mesh.bodies = std::move(body);
  f.mesh.indices = std::move(indices);
  f.mesh.parts = std::move(pid);
  return f;
}

std::vector<ParticleView> particles_at(const Program& program, std::string_view seed, const V3& scale, double at, int max_detail) {
  if (program_detail(program) > max_detail) return particles_at(program_at_detail(program, max_detail), seed, scale, at);
  const double period = period_of(program);
  std::vector<ParticleView> output;
  if (!program.emitters) return output;
  const Roll roll(normalize_seed(seed));
  const std::vector<std::uint32_t> slots = emitter_slots(program);
  for (std::size_t id = 0; id < program.emitters->size(); ++id) {
    const Emitter& e = (*program.emitters)[id];
    const Physics p = physics_of(e.kind);
    const double life = period * .58;
    Recipe recipe;
    recipe.life = {life, life};
    recipe.speed = {p.speed * .5, p.speed};
    recipe.up = {p.up * .85, p.up};
    recipe.gravity = p.gravity;
    recipe.drag = p.drag;
    recipe.size = {p.size * .7, p.size};
    recipe.light = {p.light, p.light};
    recipe.fade = .65;
    recipe.ramp = std::string(name_of(e.kind));
    for (int birth = 0; birth < 5; ++birth) {
      const double age = std::fmod(at - birth / 5.0 + 1, 1) * period;
      if (age >= life) continue;
      Stream S(roll, slots[id] + static_cast<std::uint32_t>(birth));
      Particles pool(3, recipe);
      const V3 pivot = pivot_of(program, e.joint);
      const Skeleton skeleton = skeleton_at(program, scale, birth / 5.0);
      const V3 local = scaled({e.at[0] - pivot[0], e.at[1] - pivot[1], e.at[2] - pivot[2]}, scale);
      const PosedBone& bone = skeleton.bone(e.joint);
      const V3 source = bone_to_world(bone, local);
      EmitOptions eo;
      eo.count = e.count;
      eo.vel = apply3(bone.m, e.velocity);
      eo.spread = e.spread;
      pool.emit(source, S, eo);
      // Fixed integration step, with a final remainder; independent of requested frame order.
      for (double t = 0; t < age - 1e-9;) {
        const double dt = js::min(1.0 / 120, age - t);
        pool.step(dt);
        t += dt;
      }
      for (const ParticleView& v : pool.list()) {
        const double q = age / life, envelope = js::min(1, q / .12, (1 - q) / .12);
        output.push_back({v.p, v.size * envelope, v.ramp, v.light * envelope, 2000 + static_cast<int>(id)});
      }
    }
  }
  return output;
}

PartMesh part_at(const Program& source, std::string_view seed, int index, double at, int max_detail) {
  const Program program = program_at_detail(source, max_detail);
  const V3 scale = object_scale(program, seed);
  const std::vector<Part> parts = specimen_parts(program);
  const Part& part = parts.at(static_cast<std::size_t>(index));
  const std::string joint = part.joint.value_or("root");
  const Skeleton skel = skeleton_at(program, scale, at);
  const PosedBone& bone = skel.bone(joint);
  const V3 pivot = scaled(pivot_of(program, joint), scale);
  const LookMeshOptions options{.around = 10, .rings = 3};
  const LookMesh m = look_mesh(world_of(std::span<const Part>(&part, 1), scale), options);
  PartMesh out;
  std::vector<double> ps, ns;
  for (std::size_t v = 0; v + 2 < m.positions.size(); v += 3) {
    push3(ps, bone_to_world(bone, {m.positions[v] - pivot[0], m.positions[v + 1] - pivot[1], m.positions[v + 2] - pivot[2]}));
    push3(ns, apply3(bone.m, {m.normals[v], m.normals[v + 1], m.normals[v + 2]}));
  }
  out.positions.assign(ps.begin(), ps.end());
  out.normals.assign(ns.begin(), ns.end());
  out.attrs = m.attrs;
  out.bodies = m.bodies;
  out.indices = m.indices;
  out.parts.assign(m.positions.size() / 3, static_cast<float>(index));
  return out;
}

CompileSteps::CompileSteps(const Program& program, std::string_view seed, int max_detail)
    : program_(program_detail(program) > max_detail ? program_at_detail(program, max_detail) : program), seed_(seed), scale_(object_scale(program_, seed)) {
  LookMeshOptions options;
  options.around = 10;
  options.rings = 3;
  rest_ = rest_parts(program_, scale_, options);
}

bool CompileSteps::step() {
  if (frame_ >= kMotionFrames) return false;
  const double at = static_cast<double>(frame_) / kMotionFrames;
  PosedFrame f = frame_at(program_, seed_, scale_, rest_, at);
  for (const auto& p : f.points) push3(matter_bounds_, p);
  out_.skeletons.push_back(std::move(f.skeleton));
  out_.volumes.push_back(std::move(f.volumes));
  out_.meshes.push_back(std::move(f.mesh));
  out_.particles.push_back(particles_at(program_, seed_, scale_, at));
  frame_ += 1;
  return frame_ < kMotionFrames;
}

CompiledObject CompileSteps::finish() {
  CompiledObject out = std::move(out_);
  const std::vector<double>& matter_bounds = matter_bounds_;
  // One camera for every phase and every direction. Animated geometry never auto-centres or zooms.
  std::vector<double> all;
  for (const LookMesh& m : out.meshes) all.insert(all.end(), m.positions.begin(), m.positions.end());
  all.insert(all.end(), matter_bounds.begin(), matter_bounds.end());
  for (const auto& frame : out.particles)
    for (const ParticleView& p : frame)
      for (double sign : {-1.0, 1.0}) all.insert(all.end(), {p.p[0] + sign * p.size, p.p[1] + sign * p.size, p.p[2] + sign * p.size});
  std::vector<float> all32(all.begin(), all.end());
  const Bounds bounds = mesh_bounds(all32);
  out.center = {(bounds[0] + bounds[3]) / 2, (bounds[1] + bounds[4]) / 2, (bounds[2] + bounds[5]) / 2};
  double radius = .05;
  for (int angle = 0; angle < 16; ++angle) {
    const double c = dcos(angle * kPi / 8), s = dsin(angle * kPi / 8);
    for (std::size_t i = 0; i + 2 < all.size(); i += 3) {
      const double x = all[i] - out.center[0], y = all[i + 1] - out.center[1], z = all[i + 2] - out.center[2];
      radius = js::max(radius, std::fabs(x * c + z * s), std::fabs(y * .98 - (-x * s + z * c) * .2));
    }
  }
  out.radius = radius;
  return out;
}

CompiledObject compile_object(const Program& program, std::string_view seed, int max_detail) {
  CompileSteps steps(program, seed, max_detail);
  while (steps.step()) {
  }
  return steps.finish();
}

std::shared_ptr<const CompiledObject> shared_object(const Program& program, std::string_view seed, int max_detail) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const CompiledObject>> held;
  const std::string key = json::canonical(program_to_json(program)) + '\0' + std::string(seed) + '\0' + std::to_string(max_detail);
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const CompiledObject>(compile_object(program, seed, max_detail));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

}  // namespace keel
