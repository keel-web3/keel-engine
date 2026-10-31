// save_object and load_object: a CompiledObject as plain bytes (keel/plain.hpp).
#include "keel/plain.hpp"
#include "keel/specimen.hpp"

namespace keel {

std::vector<std::uint8_t> save_object(const CompiledObject& o) {
  PlainWriter w;
  w.value(o.center);
  w.value(o.radius);
  w.value(static_cast<std::uint64_t>(o.meshes.size()));
  for (std::size_t f = 0; f < o.meshes.size(); ++f) {
    const PartMesh& m = o.meshes[f];
    w.array(m.positions);
    w.array(m.normals);
    w.array(m.attrs);
    w.array(m.bodies);
    w.array(m.indices);
    w.array(m.parts);
    w.value(static_cast<std::uint64_t>(o.particles[f].size()));
    for (const ParticleView& p : o.particles[f]) {
      w.value(p.p);
      w.value(p.size);
      w.value(p.light);
      w.value(p.part);
      w.text(p.ramp);
    }
    const Skeleton& k = o.skeletons[f];
    w.value(k.root_pos);
    w.value(k.root_yaw);
    w.value(k.root_m);
    w.value(static_cast<std::uint64_t>(k.bones.size()));
    for (std::size_t b = 0; b < k.bones.size(); ++b) {
      w.value(k.bones[b].p);
      w.value(k.bones[b].m);
      w.text(k.names[b]);
    }
    w.value(static_cast<std::uint64_t>(o.volumes[f].capacity));
    w.value(static_cast<std::uint64_t>(o.volumes[f].count));
    w.array(o.volumes[f].data);
  }
  return w.take();
}

CompiledObject load_object(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  CompiledObject o;
  o.center = r.value<V3>();
  o.radius = r.value<double>();
  const auto frames = r.value<std::uint64_t>();
  for (std::uint64_t f = 0; f < frames; ++f) {
    PartMesh m;
    m.positions = r.array<float>();
    m.normals = r.array<float>();
    m.attrs = r.array<float>();
    m.bodies = r.array<float>();
    m.indices = r.array<std::uint32_t>();
    m.parts = r.array<float>();
    o.meshes.push_back(std::move(m));
    std::vector<ParticleView> views(static_cast<std::size_t>(r.value<std::uint64_t>()));
    for (ParticleView& p : views) {
      p.p = r.value<std::array<double, 3>>();
      p.size = r.value<double>();
      p.light = r.value<double>();
      p.part = r.value<int>();
      p.ramp = r.text();
    }
    o.particles.push_back(std::move(views));
    Skeleton k;
    k.root_pos = r.value<Vec3>();
    k.root_yaw = r.value<double>();
    k.root_m = r.value<Mat3>();
    const auto bones = r.value<std::uint64_t>();
    for (std::uint64_t b = 0; b < bones; ++b) {
      PosedBone bone;
      bone.p = r.value<Vec3>();
      bone.m = r.value<Mat3>();
      k.bones.push_back(bone);
      k.names.push_back(r.text());
    }
    o.skeletons.push_back(std::move(k));
    VolumeInstances v(static_cast<std::size_t>(r.value<std::uint64_t>()));
    v.count = static_cast<std::size_t>(r.value<std::uint64_t>());
    v.data = r.array<float>();
    o.volumes.push_back(std::move(v));
  }
  return o;
}

}  // namespace keel
