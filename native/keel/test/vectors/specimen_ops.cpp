// The ops behind the specimen, mesh and matter suites: vectors/tools/specimen-ops.ts, op for op. Arrays are sha256 of their
// little-endian bytes.
#include <cstdint>
#include <span>
#include <stdexcept>

#include "keel/codec.hpp"
#include "keel/json.hpp"
#include "keel/mesh.hpp"
#include "keel/particles.hpp"
#include "keel/parts.hpp"
#include "keel/patterns.hpp"
#include "keel/schema.hpp"
#include "keel/sha256.hpp"
#include "keel/specimen.hpp"
#include "keel/specimen_read.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::span<const std::uint8_t> raw(const std::vector<T>& a) {
  return {reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T)};
}
template <class T>
std::string hex(const std::vector<T>& a) {
  return s(sha256_hex(raw(a)));
}
/** The sha256 of several arrays laid end to end. */
template <class T>
std::string joined(const std::vector<std::vector<T>>& list) {
  std::vector<T> all;
  for (const auto& a : list) all.insert(all.end(), a.begin(), a.end());
  return hex(all);
}

Value parsed(const std::string& token) { return json::parse(s_of(token)); }

std::array<double, 3> v3(const Value& v) { return {v[std::size_t{0}].as_number(), v[std::size_t{1}].as_number(), v[std::size_t{2}].as_number()}; }
double num_or(const Value& v, std::string_view key, double fallback) {
  const Value* f = v.find(key);
  return f ? f->as_number() : fallback;
}

BakeBox box_of(const Value& v) {
  BakeBox b;
  b.c = v3(v["c"]);
  b.h = v3(v["h"]);
  b.yaw = num_or(v, "yaw", 0);
  b.lo = num_or(v, "lo", 0);
  b.mat = static_cast<int>(num_or(v, "mat", 0));
  b.skin = num_or(v, "skin", 0);
  if (const Value* k = v.find("kind")) b.wedge = k->as_string() == "wedge";
  if (const Value* t = v.find("top")) b.top = std::array<double, 2>{(*t)[std::size_t{0}].as_number(), (*t)[std::size_t{1}].as_number()};
  return b;
}

BakeWorld world_of_json(const Value& v) {
  BakeWorld w;
  if (const Value* l = v.find("boxes"))
    for (const Value& b : l->as_array()) w.boxes.push_back(box_of(b));
  if (const Value* l = v.find("wedges"))
    for (const Value& b : l->as_array()) w.wedges.push_back(box_of(b));
  if (const Value* l = v.find("capsules"))
    for (const Value& c : l->as_array()) w.capsules.push_back({v3(c["a"]), v3(c["b"]), c["r"].as_number(), static_cast<int>(num_or(c, "mat", 0))});
  return w;
}

LookMeshOptions options_of(const Value& v) {
  LookMeshOptions o;
  o.around = static_cast<int>(num_or(v, "around", 12));
  o.rings = static_cast<int>(num_or(v, "rings", 3));
  o.chord_error = num_or(v, "chordError", 0);
  if (const Value* b = v.find("bounds")) {
    Bounds x{};
    for (std::size_t i = 0; i < 6; ++i) x[i] = (*b)[i].as_number();
    o.bounds = x;
  }
  return o;
}

Tokens mesh_tokens(const LookMesh& m) {
  return {u(m.positions.size() / 3), u(m.indices.size()), hex(m.positions), hex(m.normals), hex(m.attrs), hex(m.bodies), hex(m.indices)};
}

Tokens object_tokens(const CompiledObject& o) {
  std::vector<std::vector<float>> ps, ns, as, bs, pid, vols;
  std::vector<std::vector<std::uint32_t>> ix;
  for (const PartMesh& m : o.meshes) {
    ps.push_back(m.positions);
    ns.push_back(m.normals);
    as.push_back(m.attrs);
    bs.push_back(m.bodies);
    ix.push_back(m.indices);
    pid.push_back(m.parts);
  }
  std::vector<double> bones, particles;
  for (const Skeleton& k : o.skeletons)
    for (const PosedBone& b : k.bones) {
      bones.insert(bones.end(), b.p.begin(), b.p.end());
      bones.insert(bones.end(), b.m.begin(), b.m.end());
    }
  std::string ramps;
  bool first = true;
  for (const auto& frame : o.particles)
    for (const ParticleView& p : frame) {
      particles.insert(particles.end(), p.p.begin(), p.p.end());
      particles.push_back(p.size);
      particles.push_back(p.light);
      ramps += (first ? "" : ",") + p.ramp;
      first = false;
    }
  for (const VolumeInstances& v : o.volumes) vols.push_back(v.data);
  return {d(o.center[0]), d(o.center[1]), d(o.center[2]), d(o.radius), u(o.meshes[0].positions.size() / 3), joined(ps), joined(ns), joined(as), joined(bs), joined(ix), joined(pid), hex(bones), hex(particles), s(sha256_hex(ramps)), joined(vols)};
}

CompiledObject compiled(const Tokens& in) {
  return compile_object(read_specimen(program_from_json(parsed(in.at(0)))), s_of(in.at(1)), static_cast<int>(u(in.at(2))));
}
Tokens compile(const Tokens& in) { return object_tokens(compiled(in)); }
/** A frame at a time, then through save and load: the answer must be compile's. */
Tokens saved(const Tokens& in) {
  CompileSteps steps(read_specimen(program_from_json(parsed(in.at(0)))), s_of(in.at(1)), static_cast<int>(u(in.at(2))));
  while (steps.step()) {
  }
  return object_tokens(load_object(save_object(steps.finish())));
}

Tokens manifest(const Tokens& in) {
  Tokens out;
  for (const PartEntry& e : specimen_manifest(read_specimen(program_from_json(parsed(in.at(0)))), static_cast<int>(u(in.at(1))))) {
    out.push_back(s(e.path + "|" + e.tag + "|" + std::to_string(e.id) + "|" + std::to_string(e.full_id) + "|" + std::to_string(e.detail) + "|" + std::to_string(e.vertices) + "|" + std::to_string(e.indices)));
  }
  return out;
}

}  // namespace

void add_specimen_ops(Table& t) {
  t["specimen.schema"] = [](const Tokens&) { return Tokens{s(specimen_schema_id()), hex(schema::encode_schema(specimen_schema()))}; };
  t["specimen.pack"] = [](const Tokens& in) {
    const std::vector<std::uint8_t> bytes = codec::encode(specimen_schema(), parsed(in.at(0)));
    return Tokens{hex(bytes), s(json::canonical(codec::decode(specimen_schema(), bytes)))};
  };
  t["specimen.read"] = [](const Tokens& in) {
    try {
      const Program read = read_specimen(program_from_json(parsed(in.at(0))));
      json::Array parts;
      for (const Part& p : specimen_parts(read)) parts.push_back(part_to_json(p));
      return Tokens{s(json::canonical(program_to_json(read))), s(json::canonical(Value(parts)))};
    } catch (const SpecimenError& e) {
      return Tokens{s("refused"), s(e.what())};
    }
  };
  t["specimen.compile"] = compile;
  t["specimen.compile-matter"] = compile;
  t["specimen.saved"] = saved;
  t["specimen.compile-matter.saved"] = saved;
  t["specimen.manifest"] = manifest;
  t["specimen.part"] = [](const Tokens& in) {
    const Program program = read_specimen(program_from_json(parsed(in.at(0))));
    const PartMesh m = part_at(program, s_of(in.at(1)), static_cast<int>(u(in.at(3))), static_cast<double>(u(in.at(4))) / kMotionFrames, static_cast<int>(u(in.at(2))));
    return Tokens{u(m.positions.size() / 3), hex(m.positions), hex(m.normals), hex(m.attrs), hex(m.bodies)};
  };
  t["specimen.shared"] = [](const Tokens& in) {
    const Program program = read_specimen(program_from_json(parsed(in.at(0))));
    const auto a = shared_object(program, s_of(in.at(1))), b = shared_object(program, s_of(in.at(1)));
    return Tokens{u(a.get() == b.get() ? 1 : 0)};
  };
  t["particles.motion"] = [](const Tokens& in) {
    const MotionSample m = motion_at(v3(parsed(in.at(0))), v3(parsed(in.at(1))), v3(parsed(in.at(2))), d(in.at(3)), d(in.at(4)), d(in.at(5)), d(in.at(6)), d(in.at(7)));
    return Tokens{d(m.p[0]), d(m.p[1]), d(m.p[2]), d(m.v[0]), d(m.v[1]), d(m.v[2])};
  };
  t["mesh.look"] = [](const Tokens& in) { return mesh_tokens(look_mesh(world_of_json(parsed(in.at(0))), options_of(parsed(in.at(1))))); };
  t["mesh.merge"] = [](const Tokens& in) {
    std::vector<LookMesh> meshes;
    const Value list = parsed(in.at(0));
    for (const Value& w : list.as_array()) meshes.push_back(look_mesh(world_of_json(w)));
    return mesh_tokens(merge_meshes(meshes));
  };
  t["mesh.bounds"] = [](const Tokens& in) {
    std::vector<BakeWorld> worlds;
    const Value list = parsed(in.at(0));
    for (const Value& w : list.as_array()) worlds.push_back(world_of_json(w));
    Tokens out;
    for (const double x : worlds_bounds(worlds, options_of(parsed(in.at(1))))) out.push_back(d(x));
    return out;
  };
}

}  // namespace keel::vectors
